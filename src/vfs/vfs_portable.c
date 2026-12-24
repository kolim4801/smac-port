/* SPDX-License-Identifier: GPL-3.0-or-later */
/* vfs_portable: core containers, OS helpers, scan, and open/close. */
#if !defined(_WIN32)
#define _XOPEN_SOURCE 700
#endif

#include "vfs/vfs.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

enum {
  VFS_MAX_DEPTH = 32,
  VFS_PATH_CAP = 512,
  VFS_MAX_ENTRIES = 16384u,
  VFS_MAX_MANIFEST_ENTRIES = 16384u,
  VFS_MAX_DIRENTS = 32768u,
  VFS_MAX_MANIFEST_BYTES = 4u * 1024u * 1024u
};

static const uint64_t VFS_MAX_FILE_BYTES = (uint64_t)128u * 1024u * 1024u;
static const uint64_t VFS_MAX_TOTAL_BYTES = (uint64_t)2u * 1024u * 1024u * 1024u;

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
  uint64_t dev;
  uint64_t ino;
  uint64_t size;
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
  char *root_paths[1 + SMAC_VFS_MAX_OVERLAYS];
  uint64_t root_devs[1 + SMAC_VFS_MAX_OVERLAYS];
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
  if (in[1] == ':' || in[0] == ':')
    return -1;
  size_t len = strlen(in);
  if (len >= cap)
    return -1;
  size_t seg_len = 0u;
  size_t seg_dots = 0u;
  for (size_t i = 0u; i < len; i++) {
    unsigned char uc = (unsigned char)in[i];
    if (uc < 0x20u || uc >= 0x7fu)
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
    if (out != NULL)
      out[i] = ch;
    if (out_lower != NULL)
      out_lower[i] = ascii_lower(ch);
  }
  if (seg_len == 0u || (seg_dots == seg_len && (seg_len == 1u || seg_len == 2u)))
    return -1;
  if (out != NULL)
    out[len] = '\0';
  if (out_lower != NULL)
    out_lower[len] = '\0';
  return 0;
}

static size_t vfs_hash_str(const char *s)
{
  size_t hash = (sizeof(size_t) >= 8u) ? 14695981039346656037ULL : 2166136261U;
  for (; *s != '\0'; s++) {
    hash ^= (unsigned char)*s;
    hash *= (sizeof(size_t) >= 8u) ? 1099511628211ULL : 16777619U;
  }
  return hash;
}

static void vfs_strset_free(vfs_strset *set)
{
  if (set == NULL)
    return;
  if (set->slots != NULL) {
    for (size_t i = 0u; i < set->cap; i++) {
      free(set->slots[i]);
    }
    free(set->slots);
  }
  set->slots = NULL;
  set->cap = 0u;
  set->used = 0u;
}

static int vfs_strset_contains(const vfs_strset *set, const char *s)
{
  if (set == NULL || set->slots == NULL || set->cap == 0u || s == NULL)
    return 0;
  size_t idx = vfs_hash_str(s) % set->cap;
  for (size_t i = 0u; i < set->cap; i++) {
    size_t slot = (idx + i) % set->cap;
    if (set->slots[slot] == NULL)
      return 0;
    if (strcmp(set->slots[slot], s) == 0)
      return 1;
  }
  return 0;
}

static int vfs_strset_insert(vfs_strset *set, const char *s)
{
  if (set == NULL || s == NULL)
    return -1;
  if (vfs_strset_contains(set, s))
    return 1;
  if (set->used * 2u >= set->cap) {
    size_t ncap = (set->cap == 0u) ? 16u : set->cap * 2u;
    char **nslots = calloc(ncap, sizeof *nslots);
    if (nslots == NULL)
      return -1;
    for (size_t i = 0u; i < set->cap; i++) {
      if (set->slots != NULL && set->slots[i] != NULL) {
        size_t idx = vfs_hash_str(set->slots[i]) % ncap;
        for (size_t j = 0u; j < ncap; j++) {
          size_t slot = (idx + j) % ncap;
          if (nslots[slot] == NULL) {
            nslots[slot] = set->slots[i];
            break;
          }
        }
      }
    }
    free(set->slots);
    set->slots = nslots;
    set->cap = ncap;
  }
  size_t rlen = strlen(s) + 1u;
  char *dup = malloc(rlen);
  if (dup == NULL)
    return -1;
  memcpy(dup, s, rlen);
  size_t idx = vfs_hash_str(dup) % set->cap;
  for (size_t i = 0u; i < set->cap; i++) {
    size_t slot = (idx + i) % set->cap;
    if (set->slots[slot] == NULL) {
      set->slots[slot] = dup;
      set->used++;
      return 0;
    }
  }
  free(dup);
  return -1;
}

static void vfs_free_entries(vfs_entry *items, size_t n)
{
  if (items == NULL)
    return;
  for (size_t i = 0u; i < n; i++) {
    free(items[i].rel);
    free(items[i].lower);
  }
  free(items);
}

static int vfs_list_push(vfs_list *list, const char *rel, const char *lower,
                         int from_overlay, uint64_t dev, uint64_t ino,
                         uint64_t size,
                         const uint8_t sha256[SMAC_SHA256_DIGEST_SIZE],
                         const uint8_t head[SMAC_VFS_HEAD_BYTES],
                         uint8_t head_len)
{
  if (list->count == list->cap) {
    size_t ncap = (list->cap == 0u) ? 64u : list->cap * 2u;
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
  dst->dev = dev;
  dst->ino = ino;
  dst->size = size;
  memcpy(dst->sha256, sha256, SMAC_SHA256_DIGEST_SIZE);
  if (head != NULL && head_len > 0u)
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
                      pick->dev, pick->ino, pick->size,
                      pick->sha256, pick->head, pick->head_len) != 0)
      return -1;
  }
  while (i < base->count) {
    const vfs_entry *e = &base->items[i++];
    if (vfs_list_push(merged, e->rel, e->lower, e->from_overlay, e->dev,
                      e->ino, e->size, e->sha256, e->head, e->head_len) != 0)
      return -1;
  }
  while (j < overlay->count) {
    const vfs_entry *e = &overlay->items[j++];
    if (vfs_list_push(merged, e->rel, e->lower, e->from_overlay, e->dev,
                      e->ino, e->size, e->sha256, e->head, e->head_len) != 0)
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

static int vfs_has_root_descendant(const smac_vfs *vfs, const char *low,
                                    int want_overlay)
{
  if (vfs == NULL || low == NULL)
    return 0;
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

static int vfs_join_path(char *buf, size_t cap, const char *dir, const char *child)
{
  if (buf == NULL || cap == 0u || dir == NULL || child == NULL)
    return -1;
  int n = snprintf(buf, cap, "%s/%s", dir, child);
  if (n <= 0 || (size_t)n >= cap)
    return -1;
  return 0;
}

#ifndef _WIN32
static int vfs_open_root_path(const char *path, char **out_abs, uint64_t *out_dev)
{
  if (path == NULL || path[0] == '\0')
    return -1;
  size_t len = strlen(path);
  if (len >= (size_t)VFS_PATH_CAP)
    return -1;

  const char *p = path;
  while (*p != '\0') {
    while (*p == '/') p++;
    if (*p == '\0') break;
    const char *slash = strchr(p, '/');
    size_t slen = (slash != NULL) ? (size_t)(slash - p) : strlen(p);
    if (slen >= (size_t)VFS_PATH_CAP || (slen == 2u && p[0] == '.' && p[1] == '.'))
      return -1;
    p += slen;
  }

  char pref[VFS_PATH_CAP];
  size_t pref_len = 0u;
  p = path;
  if (*p == '/') {
    pref[0] = '/';
    pref[1] = '\0';
    pref_len = 1u;
  }
  while (*p != '\0') {
    while (*p == '/') p++;
    if (*p == '\0') break;
    const char *slash = strchr(p, '/');
    size_t slen = (slash != NULL) ? (size_t)(slash - p) : strlen(p);
    if (pref_len > 0u && pref[pref_len - 1u] != '/') {
      pref[pref_len++] = '/';
    }
    if (pref_len + slen >= sizeof(pref))
      return -1;
    memcpy(pref + pref_len, p, slen);
    pref_len += slen;
    pref[pref_len] = '\0';

    if (slen != 1u || p[0] != '.') {
      struct stat pst;
      if (lstat(pref, &pst) != 0)
        return -1;
      if (S_ISLNK(pst.st_mode)) {
#ifdef __APPLE__
        if (strcmp(pref, "/var") != 0 && strcmp(pref, "/tmp") != 0 &&
            strcmp(pref, "/etc") != 0)
          return -1;
#else
        return -1;
#endif
      }
    }
    p += slen;
  }

  struct stat st;
  if (lstat(path, &st) != 0 || !S_ISDIR(st.st_mode))
    return -1;

  char *resolved = realpath(path, NULL);
  if (resolved == NULL)
    return -1;

  size_t rlen = strlen(resolved);
  if (rlen > 1u && resolved[rlen - 1u] == '/')
    resolved[rlen - 1u] = '\0';

  if (out_abs != NULL)
    *out_abs = resolved;
  else
    free(resolved);

  if (out_dev != NULL)
    *out_dev = (uint64_t)st.st_dev;

  return 0;
}

static int vfs_os_inspect_and_read(const char *full_path, uint64_t root_dev,
                                    size_t max_bytes,
                                    uint64_t *out_dev, uint64_t *out_ino, uint64_t *out_size,
                                    uint8_t out_sha256[SMAC_SHA256_DIGEST_SIZE],
                                    uint8_t *out_head, uint8_t *out_head_len,
                                    uint8_t **out_buf, size_t *out_len)
{
  if (out_buf != NULL) *out_buf = NULL;
  if (out_len != NULL) *out_len = 0u;
  if (out_head_len != NULL) *out_head_len = 0u;

  struct stat lst;
  if (lstat(full_path, &lst) != 0 || !S_ISREG(lst.st_mode))
    return -1;

  int fd = open(full_path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0)
    return -1;

  struct stat st;
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_nlink != 1 ||
      (uint64_t)st.st_dev != root_dev || (uint64_t)st.st_size > (uint64_t)max_bytes) {
    close(fd);
    return -1;
  }

  uint64_t fsize = (uint64_t)st.st_size;
  if (out_dev != NULL) *out_dev = (uint64_t)st.st_dev;
  if (out_ino != NULL) *out_ino = (uint64_t)st.st_ino;
  if (out_size != NULL) *out_size = fsize;

  uint8_t *read_buf = NULL;
  if (out_buf != NULL) {
    size_t alloc_sz = (fsize == 0u) ? 1u : (size_t)fsize;
    read_buf = malloc(alloc_sz);
    if (read_buf == NULL) {
      close(fd);
      return -1;
    }
  }

  smac_sha256_ctx ctx;
  smac_sha256_init(&ctx);

  uint8_t chunk[32768];
  uint64_t total_read = 0u;
  uint8_t hlen = 0u;

  while (total_read < fsize) {
    ssize_t n = read(fd, chunk, sizeof chunk);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0) {
      close(fd);
      free(read_buf);
      return -1;
    }
    if ((uint64_t)n > fsize - total_read) {
      close(fd);
      free(read_buf);
      return -1;
    }

    if (total_read < (uint64_t)SMAC_VFS_HEAD_BYTES) {
      size_t offset = (size_t)total_read;
      size_t avail = (size_t)SMAC_VFS_HEAD_BYTES - offset;
      if (avail > (size_t)n) avail = (size_t)n;
      if (out_head != NULL)
        memcpy(out_head + offset, chunk, avail);
      hlen = (uint8_t)(offset + avail);
    }

    if (read_buf != NULL) {
      memcpy(read_buf + total_read, chunk, (size_t)n);
    }

    smac_sha256_update(&ctx, chunk, (size_t)n);
    total_read += (uint64_t)n;
  }

  struct stat st2;
  if (fstat(fd, &st2) != 0 || !S_ISREG(st2.st_mode) || st2.st_nlink != 1 ||
      st2.st_dev != st.st_dev || st2.st_ino != st.st_ino || st2.st_size != st.st_size) {
    close(fd);
    free(read_buf);
    return -1;
  }
  close(fd);

  if (total_read != fsize) {
    free(read_buf);
    return -1;
  }

  if (out_head_len != NULL) *out_head_len = hlen;
  if (out_sha256 != NULL) smac_sha256_final(&ctx, out_sha256);
  if (out_buf != NULL) {
    *out_buf = read_buf;
    if (out_len != NULL) *out_len = (size_t)fsize;
  }

  return 0;
}

static int vfs_scan_dir(const char *abs_root, uint64_t root_dev,
                        const char *cur_dir, const char *prefix,
                        size_t depth, int from_overlay,
                        vfs_scan_budget *budget, vfs_list *list,
                        vfs_strset *dirs_set)
{
  (void)abs_root;
  if (depth > (size_t)VFS_MAX_DEPTH)
    return -1;

  DIR *dir = opendir(cur_dir);
  if (dir == NULL)
    return -1;

  vfs_strset dirent_names = {0};
  int err = 0;
  struct dirent *de;

  while ((de = readdir(dir)) != NULL) {
    if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
      continue;

    if (budget->dirents >= (size_t)VFS_MAX_DIRENTS) {
      err = 1;
      break;
    }
    budget->dirents++;

    if (strchr(de->d_name, '/') != NULL || strchr(de->d_name, '\\') != NULL) {
      err = 1;
      break;
    }

    size_t dlen = strlen(de->d_name);
    char dlow[VFS_PATH_CAP];
    if (dlen == 0u || dlen >= sizeof(dlow)) {
      err = 1;
      break;
    }

    int bad_name = 0;
    for (size_t i = 0u; i < dlen; i++) {
      unsigned char uc = (unsigned char)de->d_name[i];
      if (uc < 0x20u || uc >= 0x7fu) {
        bad_name = 1;
        break;
      }
      dlow[i] = ascii_lower(de->d_name[i]);
    }
    dlow[dlen] = '\0';

    if (bad_name || vfs_strset_insert(&dirent_names, dlow) != 0) {
      err = 1;
      break;
    }

    char child_rel[VFS_PATH_CAP];
    if (prefix[0] == '\0') {
      int n = snprintf(child_rel, sizeof(child_rel), "%s", de->d_name);
      if (n <= 0 || (size_t)n >= sizeof(child_rel)) {
        err = 1;
        break;
      }
    } else {
      if (vfs_join_path(child_rel, sizeof(child_rel), prefix, de->d_name) != 0) {
        err = 1;
        break;
      }
    }

    char child_cur[VFS_PATH_CAP];
    if (vfs_join_path(child_cur, sizeof(child_cur), cur_dir, de->d_name) != 0) {
      err = 1;
      break;
    }

    struct stat st;
    if (lstat(child_cur, &st) != 0) {
      err = 1;
      break;
    }

    if (S_ISLNK(st.st_mode) || (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) {
      err = 1;
      break;
    }

    if ((uint64_t)st.st_dev != root_dev) {
      err = 1;
      break;
    }

    if (S_ISDIR(st.st_mode)) {
      char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
      if (vfs_norm_path(child_rel, norm, low, sizeof norm) != 0) {
        err = 1;
        break;
      }
      if (vfs_strset_insert(dirs_set, low) < 0) {
        err = 1;
        break;
      }
      if (vfs_scan_dir(abs_root, root_dev, child_cur, norm, depth + 1u,
                       from_overlay, budget, list, dirs_set) != 0) {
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

      uint64_t dev = 0, ino = 0, sz = 0;
      uint8_t dig[SMAC_SHA256_DIGEST_SIZE];
      uint8_t head[SMAC_VFS_HEAD_BYTES];
      uint8_t head_len = 0;

      if (vfs_os_inspect_and_read(child_cur, root_dev, (size_t)st.st_size,
                                  &dev, &ino, &sz, dig, head, &head_len,
                                  NULL, NULL) != 0) {
        err = 1;
        break;
      }

      budget->entries++;
      budget->total_bytes += sz;

      char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
      if (vfs_norm_path(child_rel, norm, low, sizeof norm) != 0 ||
          vfs_list_push(list, norm, low, from_overlay, dev, ino, sz,
                        dig, head, head_len) != 0) {
        err = 1;
        break;
      }
    }
  }

  vfs_strset_free(&dirent_names);
  closedir(dir);
  return err ? -1 : 0;
}
#else
static int vfs_win32_check_dir_handle(const char *path, uint64_t *out_dev)
{
  /* Open the object itself (FILE_FLAG_OPEN_REPARSE_POINT) and inspect its handle
   * attributes atomically: rejects NTFS symlinks, junctions (0xA0000003), and
   * other reparse points with no close-then-requery TOCTOU or FindFirstFileA
   * trailing-separator issue, while permitting Wine mount points whose opened
   * handle attributes clear FILE_ATTRIBUTE_REPARSE_POINT. */
  HANDLE h = CreateFileA(path, 0,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                         NULL);
  if (h == INVALID_HANDLE_VALUE)
    return -1;
  BY_HANDLE_FILE_INFORMATION info;
  BOOL ok = GetFileInformationByHandle(h, &info);
  CloseHandle(h);
  if (!ok || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
      (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
    return -1;
  if (out_dev != NULL)
    *out_dev = (uint64_t)info.dwVolumeSerialNumber;
  return 0;
}

static int vfs_open_root_path(const char *path, char **out_abs, uint64_t *out_dev)
{
  if (path == NULL || path[0] == '\0')
    return -1;
  size_t len = strlen(path);
  if (len >= (size_t)VFS_PATH_CAP)
    return -1;

  const char *p = path;
  while (*p != '\0') {
    while (*p == '/' || *p == '\\') p++;
    if (*p == '\0') break;
    const char *slash = p;
    while (*slash != '\0' && *slash != '/' && *slash != '\\') slash++;
    size_t slen = (size_t)(slash - p);
    if (slen >= (size_t)VFS_PATH_CAP || (slen == 2u && p[0] == '.' && p[1] == '.'))
      return -1;
    p = slash;
  }

  char full_path[VFS_PATH_CAP];
  DWORD fres = GetFullPathNameA(path, (DWORD)sizeof(full_path), full_path, NULL);
  if (fres == 0 || fres >= (DWORD)sizeof(full_path))
    return -1;

  char pref[VFS_PATH_CAP];
  size_t fllen = strlen(full_path);
  for (size_t i = 0u; i < fllen; i++) {
    if (full_path[i] == '/' || full_path[i] == '\\' || i == fllen - 1u) {
      size_t copy_len = (full_path[i] == '/' || full_path[i] == '\\') ? i : i + 1u;
      if (copy_len == 0u) continue;
      memcpy(pref, full_path, copy_len);
      pref[copy_len] = '\0';
      if (copy_len <= 3u && pref[1] == ':') continue;
      if (vfs_win32_check_dir_handle(pref, NULL) != 0)
        return -1;
    }
  }

  uint64_t dev = 0u;
  if (vfs_win32_check_dir_handle(full_path, &dev) != 0)
    return -1;

  size_t res_len = strlen(full_path);
  char *resolved = malloc(res_len + 1u);
  if (resolved == NULL)
    return -1;
  for (size_t i = 0u; i < res_len; i++) {
    resolved[i] = (full_path[i] == '\\') ? '/' : full_path[i];
  }
  resolved[res_len] = '\0';

  if (res_len > 1u && resolved[res_len - 1u] == '/' && !(res_len == 3u && resolved[1] == ':'))
    resolved[res_len - 1u] = '\0';

  if (out_abs != NULL)
    *out_abs = resolved;
  else
    free(resolved);

  if (out_dev != NULL)
    *out_dev = dev;

  return 0;
}

static int vfs_os_inspect_and_read(const char *full_path, uint64_t root_dev,
                                    size_t max_bytes,
                                    uint64_t *out_dev, uint64_t *out_ino, uint64_t *out_size,
                                    uint8_t out_sha256[SMAC_SHA256_DIGEST_SIZE],
                                    uint8_t *out_head, uint8_t *out_head_len,
                                    uint8_t **out_buf, size_t *out_len)
{
  if (out_buf != NULL) *out_buf = NULL;
  if (out_len != NULL) *out_len = 0u;
  if (out_head_len != NULL) *out_head_len = 0u;

  HANDLE hFile = CreateFileA(full_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
  if (hFile == INVALID_HANDLE_VALUE)
    return -1;

  BY_HANDLE_FILE_INFORMATION info;
  if (!GetFileInformationByHandle(hFile, &info) ||
      (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
      (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
      info.nNumberOfLinks != 1) {
    CloseHandle(hFile);
    return -1;
  }

  uint64_t fsize = ((uint64_t)info.nFileSizeHigh << 32) | (uint64_t)info.nFileSizeLow;
  uint64_t fino = ((uint64_t)info.nFileIndexHigh << 32) | (uint64_t)info.nFileIndexLow;
  uint64_t fdev = (uint64_t)info.dwVolumeSerialNumber;

  if (fdev != root_dev || fsize > (uint64_t)max_bytes) {
    CloseHandle(hFile);
    return -1;
  }

  if (out_dev != NULL) *out_dev = fdev;
  if (out_ino != NULL) *out_ino = fino;
  if (out_size != NULL) *out_size = fsize;

  uint8_t *read_buf = NULL;
  if (out_buf != NULL) {
    size_t alloc_sz = (fsize == 0u) ? 1u : (size_t)fsize;
    read_buf = malloc(alloc_sz);
    if (read_buf == NULL) {
      CloseHandle(hFile);
      return -1;
    }
  }

  smac_sha256_ctx ctx;
  smac_sha256_init(&ctx);

  uint8_t chunk[32768];
  uint64_t total_read = 0u;
  uint8_t hlen = 0u;

  while (total_read < fsize) {
    DWORD n = 0;
    DWORD to_read = sizeof chunk;
    if ((uint64_t)to_read > fsize - total_read)
      to_read = (DWORD)(fsize - total_read);
    if (!ReadFile(hFile, chunk, to_read, &n, NULL) || n == 0) {
      CloseHandle(hFile);
      free(read_buf);
      return -1;
    }

    if (total_read < (uint64_t)SMAC_VFS_HEAD_BYTES) {
      size_t offset = (size_t)total_read;
      size_t avail = (size_t)SMAC_VFS_HEAD_BYTES - offset;
      if (avail > (size_t)n) avail = (size_t)n;
      if (out_head != NULL)
        memcpy(out_head + offset, chunk, avail);
      hlen = (uint8_t)(offset + avail);
    }

    if (read_buf != NULL) {
      memcpy(read_buf + total_read, chunk, (size_t)n);
    }

    smac_sha256_update(&ctx, chunk, (size_t)n);
    total_read += (uint64_t)n;
  }

  BY_HANDLE_FILE_INFORMATION info2;
  if (!GetFileInformationByHandle(hFile, &info2) ||
      (info2.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
      (info2.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
      info2.nNumberOfLinks != 1 ||
      ((uint64_t)info2.dwVolumeSerialNumber) != fdev ||
      (((uint64_t)info2.nFileIndexHigh << 32) | (uint64_t)info2.nFileIndexLow) != fino ||
      (((uint64_t)info2.nFileSizeHigh << 32) | (uint64_t)info2.nFileSizeLow) != fsize) {
    CloseHandle(hFile);
    free(read_buf);
    return -1;
  }

  CloseHandle(hFile);

  if (total_read != fsize) {
    free(read_buf);
    return -1;
  }

  if (out_head_len != NULL) *out_head_len = hlen;
  if (out_sha256 != NULL) smac_sha256_final(&ctx, out_sha256);
  if (out_buf != NULL) {
    *out_buf = read_buf;
    if (out_len != NULL) *out_len = (size_t)fsize;
  }

  return 0;
}

static int vfs_scan_dir(const char *abs_root, uint64_t root_dev,
                        const char *cur_dir, const char *prefix,
                        size_t depth, int from_overlay,
                        vfs_scan_budget *budget, vfs_list *list,
                        vfs_strset *dirs_set)
{
  (void)abs_root;
  if (depth > (size_t)VFS_MAX_DEPTH)
    return -1;

  char search_path[4096];
  if (vfs_join_path(search_path, sizeof(search_path), cur_dir, "*") != 0)
    return -1;

  WIN32_FIND_DATAA fd;
  HANDLE hFind = FindFirstFileA(search_path, &fd);
  if (hFind == INVALID_HANDLE_VALUE)
    return -1;

  vfs_strset dirent_names = {0};
  int err = 0;

  do {
    if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
      continue;

    if (budget->dirents >= (size_t)VFS_MAX_DIRENTS) {
      err = 1;
      break;
    }
    budget->dirents++;

    if (strchr(fd.cFileName, '/') != NULL || strchr(fd.cFileName, '\\') != NULL) {
      err = 1;
      break;
    }

    size_t dlen = strlen(fd.cFileName);
    char dlow[VFS_PATH_CAP];
    if (dlen == 0u || dlen >= sizeof(dlow)) {
      err = 1;
      break;
    }

    int bad_name = 0;
    for (size_t i = 0u; i < dlen; i++) {
      unsigned char uc = (unsigned char)fd.cFileName[i];
      if (uc < 0x20u || uc >= 0x7fu) {
        bad_name = 1;
        break;
      }
      dlow[i] = ascii_lower(fd.cFileName[i]);
    }
    dlow[dlen] = '\0';

    if (bad_name || vfs_strset_insert(&dirent_names, dlow) != 0) {
      err = 1;
      break;
    }

    if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
      err = 1;
      break;
    }

    char child_rel[VFS_PATH_CAP];
    if (prefix[0] == '\0') {
      int n = snprintf(child_rel, sizeof(child_rel), "%s", fd.cFileName);
      if (n <= 0 || (size_t)n >= sizeof(child_rel)) {
        err = 1;
        break;
      }
    } else {
      if (vfs_join_path(child_rel, sizeof(child_rel), prefix, fd.cFileName) != 0) {
        err = 1;
        break;
      }
    }

    char child_cur[VFS_PATH_CAP];
    if (vfs_join_path(child_cur, sizeof(child_cur), cur_dir, fd.cFileName) != 0) {
      err = 1;
      break;
    }

    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
      if (vfs_norm_path(child_rel, norm, low, sizeof norm) != 0) {
        err = 1;
        break;
      }
      if (vfs_strset_insert(dirs_set, low) < 0) {
        err = 1;
        break;
      }
      if (vfs_scan_dir(abs_root, root_dev, child_cur, norm, depth + 1u,
                       from_overlay, budget, list, dirs_set) != 0) {
        err = 1;
        break;
      }
    } else {
      uint64_t fsize = ((uint64_t)fd.nFileSizeHigh << 32) | (uint64_t)fd.nFileSizeLow;
      if (budget->entries >= (size_t)VFS_MAX_ENTRIES ||
          fsize > VFS_MAX_FILE_BYTES ||
          fsize > VFS_MAX_TOTAL_BYTES - budget->total_bytes) {
        err = 1;
        break;
      }

      uint64_t dev = 0, ino = 0, sz = 0;
      uint8_t dig[SMAC_SHA256_DIGEST_SIZE];
      uint8_t head[SMAC_VFS_HEAD_BYTES];
      uint8_t head_len = 0;

      if (vfs_os_inspect_and_read(child_cur, root_dev, (size_t)fsize,
                                  &dev, &ino, &sz, dig, head, &head_len,
                                  NULL, NULL) != 0) {
        err = 1;
        break;
      }

      budget->entries++;
      budget->total_bytes += sz;

      char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
      if (vfs_norm_path(child_rel, norm, low, sizeof norm) != 0 ||
          vfs_list_push(list, norm, low, from_overlay, dev, ino, sz,
                        dig, head, head_len) != 0) {
        err = 1;
        break;
      }
    }
  } while (FindNextFileA(hFind, &fd));

  FindClose(hFind);
  vfs_strset_free(&dirent_names);
  return err ? -1 : 0;
}
#endif

smac_vfs *smac_vfs_open_overlays(const char *base_root,
                                 const char *const *overlays,
                                 size_t overlay_count)
{
  if (base_root == NULL || overlay_count > (size_t)SMAC_VFS_MAX_OVERLAYS)
    return NULL;
  if (overlay_count > 0u && overlays == NULL)
    return NULL;

  smac_vfs *vfs = calloc(1u, sizeof *vfs);
  if (vfs == NULL)
    return NULL;

  if (vfs_open_root_path(base_root, &vfs->root_paths[0], &vfs->root_devs[0]) != 0) {
    free(vfs);
    return NULL;
  }

  for (size_t k = 1u; k <= overlay_count; k++) {
    if (overlays[k - 1u] == NULL ||
        vfs_open_root_path(overlays[k - 1u], &vfs->root_paths[k], &vfs->root_devs[k]) != 0) {
      smac_vfs_close(vfs);
      return NULL;
    }
    vfs->overlay_count = k;
  }

  vfs_scan_budget budget = {0};
  vfs_list base_list = {0};
  vfs_list layer = {0};
  vfs_list merged = {0};
  vfs_list cur = {0};

  vfs_strset base_files = {0};
  vfs_strset base_dirs = {0};
  vfs_strset overlay_dirs = {0};

  if (vfs_scan_dir(vfs->root_paths[0], vfs->root_devs[0], vfs->root_paths[0], "", 0u, 0,
                   &budget, &base_list, &base_dirs) != 0 ||
      vfs_sort_unique(&base_list) != 0)
    goto fail;

  for (size_t i = 0u; i < base_list.count; i++) {
    if (vfs_strset_insert(&base_files, base_list.items[i].lower) < 0)
      goto fail;
  }

  cur = base_list;
  memset(&base_list, 0, sizeof base_list);

  if (overlay_count == 0u) {
    if (vfs_merge(&cur, &layer, &base_dirs, &overlay_dirs, &merged) != 0)
      goto fail;
    vfs_free_entries(cur.items, cur.count);
    cur = merged;
    memset(&merged, 0, sizeof merged);
  } else {
    for (size_t k = 1u; k <= overlay_count; k++) {
      if (vfs_scan_dir(vfs->root_paths[k], vfs->root_devs[k], vfs->root_paths[k], "", 0u, (int)k,
                       &budget, &layer, &overlay_dirs) != 0 ||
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

fail:
  vfs_strset_free(&base_files);
  vfs_strset_free(&base_dirs);
  vfs_strset_free(&overlay_dirs);
  vfs_free_entries(base_list.items, base_list.count);
  vfs_free_entries(cur.items, cur.count);
  vfs_free_entries(layer.items, layer.count);
  vfs_free_entries(merged.items, merged.count);
  smac_vfs_close(vfs);
  return NULL;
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
  for (size_t i = 0u; i < 1u + (size_t)SMAC_VFS_MAX_OVERLAYS; i++) {
    free(vfs->root_paths[i]);
  }
  free(vfs->hash_slots);
  vfs->hash_cap = 0u;
  vfs_free_entries(vfs->entries, vfs->count);
  vfs_strset_free(&vfs->base_files);
  vfs_strset_free(&vfs->base_dirs);
  vfs_strset_free(&vfs->overlay_dirs);
  free(vfs);
}

size_t smac_vfs_count(const smac_vfs *vfs)
{
  if (vfs == NULL)
    return 0u;
  return vfs->count;
}

const char *smac_vfs_entry_path(const smac_vfs *vfs, size_t idx)
{
  if (vfs == NULL || idx >= vfs->count)
    return NULL;
  return vfs->entries[idx].rel;
}

int smac_vfs_exists(const smac_vfs *vfs, const char *relpath)
{
  if (vfs == NULL || relpath == NULL)
    return 0;
  return vfs_find(vfs, relpath) != NULL ? 1 : 0;
}

static int vfs_build_entry_path(const smac_vfs *vfs, const vfs_entry *ent,
                                char *buf, size_t cap)
{
  if (vfs == NULL || ent == NULL || buf == NULL || cap == 0u)
    return -1;
  if (ent->from_overlay < 0 || (size_t)ent->from_overlay > vfs->overlay_count)
    return -1;
  const char *root = vfs->root_paths[ent->from_overlay];
  if (root == NULL)
    return -1;
  int n = snprintf(buf, cap, "%s/%s", root, ent->rel);
  if (n < 0 || (size_t)n >= cap)
    return -1;
  return 0;
}

int smac_vfs_read_file(const smac_vfs *vfs, const char *relpath,
                       size_t max_bytes, uint8_t **out_buf, size_t *out_len)
{
  if (out_buf != NULL)
    *out_buf = NULL;
  if (out_len != NULL)
    *out_len = 0u;

  if (vfs == NULL || relpath == NULL || out_buf == NULL || out_len == NULL)
    return -1;

  const vfs_entry *ent = vfs_find(vfs, relpath);
  if (ent == NULL)
    return -1;

  if (ent->size > (uint64_t)max_bytes)
    return -1;

  char full_path[4096];
  if (vfs_build_entry_path(vfs, ent, full_path, sizeof full_path) != 0)
    return -1;

  uint64_t dev = 0u, ino = 0u, sz = 0u;
  uint8_t sha[SMAC_SHA256_DIGEST_SIZE];

  if (vfs_os_inspect_and_read(full_path, vfs->root_devs[ent->from_overlay],
                              max_bytes, &dev, &ino, &sz, sha, NULL, NULL,
                              out_buf, out_len) != 0) {
    return -1;
  }

  if (dev != ent->dev || ino != ent->ino || sz != ent->size ||
      memcmp(sha, ent->sha256, SMAC_SHA256_DIGEST_SIZE) != 0) {
    free(*out_buf);
    *out_buf = NULL;
    *out_len = 0u;
    return -1;
  }

  return 0;
}

int smac_vfs_entry_head(const smac_vfs *vfs, const char *relpath,
                        uint8_t *out_buf, size_t cap, size_t *out_copied,
                        size_t *out_total_len)
{
  if (out_copied != NULL)
    *out_copied = 0u;
  if (out_total_len != NULL)
    *out_total_len = 0u;

  if (vfs == NULL || relpath == NULL || out_buf == NULL ||
      out_copied == NULL) {
    return -1;
  }

  if (cap == 0u || cap > SMAC_VFS_HEAD_BYTES)
    return -1;

  const vfs_entry *ent = vfs_find(vfs, relpath);
  if (ent == NULL)
    return -1;

  size_t avail = (size_t)ent->head_len;
  size_t to_copy = avail < cap ? avail : cap;
  if (to_copy > 0u)
    memcpy(out_buf, ent->head, to_copy);

  *out_copied = to_copy;
  if (out_total_len != NULL)
    *out_total_len = (size_t)ent->size;
  return 0;
}

int smac_vfs_hash_file(const smac_vfs *vfs, const char *relpath,
                       uint8_t out_digest[SMAC_SHA256_DIGEST_SIZE])
{
  if (vfs == NULL || relpath == NULL || out_digest == NULL)
    return -1;

  const vfs_entry *ent = vfs_find(vfs, relpath);
  if (ent == NULL)
    return -1;

  char full_path[4096];
  if (vfs_build_entry_path(vfs, ent, full_path, sizeof full_path) != 0)
    return -1;

  uint64_t dev = 0u, ino = 0u, sz = 0u;
  uint8_t sha[SMAC_SHA256_DIGEST_SIZE];

  if (vfs_os_inspect_and_read(full_path, vfs->root_devs[ent->from_overlay],
                              (size_t)VFS_MAX_FILE_BYTES, &dev, &ino, &sz, sha,
                              NULL, NULL, NULL, NULL) != 0) {
    return -1;
  }

  if (dev != ent->dev || ino != ent->ino || sz != ent->size ||
      memcmp(sha, ent->sha256, SMAC_SHA256_DIGEST_SIZE) != 0) {
    return -1;
  }

  memcpy(out_digest, sha, SMAC_SHA256_DIGEST_SIZE);
  return 0;
}

typedef struct {
  char *norm;
  char *lower;
  uint8_t expected[SMAC_SHA256_DIGEST_SIZE];
} vfs_manifest_item;

static int vfs_hex_val(char c)
{
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return 10 + (c - 'a');
  return -1;
}

static int vfs_read_manifest_buf(const char *path, uint8_t **out_buf, size_t *out_len)
{
  if (out_buf != NULL)
    *out_buf = NULL;
  if (out_len != NULL)
    *out_len = 0u;

  if (path == NULL || out_buf == NULL || out_len == NULL)
    return -1;

#ifndef _WIN32
  struct stat lst;
  if (lstat(path, &lst) != 0 || !S_ISREG(lst.st_mode))
    return -1;

  int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0)
    return -1;

  struct stat st;
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
      st.st_size < 0 || (uint64_t)st.st_size > (uint64_t)VFS_MAX_MANIFEST_BYTES) {
    close(fd);
    return -1;
  }

  size_t sz = (size_t)st.st_size;
  uint8_t *buf = (uint8_t *)malloc(sz + 1u);
  if (buf == NULL) {
    close(fd);
    return -1;
  }

  size_t read_bytes = 0u;
  while (read_bytes < sz) {
    ssize_t r = read(fd, buf + read_bytes, sz - read_bytes);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) {
      free(buf);
      close(fd);
      return -1;
    }
    read_bytes += (size_t)r;
  }
  close(fd);
  buf[sz] = '\0';
  *out_buf = buf;
  *out_len = sz;
  return 0;
#else
  HANDLE hFile = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                             OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
  if (hFile == INVALID_HANDLE_VALUE)
    return -1;

  BY_HANDLE_FILE_INFORMATION info;
  if (!GetFileInformationByHandle(hFile, &info)) {
    CloseHandle(hFile);
    return -1;
  }

  DWORD attr = info.dwFileAttributes;
  if ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
      (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    CloseHandle(hFile);
    return -1;
  }

  uint64_t sz64 = ((uint64_t)info.nFileSizeHigh << 32) | (uint64_t)info.nFileSizeLow;
  if (sz64 > (uint64_t)VFS_MAX_MANIFEST_BYTES) {
    CloseHandle(hFile);
    return -1;
  }

  size_t sz = (size_t)sz64;
  uint8_t *buf = (uint8_t *)malloc(sz + 1u);
  if (buf == NULL) {
    CloseHandle(hFile);
    return -1;
  }

  size_t read_bytes = 0u;
  while (read_bytes < sz) {
    DWORD to_read = (DWORD)((sz - read_bytes) > 65536u ? 65536u : (sz - read_bytes));
    DWORD r = 0;
    if (!ReadFile(hFile, buf + read_bytes, to_read, &r, NULL) || r == 0) {
      free(buf);
      CloseHandle(hFile);
      return -1;
    }
    read_bytes += (size_t)r;
  }
  CloseHandle(hFile);
  buf[sz] = '\0';
  *out_buf = buf;
  *out_len = sz;
  return 0;
#endif
}

static void vfs_free_manifest(vfs_manifest_item *items, size_t count)
{
  if (items == NULL)
    return;
  for (size_t i = 0u; i < count; i++) {
    free(items[i].norm);
    free(items[i].lower);
  }
  free(items);
}

static int vfs_parse_manifest(const uint8_t *buf, size_t len,
                              vfs_manifest_item **out_items, size_t *out_count)
{
  if (out_items != NULL)
    *out_items = NULL;
  if (out_count != NULL)
    *out_count = 0u;

  if (buf == NULL || out_items == NULL || out_count == NULL)
    return -1;

  if (len > 0u && memchr(buf, '\0', len) != NULL)
    return -1;

  vfs_manifest_item *items = NULL;
  size_t count = 0u;
  size_t cap = 0u;

  vfs_strset set;
  memset(&set, 0, sizeof set);

  size_t pos = 0u;
  while (pos < len) {
    size_t line_start = pos;
    while (pos < len && buf[pos] != '\n') {
      pos++;
    }
    size_t line_end = pos;
    if (pos < len && buf[pos] == '\n') {
      pos++;
    }

    if (line_end > line_start && buf[line_end - 1] == '\r') {
      line_end--;
    }

    size_t line_len = line_end - line_start;
    if (line_len == 0u) {
      continue;
    }

    if (buf[line_start] == '#') {
      continue;
    }

    if (line_len < 67u) {
      goto fail;
    }

    uint8_t expected[SMAC_SHA256_DIGEST_SIZE];
    for (size_t i = 0u; i < 32u; i++) {
      int h1 = vfs_hex_val((char)buf[line_start + i * 2u]);
      int h2 = vfs_hex_val((char)buf[line_start + i * 2u + 1u]);
      if (h1 < 0 || h2 < 0) {
        goto fail;
      }
      expected[i] = (uint8_t)((h1 << 4) | h2);
    }

    if (buf[line_start + 64u] != ' ' || buf[line_start + 65u] != ' ') {
      goto fail;
    }

    const char *path_ptr = (const char *)(buf + line_start + 66u);
    size_t path_len = line_len - 66u;

    if (path_len >= 2u && path_ptr[0] == '.' && path_ptr[1] == '/') {
      path_ptr += 2;
      path_len -= 2u;
    }

    if (path_len == 0u || path_len >= VFS_PATH_CAP) {
      goto fail;
    }

    char raw_path[VFS_PATH_CAP];
    memcpy(raw_path, path_ptr, path_len);
    raw_path[path_len] = '\0';

    char norm_buf[VFS_PATH_CAP];
    char low_buf[VFS_PATH_CAP];
    if (vfs_norm_path(raw_path, norm_buf, low_buf, sizeof norm_buf) != 0) {
      goto fail;
    }

    if (vfs_strset_insert(&set, low_buf) != 0) {
      goto fail;
    }

    if (count >= (size_t)VFS_MAX_MANIFEST_ENTRIES) {
      goto fail;
    }

    if (count >= cap) {
      size_t new_cap = cap == 0u ? 16u : cap * 2u;
      vfs_manifest_item *new_items = (vfs_manifest_item *)realloc(items, new_cap * sizeof(vfs_manifest_item));
      if (new_items == NULL) {
        goto fail;
      }
      items = new_items;
      cap = new_cap;
    }

    char *norm_str = (char *)malloc(strlen(norm_buf) + 1u);
    char *low_str = (char *)malloc(strlen(low_buf) + 1u);
    if (norm_str == NULL || low_str == NULL) {
      free(norm_str);
      free(low_str);
      goto fail;
    }
    strcpy(norm_str, norm_buf);
    strcpy(low_str, low_buf);

    items[count].norm = norm_str;
    items[count].lower = low_str;
    memcpy(items[count].expected, expected, SMAC_SHA256_DIGEST_SIZE);
    count++;
  }

  if (count == 0u) {
    goto fail;
  }

  vfs_strset_free(&set);

  *out_items = items;
  *out_count = count;
  return 0;

fail:
  vfs_free_manifest(items, count);
  vfs_strset_free(&set);
  return -1;
}

enum vfs_verify_status {
  VFS_VER_OK = 0,
  VFS_VER_MISSING,
  VFS_VER_MISMATCH,
  VFS_VER_READ_ERR
};

static enum vfs_verify_status vfs_verify_live_entry(const smac_vfs *vfs,
                                                    const vfs_entry *ent,
                                                    const uint8_t expected[SMAC_SHA256_DIGEST_SIZE])
{
  if (ent == NULL)
    return VFS_VER_MISSING;

  char full[4096];
  if (vfs_build_entry_path(vfs, ent, full, sizeof full) != 0)
    return VFS_VER_READ_ERR;

#ifndef _WIN32
  struct stat lst;
  if (lstat(full, &lst) != 0) {
    return (errno == ENOENT || errno == ENOTDIR) ? VFS_VER_MISSING : VFS_VER_READ_ERR;
  }
  if (S_ISLNK(lst.st_mode) || !S_ISREG(lst.st_mode) || lst.st_nlink != 1 ||
      (uint64_t)lst.st_dev != vfs->root_devs[ent->from_overlay] ||
      (uint64_t)lst.st_size > VFS_MAX_FILE_BYTES) {
    return VFS_VER_READ_ERR;
  }
#else
  DWORD attr = GetFileAttributesA(full);
  if (attr == INVALID_FILE_ATTRIBUTES) {
    DWORD err = GetLastError();
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)
      return VFS_VER_MISSING;
    return VFS_VER_READ_ERR;
  }
  if ((attr & FILE_ATTRIBUTE_DIRECTORY) || (attr & FILE_ATTRIBUTE_REPARSE_POINT))
    return VFS_VER_READ_ERR;
#endif

  uint64_t dev = 0u, ino = 0u, sz = 0u;
  uint8_t sha[SMAC_SHA256_DIGEST_SIZE];
  if (vfs_os_inspect_and_read(full, vfs->root_devs[ent->from_overlay],
                              (size_t)VFS_MAX_FILE_BYTES, &dev, &ino, &sz, sha,
                              NULL, NULL, NULL, NULL) != 0) {
    return VFS_VER_READ_ERR;
  }

  if (dev == ent->dev && ino == ent->ino && sz == ent->size &&
      memcmp(sha, ent->sha256, SMAC_SHA256_DIGEST_SIZE) == 0 &&
      memcmp(sha, expected, SMAC_SHA256_DIGEST_SIZE) == 0) {
    return VFS_VER_OK;
  }
  return VFS_VER_MISMATCH;
}

static int vfs_count_extra_dir(const smac_vfs *vfs, uint64_t root_dev,
                               const char *cur_dir, const char *prefix,
                               int depth, int is_overlay, size_t *dirents,
                               const vfs_strset *seen, vfs_strset *extra_seen,
                               vfs_strset *live_base_files, vfs_strset *live_base_dirs)
{
  vfs_strset dirent_names = {0};

#ifndef _WIN32
  DIR *d = opendir(cur_dir);
  if (d == NULL) {
    vfs_strset_free(&dirent_names);
    return -1;
  }
  struct dirent *de;
  while ((de = readdir(d)) != NULL) {
    const char *name = de->d_name;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
      continue;
    if (strchr(name, '/') != NULL || strchr(name, '\\') != NULL) {
      closedir(d);
      vfs_strset_free(&dirent_names);
      return -1;
    }
    (*dirents)++;
    if (*dirents > VFS_MAX_DIRENTS) {
      closedir(d);
      vfs_strset_free(&dirent_names);
      return -1;
    }
    size_t dlen = strlen(name);
    char dlow[VFS_PATH_CAP];
    if (dlen == 0u || dlen >= sizeof dlow) {
      closedir(d);
      vfs_strset_free(&dirent_names);
      return -1;
    }
    for (size_t i = 0u; i < dlen; i++) {
      dlow[i] = ascii_lower(name[i]);
    }
    dlow[dlen] = '\0';

    if (vfs_strset_insert(&dirent_names, dlow) != 0) {
      closedir(d);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    char child[VFS_PATH_CAP];
    if (prefix[0] == '\0') {
      if (snprintf(child, sizeof child, "%s", name) >= (int)sizeof child) {
        closedir(d);
        vfs_strset_free(&dirent_names);
        return -1;
      }
    } else {
      if (vfs_join_path(child, sizeof child, prefix, name) != 0) {
        closedir(d);
        vfs_strset_free(&dirent_names);
        return -1;
      }
    }

    char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
    if (vfs_norm_path(child, norm, low, sizeof norm) != 0) {
      closedir(d);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    char child_full[4096];
    if (vfs_join_path(child_full, sizeof child_full, cur_dir, name) != 0) {
      closedir(d);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    struct stat st;
    if (lstat(child_full, &st) != 0) {
      closedir(d);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    const vfs_entry *ent = vfs_find(vfs, norm);
    int active_listed = (ent != NULL && ((is_overlay != 0) == (ent->from_overlay != 0)) &&
                         vfs_strset_contains(seen, low));

    int is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
    int is_reg = S_ISREG(st.st_mode) ? 1 : 0;

    if (S_ISLNK(st.st_mode) || (uint64_t)st.st_dev != root_dev) {
      closedir(d);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    if (!is_dir && !is_reg) {
      if (active_listed)
        continue;
      closedir(d);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    if (!is_dir && st.st_nlink != 1 && !active_listed) {
      closedir(d);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    if (is_dir) {
      if (is_overlay == 0) {
        if ((ent != NULL && ent->from_overlay != 0) ||
            vfs_strset_insert(live_base_dirs, low) < 0) {
          closedir(d);
          vfs_strset_free(&dirent_names);
          return -1;
        }
      } else {
        if ((ent != NULL && ent->from_overlay == 0) ||
            vfs_strset_contains(live_base_files, low)) {
          closedir(d);
          vfs_strset_free(&dirent_names);
          return -1;
        }
      }
      if (depth >= VFS_MAX_DEPTH) {
        closedir(d);
        vfs_strset_free(&dirent_names);
        return -1;
      }
      if (vfs_count_extra_dir(vfs, root_dev, child_full, child, depth + 1,
                              is_overlay, dirents, seen, extra_seen,
                              live_base_files, live_base_dirs) != 0) {
        closedir(d);
        vfs_strset_free(&dirent_names);
        return -1;
      }
    } else {
      if (is_overlay == 0) {
        if ((ent != NULL && ent->from_overlay != 0 && !vfs_strset_contains(&vfs->base_files, low)) ||
            vfs_strset_contains(&vfs->overlay_dirs, low) ||
            vfs_has_root_descendant(vfs, low, 1) ||
            vfs_strset_insert(live_base_files, low) < 0) {
          closedir(d);
          vfs_strset_free(&dirent_names);
          return -1;
        }
      } else {
        if ((ent != NULL && ent->from_overlay == 0) ||
            vfs_has_root_descendant(vfs, low, 0) ||
            vfs_strset_contains(&vfs->base_dirs, low) ||
            vfs_strset_contains(live_base_dirs, low) ||
            (ent == NULL && vfs_strset_contains(live_base_files, low))) {
          closedir(d);
          vfs_strset_free(&dirent_names);
          return -1;
        }
      }
      if (!vfs_strset_contains(seen, low)) {
        if (vfs_strset_insert(extra_seen, low) < 0) {
          closedir(d);
          vfs_strset_free(&dirent_names);
          return -1;
        }
      }
    }
  }
  closedir(d);
#else
  char search_pattern[4096];
  if (vfs_join_path(search_pattern, sizeof search_pattern, cur_dir, "*") != 0) {
    vfs_strset_free(&dirent_names);
    return -1;
  }
  WIN32_FIND_DATAA fd;
  HANDLE hFind = FindFirstFileA(search_pattern, &fd);
  if (hFind == INVALID_HANDLE_VALUE) {
    vfs_strset_free(&dirent_names);
    return -1;
  }
  do {
    const char *name = fd.cFileName;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
      continue;
    if (strchr(name, '/') != NULL || strchr(name, '\\') != NULL) {
      FindClose(hFind);
      vfs_strset_free(&dirent_names);
      return -1;
    }
    (*dirents)++;
    if (*dirents > VFS_MAX_DIRENTS) {
      FindClose(hFind);
      vfs_strset_free(&dirent_names);
      return -1;
    }
    size_t dlen = strlen(name);
    char dlow[VFS_PATH_CAP];
    if (dlen == 0u || dlen >= sizeof dlow) {
      FindClose(hFind);
      vfs_strset_free(&dirent_names);
      return -1;
    }
    for (size_t i = 0u; i < dlen; i++) {
      dlow[i] = ascii_lower(name[i]);
    }
    dlow[dlen] = '\0';
    if (vfs_strset_insert(&dirent_names, dlow) != 0) {
      FindClose(hFind);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    char child[VFS_PATH_CAP];
    if (prefix[0] == '\0') {
      if (snprintf(child, sizeof child, "%s", name) >= (int)sizeof child) {
        FindClose(hFind);
        vfs_strset_free(&dirent_names);
        return -1;
      }
    } else {
      if (vfs_join_path(child, sizeof child, prefix, name) != 0) {
        FindClose(hFind);
        vfs_strset_free(&dirent_names);
        return -1;
      }
    }

    char norm[VFS_PATH_CAP], low[VFS_PATH_CAP];
    if (vfs_norm_path(child, norm, low, sizeof norm) != 0) {
      FindClose(hFind);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    char child_full[4096];
    if (vfs_join_path(child_full, sizeof child_full, cur_dir, name) != 0) {
      FindClose(hFind);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    const vfs_entry *ent = vfs_find(vfs, norm);

    int is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 1 : 0;

    if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
      FindClose(hFind);
      vfs_strset_free(&dirent_names);
      return -1;
    }

    if (is_dir) {
      if (is_overlay == 0) {
        if ((ent != NULL && ent->from_overlay != 0) ||
            vfs_strset_insert(live_base_dirs, low) < 0) {
          FindClose(hFind);
          vfs_strset_free(&dirent_names);
          return -1;
        }
      } else {
        if ((ent != NULL && ent->from_overlay == 0) ||
            vfs_strset_contains(live_base_files, low)) {
          FindClose(hFind);
          vfs_strset_free(&dirent_names);
          return -1;
        }
      }
      if (depth >= VFS_MAX_DEPTH) {
        FindClose(hFind);
        vfs_strset_free(&dirent_names);
        return -1;
      }
      if (vfs_count_extra_dir(vfs, root_dev, child_full, child, depth + 1,
                              is_overlay, dirents, seen, extra_seen,
                              live_base_files, live_base_dirs) != 0) {
        FindClose(hFind);
        vfs_strset_free(&dirent_names);
        return -1;
      }
    } else {
      if (is_overlay == 0) {
        if ((ent != NULL && ent->from_overlay != 0 && !vfs_strset_contains(&vfs->base_files, low)) ||
            vfs_strset_contains(&vfs->overlay_dirs, low) ||
            vfs_has_root_descendant(vfs, low, 1) ||
            vfs_strset_insert(live_base_files, low) < 0) {
          FindClose(hFind);
          vfs_strset_free(&dirent_names);
          return -1;
        }
      } else {
        if ((ent != NULL && ent->from_overlay == 0) ||
            vfs_has_root_descendant(vfs, low, 0) ||
            vfs_strset_contains(&vfs->base_dirs, low) ||
            vfs_strset_contains(live_base_dirs, low) ||
            (ent == NULL && vfs_strset_contains(live_base_files, low))) {
          FindClose(hFind);
          vfs_strset_free(&dirent_names);
          return -1;
        }
      }
      if (!vfs_strset_contains(seen, low)) {
        if (vfs_strset_insert(extra_seen, low) < 0) {
          FindClose(hFind);
          vfs_strset_free(&dirent_names);
          return -1;
        }
      }
    }
  } while (FindNextFileA(hFind, &fd));
  FindClose(hFind);
#endif

  vfs_strset_free(&dirent_names);
  return 0;
}

int smac_vfs_verify_manifest(const smac_vfs *vfs, const char *manifest_path,
                             smac_vfs_manifest_report *report)
{
  if (vfs == NULL || manifest_path == NULL || report == NULL)
    return -1;

  memset(report, 0, sizeof(*report));

  uint8_t *mbuf = NULL;
  size_t mlen = 0u;
  if (vfs_read_manifest_buf(manifest_path, &mbuf, &mlen) != 0)
    return -1;

  vfs_manifest_item *items = NULL;
  size_t count = 0u;
  if (vfs_parse_manifest(mbuf, mlen, &items, &count) != 0) {
    free(mbuf);
    return -1;
  }
  free(mbuf);

  vfs_strset seen = {0}, extra_seen = {0}, live_base_files = {0}, live_base_dirs = {0};

  for (size_t i = 0u; i < count; i++) {
    const vfs_manifest_item *item = &items[i];
    const vfs_entry *ent = vfs_find(vfs, item->norm);

    enum vfs_verify_status st = vfs_verify_live_entry(vfs, ent, item->expected);
    switch (st) {
    case VFS_VER_OK:
      report->verified_ok++;
      break;
    case VFS_VER_MISSING:
      report->missing++;
      break;
    case VFS_VER_MISMATCH:
      report->mismatched++;
      break;
    case VFS_VER_READ_ERR:
      report->read_errors++;
      break;
    }

    if (vfs_strset_insert(&seen, item->lower) < 0) {
      vfs_free_manifest(items, count);
      vfs_strset_free(&seen);
      vfs_strset_free(&extra_seen);
      vfs_strset_free(&live_base_files);
      vfs_strset_free(&live_base_dirs);
      memset(report, 0, sizeof(*report));
      return -1;
    }
  }

  size_t dirents = 0u;

  if (vfs_count_extra_dir(vfs, vfs->root_devs[0], vfs->root_paths[0], "", 0, 0,
                          &dirents, &seen, &extra_seen, &live_base_files,
                          &live_base_dirs) != 0) {
    vfs_free_manifest(items, count);
    vfs_strset_free(&seen);
    vfs_strset_free(&extra_seen);
    vfs_strset_free(&live_base_files);
    vfs_strset_free(&live_base_dirs);
    memset(report, 0, sizeof(*report));
    return -1;
  }

  for (size_t k = 1u; k <= vfs->overlay_count; k++) {
    if (vfs_count_extra_dir(vfs, vfs->root_devs[k], vfs->root_paths[k], "", 0, 1,
                            &dirents, &seen, &extra_seen, &live_base_files,
                            &live_base_dirs) != 0) {
      vfs_free_manifest(items, count);
      vfs_strset_free(&seen);
      vfs_strset_free(&extra_seen);
      vfs_strset_free(&live_base_files);
      vfs_strset_free(&live_base_dirs);
      memset(report, 0, sizeof(*report));
      return -1;
    }
  }

  report->total_entries = count;
  report->extra = extra_seen.used;

  vfs_free_manifest(items, count);
  vfs_strset_free(&seen);
  vfs_strset_free(&extra_seen);
  vfs_strset_free(&live_base_files);
  vfs_strset_free(&live_base_dirs);
  return 0;
}
