/* SPDX-License-Identifier: GPL-3.0-or-later */
/* vfs: verified read-only game roots, overlay precedence, and manifest checks. */
#define _GNU_SOURCE
#include "vfs/vfs.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#if !defined(__linux__) || !defined(SYS_openat2) || !defined(O_PATH)
#error "smac_vfs requires Linux with SYS_openat2 and O_PATH"
#endif

struct smac_open_how {
  uint64_t flags;
  uint64_t mode;
  uint64_t resolve;
};
enum {
  SMAC_RESOLVE_NO_XDEV = 0x01,
  SMAC_RESOLVE_NO_SYMLINKS = 0x04,
  SMAC_RESOLVE_BENEATH = 0x08
};

enum {
  VFS_MAX_DEPTH = 32,
  VFS_PATH_CAP = 512,
  VFS_MAX_ENTRIES = 16384,
  VFS_MAX_MANIFEST_ENTRIES = 16384,
  VFS_MAX_DIRENTS = 32768
};

static const uint64_t VFS_MAX_FILE_BYTES = (uint64_t)128u * 1024u * 1024u;
static const uint64_t VFS_MAX_TOTAL_BYTES =
    (uint64_t)2u * 1024u * 1024u * 1024u;

typedef struct {
  size_t dirents;
  size_t entries;
  uint64_t total_bytes;
} vfs_scan_budget;

typedef struct {
  char *rel;
  char *lower;
  uint64_t path_hash;
  int from_overlay;
  dev_t st_dev;
  ino_t st_ino;
  off_t st_size;
  uint8_t sha256[SMAC_SHA256_DIGEST_SIZE];
  uint8_t head[SMAC_VFS_HEAD_BYTES];
  uint8_t head_len;
} vfs_entry;

typedef struct {
  vfs_entry *items;
  size_t count;
  size_t cap;
} vfs_list;

typedef struct {
  char **slots;
  size_t cap;
  size_t used;
} vfs_strset;

struct smac_vfs {
  int root_fds[1 + SMAC_VFS_MAX_OVERLAYS];
  size_t overlay_count;
  vfs_entry *entries;
  size_t count;
  size_t *hash_slots;
  size_t hash_cap;
  vfs_strset base_files;
  vfs_strset base_dirs;
  vfs_strset overlay_dirs;
};

const char *smac_vfs_component(void)
{
  return "vfs";
}

uint64_t smac_vfs_path_hash(const char *path)
{
  if (path == NULL || *path == 0)
    return 0u;
  uint64_t hash = UINT64_C(14695981039346656037);
  for (const unsigned char *p = (const unsigned char *)path; *p != 0u; p++) {
    unsigned char c = *p;
    if (c == 0x5cu)
      c = '/';
    else if (c >= 'A' && c <= 'Z')
      c = (unsigned char)(c + ('a' - 'A'));
    hash ^= c;
    hash *= UINT64_C(1099511628211);
  }
  return hash;
}

static char ascii_lower(char c)
{
  return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static int vfs_norm_path(const char *in, char *out, char *out_lower, size_t cap)
{
  if (in == NULL || in[0] == '\0' || cap < 2u)
    return -1;
  size_t len = strlen(in);
  if (len >= cap)
    return -1;
  size_t seg_len = 0u;
  size_t seg_dots = 0u;
  for (size_t i = 0; i < len; i++) {
    unsigned char uc = (unsigned char)in[i];
    if (uc < 0x20u || uc == 0x7fu)
      return -1;
    char ch = (in[i] == '\\') ? '/' : in[i];
    if (ch == '/') {
      if (seg_len == 0u || (seg_dots == seg_len && (seg_len == 1u || seg_len == 2u)))
        return -1;
      seg_len = 0u;
      seg_dots = 0u;
    } else {
      seg_len++;
      if (ch == '.')
        seg_dots++;
    }
    out[i] = ch;
    out_lower[i] = ascii_lower(ch);
  }
  if (seg_len == 0u || (seg_dots == seg_len && (seg_len == 1u || seg_len == 2u)))
    return -1;
  out[len] = '\0';
  out_lower[len] = '\0';
  return 0;
}

static void vfs_free_entries(vfs_entry *items, size_t n)
{
  if (items == NULL)
    return;
  for (size_t i = 0; i < n; i++) {
    free(items[i].rel);
    free(items[i].lower);
  }
  free(items);
}

static int vfs_stat_match(const struct stat *a, const struct stat *b)
{
  return S_ISREG(a->st_mode) && S_ISREG(b->st_mode) &&
         a->st_dev == b->st_dev && a->st_ino == b->st_ino &&
         a->st_size == b->st_size &&
         a->st_mtim.tv_sec == b->st_mtim.tv_sec &&
         a->st_mtim.tv_nsec == b->st_mtim.tv_nsec &&
         a->st_ctim.tv_sec == b->st_ctim.tv_sec &&
         a->st_ctim.tv_nsec == b->st_ctim.tv_nsec &&
         a->st_nlink == b->st_nlink;
}

static int vfs_expect_match(const struct stat *st, const struct stat *expect)
{
  if (!S_ISREG(st->st_mode) || st->st_nlink != 1 || st->st_size < 0)
    return 0;
  if (expect == NULL)
    return 1;
  return st->st_dev == expect->st_dev && st->st_ino == expect->st_ino &&
         st->st_size == expect->st_size;
}

static int vfs_runtime_supported(void)
{
  struct stat ps;
  if (stat("/proc/self/fd", &ps) != 0 || !S_ISDIR(ps.st_mode)) {
    errno = ENOTSUP;
    return 0;
  }
  struct smac_open_how how = {
    .flags = O_PATH | O_CLOEXEC,
    .resolve = SMAC_RESOLVE_BENEATH | SMAC_RESOLVE_NO_SYMLINKS
  };
  long fd = syscall(SYS_openat2, AT_FDCWD, ".", &how, sizeof how);
  if (fd < 0) {
    if (errno != ENOSYS)
      errno = ENOTSUP;
    return 0;
  }
  close((int)fd);
  return 1;
}

static int vfs_open_pathfd_noatime(const char *proc_fd_path, int flags)
{
#ifdef O_NOATIME
  int fd = open(proc_fd_path, flags | O_NOATIME);
  if (fd >= 0 || errno != EPERM)
    return fd;
#endif
  return open(proc_fd_path, flags);
}

static int vfs_openat2_noatime(int dirfd, const char *path, uint64_t flags,
                              uint64_t resolve)
{
  struct smac_open_how how = {.flags = flags, .resolve = resolve};
#ifdef O_NOATIME
  how.flags |= (uint64_t)O_NOATIME;
  long fd = syscall(SYS_openat2, dirfd, path, &how, sizeof how);
  if (fd >= 0 || errno != EPERM)
    return (int)fd;
  how.flags = flags;
#endif
  return (int)syscall(SYS_openat2, dirfd, path, &how, sizeof how);
}

static int vfs_reopen_reg_from_pathfd(int pfd, struct stat *out_st)
{
  struct stat st0;
  if (fstat(pfd, &st0) != 0 || !S_ISREG(st0.st_mode) || st0.st_nlink != 1 ||
      st0.st_size < 0)
    return -1;
  char fp[64];
  int pn = snprintf(fp, sizeof fp, "/proc/self/fd/%d", pfd);
  if (pn <= 0 || (size_t)pn >= sizeof fp)
    return -1;
  int rfd = vfs_open_pathfd_noatime(fp, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (rfd < 0)
    return -1;
  struct stat st1;
  if (fstat(rfd, &st1) != 0 || !S_ISREG(st1.st_mode) ||
      st1.st_nlink != 1 || st1.st_dev != st0.st_dev ||
      st1.st_ino != st0.st_ino || st1.st_size != st0.st_size) {
    close(rfd);
    return -1;
  }
  if (out_st != NULL)
    *out_st = st1;
  return rfd;
}

static int vfs_open_reg_beneath(int root_fd, const char *rel_from_root,
                               const struct stat *expect, struct stat *out_st)
{
  if (rel_from_root == NULL || root_fd < 0)
    return -1;
  struct smac_open_how how;
  memset(&how, 0, sizeof how);
  how.flags = O_PATH | O_CLOEXEC;
  how.resolve =
      SMAC_RESOLVE_BENEATH | SMAC_RESOLVE_NO_SYMLINKS | SMAC_RESOLVE_NO_XDEV;
  long pfd = syscall(SYS_openat2, root_fd, rel_from_root, &how, sizeof how);
  if (pfd < 0)
    return -1;
  struct stat pre, st;
  int rfd = -1;
  if (fstat((int)pfd, &pre) == 0 && vfs_expect_match(&pre, expect))
    rfd = vfs_reopen_reg_from_pathfd((int)pfd, &st);
  close((int)pfd);
  if (rfd < 0 || !vfs_expect_match(&st, expect)) {
    if (rfd >= 0)
      close(rfd);
    return -1;
  }
  if (out_st != NULL)
    *out_st = st;
  return rfd;
}

static int vfs_open_dir_beneath(int root_fd, const char *rel_from_root,
                               const struct stat *expect)
{
  if (rel_from_root == NULL || root_fd < 0 || expect == NULL)
    return -1;
  int sfd = vfs_openat2_noatime(
      root_fd, rel_from_root,
      (uint64_t)(O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC),
      SMAC_RESOLVE_BENEATH | SMAC_RESOLVE_NO_SYMLINKS | SMAC_RESOLVE_NO_XDEV);
  if (sfd < 0)
    return -1;
  struct stat st;
  if (fstat(sfd, &st) != 0 || !S_ISDIR(st.st_mode) ||
      st.st_dev != expect->st_dev || st.st_ino != expect->st_ino) {
    close(sfd);
    return -1;
  }
  return sfd;
}

static int vfs_reopen_dir_cursor(int dir_fd)
{
  struct stat st0;
  if (fstat(dir_fd, &st0) != 0 || !S_ISDIR(st0.st_mode))
    return -1;
  int fd = vfs_openat2_noatime(
      dir_fd, ".",
      (uint64_t)(O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC),
      SMAC_RESOLVE_BENEATH | SMAC_RESOLVE_NO_SYMLINKS | SMAC_RESOLVE_NO_XDEV);
  if (fd < 0)
    return -1;
  struct stat st1;
  if (fstat(fd, &st1) != 0 || !S_ISDIR(st1.st_mode) ||
      st1.st_dev != st0.st_dev || st1.st_ino != st0.st_ino) {
    close(fd);
    return -1;
  }
  return fd;
}

static int vfs_hash_fd_exact(int fd, off_t expected_size,
                             uint8_t out_digest[SMAC_SHA256_DIGEST_SIZE],
                             uint8_t *out_head, uint8_t *out_head_len)
{
  if (out_head_len != NULL)
    *out_head_len = 0u;
  if (expected_size < 0)
    return -1;
  smac_sha256_ctx ctx;
  smac_sha256_init(&ctx);
  uint8_t buf[32768];
  uintmax_t exp = (uintmax_t)expected_size;
  uintmax_t total = 0u;
  for (;;) {
    ssize_t n = read(fd, buf, sizeof buf);
    if (n < 0 && errno == EINTR)
      continue;
    if (n < 0)
      return -1;
    if (n == 0)
      break;
    if ((uintmax_t)n > exp - total)
      return -1;
    if (total < SMAC_VFS_HEAD_BYTES) {
      size_t offset = (size_t)total;
      size_t count = SMAC_VFS_HEAD_BYTES - offset;
      if (count > (size_t)n)
        count = (size_t)n;
      if (out_head != NULL)
        memcpy(out_head + offset, buf, count);
      if (out_head_len != NULL)
        *out_head_len = (uint8_t)(offset + count);
    }
    total += (uintmax_t)n;
    smac_sha256_update(&ctx, buf, (size_t)n);
  }
  if (total != exp)
    return -1;
  smac_sha256_final(&ctx, out_digest);
  return 0;
}

static int vfs_list_push(vfs_list *list, const char *rel, const char *lower,
                         int from_overlay, dev_t st_dev, ino_t st_ino,
                         off_t st_size,
                         const uint8_t sha256[SMAC_SHA256_DIGEST_SIZE],
                         const uint8_t head[SMAC_VFS_HEAD_BYTES],
                         uint8_t head_len)
{
  if (list->count == list->cap) {
    size_t ncap = list->cap == 0u ? 64u : list->cap * 2u;
    if (ncap < list->cap || ncap > SIZE_MAX / sizeof(vfs_entry))
      return -1;
    vfs_entry *tmp = realloc(list->items, ncap * sizeof *tmp);
    if (tmp == NULL)
      return -1;
    list->items = tmp;
    list->cap = ncap;
  }
  size_t rlen = strlen(rel) + 1u;
  char *rcopy = malloc(rlen);
  char *lcopy = malloc(rlen);
  if (rcopy == NULL || lcopy == NULL) {
    free(rcopy);
    free(lcopy);
    return -1;
  }
  memcpy(rcopy, rel, rlen);
  memcpy(lcopy, lower, rlen);
  vfs_entry *dst = &list->items[list->count++];
  dst->rel = rcopy;
  dst->lower = lcopy;
  dst->from_overlay = from_overlay;
  dst->st_dev = st_dev;
  dst->st_ino = st_ino;
  dst->st_size = st_size;
  memcpy(dst->sha256, sha256, SMAC_SHA256_DIGEST_SIZE);
  memcpy(dst->head, head, head_len);
  dst->head_len = head_len;
  return 0;
}

static int vfs_cmp_entry(const void *a, const void *b)
{
  const vfs_entry *ea = (const vfs_entry *)a;
  const vfs_entry *eb = (const vfs_entry *)b;
  return strcmp(ea->lower, eb->lower);
}

static int vfs_sort_unique(vfs_list *list)
{
  if (list->count > 1u) {
    qsort(list->items, list->count, sizeof list->items[0], vfs_cmp_entry);
    for (size_t i = 1u; i < list->count; i++) {
      if (strcmp(list->items[i - 1u].lower, list->items[i].lower) == 0)
        return -1;
    }
  }
  return 0;
}

static size_t vfs_hash_str(const char *s)
{
  uint64_t h = 14695981039346656037ULL;
  for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; p++) {
    h ^= (uint64_t)*p;
    h *= 1099511628211ULL;
  }
  return (size_t)h;
}

static void vfs_strset_free(vfs_strset *set)
{
  if (set->slots != NULL) {
    for (size_t i = 0u; i < set->cap; i++)
      free(set->slots[i]);
    free(set->slots);
  }
  set->slots = NULL;
  set->cap = 0u;
  set->used = 0u;
}

static int vfs_strset_insert(vfs_strset *set, const char *s)
{
  if (set->cap == 0u || (set->used + 1u) * 2u > set->cap) {
    size_t ncap = (set->cap == 0u) ? 64u : set->cap * 2u;
    if (ncap < set->cap || ncap > SIZE_MAX / sizeof(char *))
      return -1;
    char **nslots = calloc(ncap, sizeof(char *));
    if (nslots == NULL)
      return -1;
    size_t mask = ncap - 1u;
    for (size_t i = 0u; i < set->cap; i++) {
      if (set->slots[i] == NULL)
        continue;
      size_t idx = vfs_hash_str(set->slots[i]) & mask;
      while (nslots[idx] != NULL)
        idx = (idx + 1u) & mask;
      nslots[idx] = set->slots[i];
    }
    free(set->slots);
    set->slots = nslots;
    set->cap = ncap;
  }
  size_t mask = set->cap - 1u;
  size_t idx = vfs_hash_str(s) & mask;
  while (set->slots[idx] != NULL) {
    if (strcmp(set->slots[idx], s) == 0)
      return 1;
    idx = (idx + 1u) & mask;
  }
  size_t len = strlen(s) + 1u;
  char *copy = malloc(len);
  if (copy == NULL)
    return -1;
  memcpy(copy, s, len);
  set->slots[idx] = copy;
  set->used++;
  return 0;
}

static int vfs_strset_contains(const vfs_strset *set, const char *s)
{
  if (set->cap == 0u)
    return 0;
  size_t mask = set->cap - 1u;
  size_t idx = vfs_hash_str(s) & mask;
  while (set->slots[idx] != NULL) {
    if (strcmp(set->slots[idx], s) == 0)
      return 1;
    idx = (idx + 1u) & mask;
  }
  return 0;
}

static int vfs_scan_dir(int root_fd, int dir_fd, const char *prefix, int depth,
                        int from_overlay, vfs_scan_budget *budget,
                        vfs_list *out, vfs_strset *dirs)
{
  struct stat rst;
  if (fstat(root_fd, &rst) != 0 || !S_ISDIR(rst.st_mode))
    return -1;
  int scan_fd = vfs_reopen_dir_cursor(dir_fd);
  if (scan_fd < 0)
    return -1;
  DIR *dir = fdopendir(scan_fd);
  if (dir == NULL) {
    close(scan_fd);
    return -1;
  }
  vfs_strset dir_names = {0};
  int err = 0;
  for (;;) {
    errno = 0;
    struct dirent *de = readdir(dir);
    if (de == NULL) {
      if (errno != 0)
        err = 1;
      break;
    }
    if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
      continue;
    if (budget->dirents >= (size_t)VFS_MAX_DIRENTS) {
      err = 1;
      break;
    }
    budget->dirents++;
    char dlow[VFS_PATH_CAP];
    size_t dlen = strlen(de->d_name);
    if (dlen == 0u || dlen >= sizeof dlow) {
      err = 1;
      break;
    }
    int bad_name = 0;
    for (size_t i = 0u; i < dlen; i++) {
      unsigned char uc = (unsigned char)de->d_name[i];
      if (de->d_name[i] == '\\' || de->d_name[i] == '/' || uc < 0x20u ||
          uc == 0x7fu) {
        bad_name = 1;
        break;
      }
      dlow[i] = ascii_lower(de->d_name[i]);
    }
    dlow[dlen] = '\0';
    if (bad_name || vfs_strset_insert(&dir_names, dlow) != 0) {
      err = 1;
      break;
    }
    char child[VFS_PATH_CAP];
    int n = prefix[0] == '\0'
                ? snprintf(child, sizeof child, "%s", de->d_name)
                : snprintf(child, sizeof child, "%s/%s", prefix, de->d_name);
    if (n <= 0 || (size_t)n >= sizeof child) {
      err = 1;
      break;
    }
    struct stat st;
    if (fstatat(dir_fd, de->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
      err = 1;
      break;
    }
    if (S_ISLNK(st.st_mode) ||
        (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) {
      err = 1;
      break;
    }
    if (st.st_dev != rst.st_dev) {
      err = 1;
      break;
    }
    if (S_ISDIR(st.st_mode)) {
      char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
      if (depth >= VFS_MAX_DEPTH ||
          vfs_norm_path(child, norm, low, sizeof norm) != 0 ||
          vfs_strset_insert(dirs, low) < 0) {
        err = 1;
        break;
      }
      int sub = vfs_open_dir_beneath(root_fd, child, &st);
      if (sub < 0) {
        err = 1;
        break;
      }
      int rc = vfs_scan_dir(root_fd, sub, child, depth + 1, from_overlay, budget,
                            out, dirs);
      close(sub);
      if (rc != 0) {
        err = 1;
        break;
      }
    } else if (S_ISREG(st.st_mode)) {
      if (st.st_nlink != 1 || st.st_size < 0 ||
          budget->entries >= (size_t)VFS_MAX_ENTRIES ||
          (uint64_t)st.st_size > VFS_MAX_FILE_BYTES ||
          (uint64_t)st.st_size > VFS_MAX_TOTAL_BYTES - budget->total_bytes) {
        err = 1;
        break;
      }
      struct stat st1, st2;
      int rfd = vfs_open_reg_beneath(root_fd, child, &st, &st1);
      if (rfd < 0) {
        err = 1;
        break;
      }
      uint8_t dig[SMAC_SHA256_DIGEST_SIZE];
      uint8_t head[SMAC_VFS_HEAD_BYTES], head_len;
      if (vfs_hash_fd_exact(rfd, st1.st_size, dig, head, &head_len) != 0 ||
          fstat(rfd, &st2) != 0 || !vfs_stat_match(&st2, &st1)) {
        close(rfd);
        err = 1;
        break;
      }
      close(rfd);
      budget->entries++;
      budget->total_bytes += (uint64_t)st1.st_size;
      char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
      if (vfs_norm_path(child, norm, low, sizeof norm) != 0 ||
          vfs_list_push(out, norm, low, from_overlay, st1.st_dev, st1.st_ino,
                        st1.st_size, dig, head, head_len) != 0) {
        err = 1;
        break;
      }
    }
  }
  vfs_strset_free(&dir_names);
  closedir(dir);
  return err ? -1 : 0;
}

static int vfs_has_path_prefix_conflict(const vfs_list *merged)
{
  for (size_t i = 0u; i < merged->count; i++) {
    const char *low = merged->items[i].lower;
    const char *p = low;
    const char *slash;
    while ((slash = strchr(p, '/')) != NULL) {
      size_t plen = (size_t)(slash - low);
      size_t lo = 0u, hi = merged->count;
      while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        const char *cand = merged->items[mid].lower;
        int cmp = strncmp(low, cand, plen);
        if (cmp == 0) {
          if (cand[plen] == '\0')
            return 1;
          cmp = -1;
        }
        if (cmp < 0)
          hi = mid;
        else
          lo = mid + 1u;
      }
      p = slash + 1;
    }
  }
  return 0;
}

static int vfs_merge(const vfs_list *base, const vfs_list *overlay,
                     const vfs_strset *base_dirs,
                     const vfs_strset *overlay_dirs,
                     vfs_list *merged)
{
  size_t i = 0u, j = 0u;
  while (i < base->count && j < overlay->count) {
    int c = strcmp(base->items[i].lower, overlay->items[j].lower);
    const vfs_entry *pick = NULL;
    if (c < 0) {
      pick = &base->items[i++];
    } else if (c > 0) {
      pick = &overlay->items[j++];
    } else {
      pick = &overlay->items[j++];
      i++;
    }
    if (vfs_list_push(merged, pick->rel, pick->lower, pick->from_overlay,
                      pick->st_dev, pick->st_ino, pick->st_size,
                      pick->sha256, pick->head, pick->head_len) != 0)
      return -1;
  }
  while (i < base->count) {
    const vfs_entry *e = &base->items[i++];
    if (vfs_list_push(merged, e->rel, e->lower, e->from_overlay, e->st_dev,
                      e->st_ino, e->st_size, e->sha256, e->head, e->head_len) != 0)
      return -1;
  }
  while (j < overlay->count) {
    const vfs_entry *e = &overlay->items[j++];
    if (vfs_list_push(merged, e->rel, e->lower, e->from_overlay, e->st_dev,
                      e->st_ino, e->st_size, e->sha256, e->head, e->head_len) != 0)
      return -1;
  }
  if (vfs_has_path_prefix_conflict(merged))
    return -1;
  for (i = 0u; i < merged->count; i++) {
    if (vfs_strset_contains(base_dirs, merged->items[i].lower) ||
        vfs_strset_contains(overlay_dirs, merged->items[i].lower))
      return -1;
  }
  return 0;
}

static int vfs_open_root_dir(const char *path)
{
  if (path == NULL || path[0] == '\0')
    return -1;
  const char *p = path;
  while (*p != '\0') {
    while (*p == '/')
      p++;
    if (*p == '\0')
      break;
    const char *slash = strchr(p, '/');
    size_t slen = (slash != NULL) ? (size_t)(slash - p) : strlen(p);
    if (slen >= VFS_PATH_CAP || (slen == 2u && p[0] == '.' && p[1] == '.'))
      return -1;
    p += slen;
  }
  int fd = vfs_openat2_noatime(
      AT_FDCWD, path,
      (uint64_t)(O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC),
      (path[0] == '/') ? (uint64_t)SMAC_RESOLVE_NO_SYMLINKS
                       : (uint64_t)(SMAC_RESOLVE_BENEATH |
                                    SMAC_RESOLVE_NO_SYMLINKS));
  if (fd < 0)
    return -1;
  struct stat st;
  if (fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode)) {
    close(fd);
    return -1;
  }
  return fd;
}

smac_vfs *smac_vfs_open_overlays(const char *base_root,
                                 const char *const *overlays,
                                 size_t overlay_count)
{
  if (!vfs_runtime_supported() || !base_root || !*base_root ||
      overlay_count > SMAC_VFS_MAX_OVERLAYS ||
      (overlay_count > 0u && !overlays))
    return NULL;
  smac_vfs *vfs = calloc(1u, sizeof *vfs);
  if (vfs == NULL)
    return NULL;
  for (size_t i = 0u; i < 1u + SMAC_VFS_MAX_OVERLAYS; i++)
    vfs->root_fds[i] = -1;
  vfs->overlay_count = overlay_count;
  vfs_list cur = {0}, layer = {0}, merged = {0};
  vfs_strset base_dirs = {0};
  vfs_strset base_files = {0};
  vfs_strset overlay_dirs = {0};
  vfs_scan_budget budget = {0};
  vfs->root_fds[0] = vfs_open_root_dir(base_root);
  if (vfs->root_fds[0] < 0)
    goto fail;
  for (size_t k = 0u; k < overlay_count; k++) {
    if (!overlays[k] || !overlays[k][0])
      goto fail;
    vfs->root_fds[1u + k] = vfs_open_root_dir(overlays[k]);
    if (vfs->root_fds[1u + k] < 0)
      goto fail;
  }
  if (vfs_scan_dir(vfs->root_fds[0], vfs->root_fds[0], "", 0, 0, &budget, &cur,
                   &base_dirs) != 0 ||
      vfs_sort_unique(&cur) != 0)
    goto fail;
  for (size_t i = 0u; i < cur.count; i++) {
    if (vfs_strset_insert(&base_files, cur.items[i].lower) < 0)
      goto fail;
  }
  if (overlay_count == 0u) {
    if (vfs_merge(&cur, &layer, &base_dirs, &overlay_dirs, &merged) != 0)
      goto fail;
    vfs_free_entries(cur.items, cur.count);
    cur = merged;
    memset(&merged, 0, sizeof merged);
  } else {
    for (size_t k = 1u; k <= overlay_count; k++) {
      int rfd = vfs->root_fds[k];
      if (vfs_scan_dir(rfd, rfd, "", 0, (int)k, &budget, &layer,
                       &overlay_dirs) != 0 ||
          vfs_sort_unique(&layer) != 0 ||
          vfs_merge(&cur, &layer, &base_dirs, &overlay_dirs, &merged) != 0)
        goto fail;
      vfs_free_entries(layer.items, layer.count);
      memset(&layer, 0, sizeof layer);
      vfs_free_entries(cur.items, cur.count);
      cur = merged;
      memset(&merged, 0, sizeof merged);
    }
  }
  if (cur.count > 0u) {
    size_t cap = 16u;
    if (cur.count > SIZE_MAX / 2u) {
      errno = ENOMEM;
      goto fail;
    }
    while (cap < 2u * cur.count) {
      if (cap > SIZE_MAX / 2u) {
        errno = ENOMEM;
        goto fail;
      }
      cap *= 2u;
    }
    if (cap > SIZE_MAX / sizeof *vfs->hash_slots) {
      errno = ENOMEM;
      goto fail;
    }
    vfs->hash_slots = malloc(cap * sizeof *vfs->hash_slots);
    if (vfs->hash_slots == NULL)
      goto fail;
    vfs->hash_cap = cap;
    for (size_t i = 0u; i < cap; i++)
      vfs->hash_slots[i] = SIZE_MAX;
    for (size_t i = 0u; i < cur.count; i++) {
      cur.items[i].path_hash = smac_vfs_path_hash(cur.items[i].lower);
      if (cur.items[i].path_hash == 0u)
        continue;
      size_t slot = (size_t)(cur.items[i].path_hash & (uint64_t)(cap - 1u));
      while (vfs->hash_slots[slot] != SIZE_MAX)
        slot = (slot + 1u) & (cap - 1u);
      vfs->hash_slots[slot] = i;
    }
  }
  vfs->entries = cur.items;
  vfs->count = cur.count;
  vfs->base_files = base_files;
  vfs->base_dirs = base_dirs;
  vfs->overlay_dirs = overlay_dirs;
  return vfs;

fail: {
    int saved_errno = errno;
    vfs_strset_free(&base_files);
    vfs_strset_free(&base_dirs);
    vfs_strset_free(&overlay_dirs);
    vfs_free_entries(cur.items, cur.count);
    vfs_free_entries(layer.items, layer.count);
    vfs_free_entries(merged.items, merged.count);
    smac_vfs_close(vfs);
    errno = saved_errno;
    return NULL;
  }
}

smac_vfs *smac_vfs_open(const char *base_root, const char *overlay_root)
{
  return smac_vfs_open_overlays(
      base_root, (overlay_root && *overlay_root) ? &overlay_root : NULL,
      (overlay_root && *overlay_root) ? 1u : 0u);
}

const char *smac_vfs_find_by_hash(const smac_vfs *vfs, uint64_t path_hash)
{
  if (vfs == NULL || path_hash == 0u || vfs->hash_slots == NULL ||
      vfs->hash_cap == 0u)
    return NULL;
  size_t slot = (size_t)(path_hash & (uint64_t)(vfs->hash_cap - 1u));
  size_t best = SIZE_MAX;
  while (vfs->hash_slots[slot] != SIZE_MAX) {
    size_t idx = vfs->hash_slots[slot];
    if (vfs->entries[idx].path_hash == path_hash && idx < best)
      best = idx;
    slot = (slot + 1u) & (vfs->hash_cap - 1u);
  }
  return best == SIZE_MAX ? NULL : vfs->entries[best].rel;
}

void smac_vfs_close(smac_vfs *vfs)
{
  if (vfs == NULL)
    return;
  for (size_t i = 0u; i <= vfs->overlay_count && i < 1u + SMAC_VFS_MAX_OVERLAYS;
       i++) {
    if (vfs->root_fds[i] >= 0)
      close(vfs->root_fds[i]);
  }
  free(vfs->hash_slots);
  vfs->hash_cap = 0u;
  vfs_free_entries(vfs->entries, vfs->count);
  vfs_strset_free(&vfs->base_files);
  vfs_strset_free(&vfs->base_dirs);
  vfs_strset_free(&vfs->overlay_dirs);
  free(vfs);
}

static const vfs_entry *vfs_find(const smac_vfs *vfs, const char *relpath)
{
  if (vfs == NULL || relpath == NULL || vfs->count == 0u)
    return NULL;
  char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
  if (vfs_norm_path(relpath, norm, low, sizeof norm) != 0)
    return NULL;
  size_t lo = 0u, hi = vfs->count;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2u;
    int c = strcmp(low, vfs->entries[mid].lower);
    if (c == 0)
      return &vfs->entries[mid];
    if (c < 0)
      hi = mid;
    else
      lo = mid + 1u;
  }
  return NULL;
}

size_t smac_vfs_count(const smac_vfs *vfs)
{
  return vfs != NULL ? vfs->count : 0u;
}

const char *smac_vfs_entry_path(const smac_vfs *vfs, size_t idx)
{
  if (vfs == NULL || idx >= vfs->count)
    return NULL;
  return vfs->entries[idx].rel;
}

int smac_vfs_exists(const smac_vfs *vfs, const char *relpath)
{
  return vfs_find(vfs, relpath) != NULL ? 1 : 0;
}

static int vfs_entry_root_fd(const smac_vfs *vfs, const vfs_entry *ent)
{
  if (ent->from_overlay < 0 ||
      (size_t)ent->from_overlay > vfs->overlay_count)
    return -1;
  return vfs->root_fds[(size_t)ent->from_overlay];
}

static int vfs_open_entry(const smac_vfs *vfs, const vfs_entry *ent,
                          struct stat *out_st)
{
  int root_fd = vfs_entry_root_fd(vfs, ent);
  if (root_fd < 0)
    return -1;
  struct stat expect;
  memset(&expect, 0, sizeof expect);
  expect.st_mode = S_IFREG;
  expect.st_dev = ent->st_dev;
  expect.st_ino = ent->st_ino;
  expect.st_size = ent->st_size;
  return vfs_open_reg_beneath(root_fd, ent->rel, &expect, out_st);
}

int smac_vfs_read_file(const smac_vfs *vfs, const char *relpath,
                       size_t max_bytes, uint8_t **out_buf, size_t *out_len)
{
  if (out_buf == NULL || out_len == NULL)
    return -1;
  *out_buf = NULL;
  *out_len = 0u;
  const vfs_entry *ent = vfs_find(vfs, relpath);
  if (ent == NULL || ent->st_size < 0 ||
      (uintmax_t)ent->st_size > (uintmax_t)max_bytes ||
      (uintmax_t)ent->st_size > (uintmax_t)(SIZE_MAX - 1u))
    return -1;
  struct stat st1, st2;
  int fd = vfs_open_entry(vfs, ent, &st1);
  if (fd < 0)
    return -1;
  size_t sz = (size_t)ent->st_size;
  uint8_t *buf = malloc(sz > 0u ? sz : 1u);
  if (buf == NULL) {
    close(fd);
    return -1;
  }
  size_t off = 0u;
  while (off < sz) {
    ssize_t n = read(fd, buf + off, sz - off);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0) {
      free(buf);
      close(fd);
      return -1;
    }
    off += (size_t)n;
  }
  uint8_t extra = 0u;
  ssize_t tail;
  do {
    tail = read(fd, &extra, 1u);
  } while (tail < 0 && errno == EINTR);
  if (tail != 0 || fstat(fd, &st2) != 0 || !vfs_stat_match(&st2, &st1)) {
    free(buf);
    close(fd);
    return -1;
  }
  close(fd);
  uint8_t actual[SMAC_SHA256_DIGEST_SIZE];
  if (smac_sha256_buf(buf, sz, actual) != 0 ||
      memcmp(actual, ent->sha256, sizeof actual) != 0) {
    free(buf);
    return -1;
  }
  *out_buf = buf;
  *out_len = sz;
  return 0;
}

int smac_vfs_entry_head(const smac_vfs *vfs, const char *relpath,
                        uint8_t *out_buf, size_t cap,
                        size_t *out_copied, size_t *out_total_len)
{
  if (out_copied != NULL)
    *out_copied = 0u;
  if (out_total_len != NULL)
    *out_total_len = 0u;
  if (out_buf == NULL || cap == 0u || cap > SMAC_VFS_HEAD_BYTES ||
      out_copied == NULL)
    return -1;
  const vfs_entry *ent = vfs_find(vfs, relpath);
  if (ent == NULL || ent->st_size < 0 ||
      (uintmax_t)ent->st_size > (uintmax_t)SIZE_MAX)
    return -1;
  size_t avail = (size_t)ent->head_len;
  size_t to_copy = avail < cap ? avail : cap;
  if (to_copy > 0u)
    memcpy(out_buf, ent->head, to_copy);
  *out_copied = to_copy;
  if (out_total_len != NULL)
    *out_total_len = (size_t)ent->st_size;
  return 0;
}

int smac_vfs_hash_file(const smac_vfs *vfs, const char *relpath,
                       uint8_t out_digest[SMAC_SHA256_DIGEST_SIZE])
{
  if (out_digest == NULL)
    return -1;
  const vfs_entry *ent = vfs_find(vfs, relpath);
  if (ent == NULL)
    return -1;
  struct stat st1, st2;
  int fd = vfs_open_entry(vfs, ent, &st1);
  if (fd < 0)
    return -1;
  int rc = vfs_hash_fd_exact(fd, ent->st_size, out_digest, NULL, NULL);
  if (rc != 0 || fstat(fd, &st2) != 0 || !vfs_stat_match(&st2, &st1)) {
    close(fd);
    return -1;
  }
  close(fd);
  if (memcmp(out_digest, ent->sha256, SMAC_SHA256_DIGEST_SIZE) != 0)
    return -1;
  return 0;
}

static int hex_val(char c)
{
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return 10 + (c - 'a');
  return -1;
}

static int vfs_read_manifest_fd(int fd, const struct stat *st1,
                                uint8_t **out_buf, size_t *out_len)
{
  size_t sz = (size_t)st1->st_size;
  uint8_t *buf = malloc(sz > 0u ? sz : 1u);
  if (buf == NULL) {
    close(fd);
    return -1;
  }
  size_t off = 0u;
  while (off < sz) {
    ssize_t n = read(fd, buf + off, sz - off);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0) {
      free(buf);
      close(fd);
      return -1;
    }
    off += (size_t)n;
  }
  uint8_t extra = 0u;
  ssize_t tail;
  do {
    tail = read(fd, &extra, 1u);
  } while (tail < 0 && errno == EINTR);
  struct stat st2;
  int ok = (tail == 0 && fstat(fd, &st2) == 0 && vfs_stat_match(&st2, st1));
  close(fd);
  if (!ok) {
    free(buf);
    return -1;
  }
  *out_buf = buf;
  *out_len = sz;
  return 0;
}

static int vfs_read_manifest_buf(const char *path, uint8_t **out_buf,
                                 size_t *out_len)
{
  *out_buf = NULL;
  *out_len = 0u;
  int pfd = open(path, O_PATH | O_CLOEXEC);
  if (pfd < 0)
    return -1;
  struct stat st0, st1;
  int fd = -1;
  if (fstat(pfd, &st0) == 0 && S_ISREG(st0.st_mode) && st0.st_size >= 0 &&
      (uintmax_t)st0.st_size <= 4u * 1024u * 1024u) {
    fd = vfs_reopen_reg_from_pathfd(pfd, &st1);
  }
  close(pfd);
  if (fd < 0 || !vfs_stat_match(&st1, &st0)) {
    if (fd >= 0)
      close(fd);
    return -1;
  }
  return vfs_read_manifest_fd(fd, &st1, out_buf, out_len);
}

enum vfs_verify_status {
  VFS_VERIFY_OK = 0,
  VFS_VERIFY_MISSING,
  VFS_VERIFY_MISMATCHED,
  VFS_VERIFY_READ_ERR
};

static enum vfs_verify_status vfs_verify_entry_fd(
    int rfd, const struct stat *st1, const vfs_entry *ent,
    const uint8_t expected[SMAC_SHA256_DIGEST_SIZE], uint64_t *bytes_budget)
{
  struct stat st2;
  *bytes_budget -= (uint64_t)st1->st_size;

  uint8_t actual[SMAC_SHA256_DIGEST_SIZE];
  int ok = vfs_hash_fd_exact(rfd, st1->st_size, actual, NULL, NULL) == 0 &&
           fstat(rfd, &st2) == 0 && vfs_stat_match(&st2, st1);
  close(rfd);
  if (!ok)
    return VFS_VERIFY_READ_ERR;
  if (st1->st_dev == ent->st_dev && st1->st_ino == ent->st_ino &&
      st1->st_size == ent->st_size &&
      memcmp(actual, ent->sha256, sizeof actual) == 0 &&
      memcmp(actual, expected, sizeof actual) == 0)
    return VFS_VERIFY_OK;
  return VFS_VERIFY_MISMATCHED;
}

static enum vfs_verify_status vfs_verify_entry_live(
    const smac_vfs *vfs, const vfs_entry *ent,
    const uint8_t expected[SMAC_SHA256_DIGEST_SIZE], uint64_t *bytes_budget)
{
  int root_fd = vfs_entry_root_fd(vfs, ent);
  if (root_fd < 0)
    return VFS_VERIFY_READ_ERR;
  struct stat pre, st1;
  struct smac_open_how how = {
    .flags = O_PATH | O_CLOEXEC,
    .resolve = SMAC_RESOLVE_BENEATH | SMAC_RESOLVE_NO_SYMLINKS |
               SMAC_RESOLVE_NO_XDEV
  };
  long pfd = syscall(SYS_openat2, root_fd, ent->rel, &how, sizeof how);
  if (pfd < 0)
    return (errno == ENOENT || errno == ENOTDIR) ? VFS_VERIFY_MISSING
                                                 : VFS_VERIFY_READ_ERR;
  if (fstat((int)pfd, &pre) != 0 || !S_ISREG(pre.st_mode) ||
      pre.st_nlink != 1 || pre.st_size < 0 ||
      (uint64_t)pre.st_size > VFS_MAX_FILE_BYTES) {
    close((int)pfd);
    return VFS_VERIFY_READ_ERR;
  }
  int rfd = vfs_reopen_reg_from_pathfd((int)pfd, &st1);
  close((int)pfd);
  if (rfd < 0 || st1.st_size < 0 || st1.st_size != pre.st_size ||
      (uint64_t)st1.st_size > VFS_MAX_FILE_BYTES ||
      (uint64_t)st1.st_size > *bytes_budget) {
    if (rfd >= 0)
      close(rfd);
    return VFS_VERIFY_READ_ERR;
  }
  return vfs_verify_entry_fd(rfd, &st1, ent, expected, bytes_budget);
}

static int vfs_has_root_descendant(const smac_vfs *vfs, const char *low,
                                   int want_overlay)
{
  size_t len = strlen(low);
  size_t lo = 0u, hi = vfs->count;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2u;
    if (strcmp(vfs->entries[mid].lower, low) <= 0)
      lo = mid + 1u;
    else
      hi = mid;
  }
  for (size_t i = lo; i < vfs->count; i++) {
    const char *cand = vfs->entries[i].lower;
    if (strncmp(cand, low, len) != 0)
      break;
    if (cand[len] == '/' &&
        ((vfs->entries[i].from_overlay != 0) == (want_overlay != 0)))
      return 1;
  }
  return 0;
}

static int vfs_count_extra_dir(const smac_vfs *vfs, int root_fd, int dir_fd,
                               const char *prefix, int depth, int is_overlay,
                               size_t *dirents, const vfs_strset *seen,
                               vfs_strset *extra_seen, vfs_strset *live_base_files,
                               vfs_strset *live_base_dirs)
{
  struct stat rst;
  if (fstat(root_fd, &rst) != 0 || !S_ISDIR(rst.st_mode))
    return -1;

  int dup_fd = vfs_reopen_dir_cursor(dir_fd);
  if (dup_fd < 0)
    return -1;
  DIR *dir = fdopendir(dup_fd);
  if (dir == NULL) {
    close(dup_fd);
    return -1;
  }
  vfs_strset dir_names = {0};
  int err = 0;
  for (;;) {
    errno = 0;
    struct dirent *de = readdir(dir);
    if (de == NULL) {
      err = errno != 0;
      break;
    }
    if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
      continue;
    if (*dirents >= (size_t)VFS_MAX_DIRENTS) {
      err = 1;
      break;
    }
    (*dirents)++;

    size_t len = strlen(de->d_name);
    char dlow[VFS_PATH_CAP];
    if (len == 0u || len >= sizeof dlow) {
      err = 1;
      break;
    }
    for (size_t i = 0u; i < len; i++) {
      unsigned char c = (unsigned char)de->d_name[i];
      if (c == '\\' || c == '/' || c < 0x20u || c == 0x7fu) {
        err = 1;
        break;
      }
      dlow[i] = ascii_lower(de->d_name[i]);
    }
    if (err)
      break;
    dlow[len] = '\0';
    if (vfs_strset_insert(&dir_names, dlow) != 0) {
      err = 1;
      break;
    }

    char child[VFS_PATH_CAP];
    int n = prefix[0] == '\0'
                ? snprintf(child, sizeof child, "%s", de->d_name)
                : snprintf(child, sizeof child, "%s/%s", prefix, de->d_name);
    if (n <= 0 || (size_t)n >= sizeof child) {
      err = 1;
      break;
    }
    struct stat st;
    if (fstatat(dir_fd, de->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
      err = 1;
      break;
    }
    if (S_ISLNK(st.st_mode)) {
      err = 1;
      break;
    }
    if (st.st_dev != rst.st_dev) {
      err = 1;
      break;
    }
    char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
    if (vfs_norm_path(child, norm, low, sizeof norm) != 0) {
      err = 1;
      break;
    }
    const vfs_entry *ent = vfs_find(vfs, norm);
    int active_listed = (ent != NULL &&
                         ((is_overlay != 0) == (ent->from_overlay != 0)) &&
                         vfs_strset_contains(seen, low));
    int is_dir = S_ISDIR(st.st_mode) != 0;
    if (!is_dir && !S_ISREG(st.st_mode)) {
      if (active_listed)
        continue;
      err = 1;
      break;
    }
    if (is_dir) {
      if (is_overlay == 0) {
        if ((ent != NULL && ent->from_overlay != 0) ||
            vfs_strset_insert(live_base_dirs, low) < 0) {
          err = 1;
          break;
        }
      } else {
        if ((ent != NULL && ent->from_overlay == 0) ||
            vfs_strset_contains(live_base_files, low)) {
          err = 1;
          break;
        }
      }
      if (depth >= VFS_MAX_DEPTH) {
        err = 1;
        break;
      }
      int sub = vfs_open_dir_beneath(root_fd, child, &st);
      if (sub < 0) {
        err = 1;
        break;
      }
      int rc = vfs_count_extra_dir(vfs, root_fd, sub, child, depth + 1,
                                   is_overlay, dirents, seen, extra_seen,
                                   live_base_files, live_base_dirs);
      close(sub);
      if (rc != 0) {
        err = 1;
        break;
      }
    } else {
      if (!(st.st_nlink == 1 || active_listed)) {
        err = 1;
        break;
      }
      if (is_overlay == 0) {
        if ((ent != NULL && ent->from_overlay != 0 &&
             !vfs_strset_contains(&vfs->base_files, low)) ||
            vfs_strset_contains(&vfs->overlay_dirs, low) ||
            vfs_has_root_descendant(vfs, low, 1) ||
            vfs_strset_insert(live_base_files, low) < 0) {
          err = 1;
          break;
        }
      } else {
        if ((ent != NULL && ent->from_overlay == 0) ||
            vfs_has_root_descendant(vfs, low, 0) ||
            vfs_strset_contains(&vfs->base_dirs, low) ||
            vfs_strset_contains(live_base_dirs, low) ||
            (ent == NULL && vfs_strset_contains(live_base_files, low))) {
          err = 1;
          break;
        }
      }
      if (!vfs_strset_contains(seen, low) &&
          vfs_strset_insert(extra_seen, low) < 0) {
        err = 1;
        break;
      }
    }
  }
  vfs_strset_free(&dir_names);
  closedir(dir);
  return err ? -1 : 0;
}

typedef struct {
  char *norm;
  uint8_t expected[SMAC_SHA256_DIGEST_SIZE];
} vfs_manifest_item;

int smac_vfs_verify_manifest(const smac_vfs *vfs, const char *manifest_path,
                             smac_vfs_manifest_report *report)
{
  if (vfs == NULL || manifest_path == NULL || report == NULL)
    return -1;
  memset(report, 0, sizeof *report);
  uint8_t *mbuf = NULL;
  size_t mlen = 0u;
  if (vfs_read_manifest_buf(manifest_path, &mbuf, &mlen) != 0)
    return -1;
  if (mlen > 0u && memchr(mbuf, '\0', mlen) != NULL) {
    free(mbuf);
    return -1;
  }
  vfs_strset seen = {0};
  vfs_strset extra_seen = {0};
  vfs_strset live_base_files = {0}, live_base_dirs = {0};
  vfs_manifest_item *items = NULL;
  size_t count = 0u, cap = 0u;
  int rc = -1;
  char line[1024];
  size_t pos = 0u;
  int parse_err = 0;
  while (pos < mlen) {
    const uint8_t *nl = memchr(mbuf + pos, '\n', mlen - pos);
    size_t end = (nl != NULL) ? (size_t)(nl - mbuf) : mlen;
    size_t raw_len = end - pos;
    if (raw_len >= sizeof line) {
      parse_err = 1;
      break;
    }
    memcpy(line, mbuf + pos, raw_len);
    pos = (nl != NULL) ? (end + 1u) : mlen;
    size_t len = raw_len;
    if (len > 0u && line[len - 1u] == '\r')
      len--;
    if (memchr(line, '\r', len) != NULL) {
      parse_err = 1;
      break;
    }
    line[len] = '\0';
    if (len == 0u || line[0] == '#')
      continue;
    if (count >= (size_t)VFS_MAX_MANIFEST_ENTRIES) {
      parse_err = 1;
      break;
    }
    if (len < 67u || line[64] != ' ' || line[65] != ' ') {
      parse_err = 1;
      break;
    }
    uint8_t expected[SMAC_SHA256_DIGEST_SIZE];
    for (size_t i = 0u; i < SMAC_SHA256_DIGEST_SIZE; i++) {
      int hi = hex_val(line[i * 2u]);
      int lo = hex_val(line[i * 2u + 1u]);
      if (hi < 0 || lo < 0) {
        parse_err = 1;
        break;
      }
      expected[i] = (uint8_t)((hi << 4) | lo);
    }
    if (parse_err)
      break;
    const char *rel = line + 66u;
    if (rel[0] == '.' && rel[1] == '/')
      rel += 2;
    char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
    if (vfs_norm_path(rel, norm, low, sizeof norm) != 0 ||
        vfs_strset_insert(&seen, low) != 0) {
      parse_err = 1;
      break;
    }
    if (count == cap) {
      size_t next_cap = cap == 0u ? 64u : cap * 2u;
      if (next_cap < cap || next_cap > SIZE_MAX / sizeof *items)
        goto cleanup;
      vfs_manifest_item *next = realloc(items, next_cap * sizeof *items);
      if (next == NULL)
        goto cleanup;
      items = next;
      cap = next_cap;
    }
    size_t nlen = strlen(norm) + 1u;
    char *ncopy = malloc(nlen);
    if (ncopy == NULL)
      goto cleanup;
    memcpy(ncopy, norm, nlen);
    items[count].norm = ncopy;
    memcpy(items[count].expected, expected, sizeof expected);
    count++;
  }
  free(mbuf);
  mbuf = NULL;
  if (parse_err || count == 0u)
    goto cleanup;

  report->total_entries = count;
  uint64_t bytes_budget = VFS_MAX_TOTAL_BYTES;
  for (size_t i = 0u; i < count; i++) {
    const vfs_entry *ent = vfs_find(vfs, items[i].norm);
    if (ent == NULL) {
      report->missing++;
      continue;
    }
    switch (vfs_verify_entry_live(vfs, ent, items[i].expected, &bytes_budget)) {
      case VFS_VERIFY_OK:
        report->verified_ok++;
        break;
      case VFS_VERIFY_MISSING:
        report->missing++;
        break;
      case VFS_VERIFY_MISMATCHED:
        report->mismatched++;
        break;
      case VFS_VERIFY_READ_ERR:
        report->read_errors++;
        break;
    }
  }
  size_t dirents = 0u;
  for (size_t k = 0u; k <= vfs->overlay_count; k++) {
    int rfd = vfs->root_fds[k];
    if (rfd >= 0 &&
        vfs_count_extra_dir(vfs, rfd, rfd, "", 0, (int)k, &dirents, &seen,
                            &extra_seen, &live_base_files,
                            &live_base_dirs) != 0)
      goto cleanup;
  }
  for (size_t i = 0u; i < vfs->count; i++) {
    if (!vfs_strset_contains(&seen, vfs->entries[i].lower) &&
        vfs_strset_insert(&extra_seen, vfs->entries[i].lower) < 0)
      goto cleanup;
  }
  report->extra = extra_seen.used;
  rc = 0;

cleanup:
  free(mbuf);
  for (size_t i = 0u; i < count; i++)
    free(items[i].norm);
  free(items);
  vfs_strset_free(&live_base_dirs);
  vfs_strset_free(&live_base_files);
  vfs_strset_free(&extra_seen);
  vfs_strset_free(&seen);
  return rc;
}
