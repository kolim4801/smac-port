/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#include "core/sha256.h"
#include "vfs/vfs.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int checks_run = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    checks_run++;                                                          \
    if (!(cond)) {                                                         \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
      return 1;                                                            \
    }                                                                      \
  } while (0)

static int write_file_bytes(const char *path, const void *data, size_t len)
{
  FILE *f = fopen(path, "wb");
  if (f == NULL)
    return -1;
  size_t wrote = (len > 0u) ? fwrite(data, 1u, len, f) : 0u;
  int err = ferror(f) != 0;
  if (fclose(f) != 0 || err || wrote != len)
    return -1;
  return 0;
}

static int test_sha256_vectors(void)
{
  static const struct {
    const char *msg;
    const char *hex;
  } vecs[] = {
      {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
      {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
       "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
  };
  for (size_t i = 0u; i < sizeof vecs / sizeof vecs[0]; i++) {
    uint8_t dig[SMAC_SHA256_DIGEST_SIZE];
    char hex[SMAC_SHA256_HEX_SIZE];
    size_t len = strlen(vecs[i].msg);
    CHECK(smac_sha256_buf(vecs[i].msg, len, dig) == 0);
    smac_sha256_hex(dig, hex);
    CHECK(strcmp(hex, vecs[i].hex) == 0);

    smac_sha256_ctx ctx;
    smac_sha256_init(&ctx);
    for (size_t k = 0u; k < len; k++)
      smac_sha256_update(&ctx, vecs[i].msg + k, 1u);
    uint8_t dig2[SMAC_SHA256_DIGEST_SIZE];
    smac_sha256_final(&ctx, dig2);
    CHECK(memcmp(dig, dig2, sizeof dig) == 0);
  }
  uint8_t d55[32], d55_stream[32], d56[32], d56_stream[32];
  const char pad56[57] = "01234567890123456789012345678901234567890123456789012345";
  CHECK(smac_sha256_buf(pad56, 55u, d55) == 0);
  CHECK(smac_sha256_buf(pad56, 56u, d56) == 0);
  smac_sha256_ctx c1, c2;
  smac_sha256_init(&c1);
  smac_sha256_init(&c2);
  smac_sha256_update(&c1, pad56, 50u);
  smac_sha256_update(&c1, pad56 + 50u, 5u);
  smac_sha256_final(&c1, d55_stream);
  smac_sha256_update(&c2, pad56, 50u);
  smac_sha256_update(&c2, pad56 + 50u, 6u);
  smac_sha256_final(&c2, d56_stream);
  CHECK(memcmp(d55, d55_stream, 32u) == 0);
  CHECK(memcmp(d56, d56_stream, 32u) == 0);
  CHECK(smac_sha256_buf("x", 1u, NULL) != 0);
  CHECK(smac_sha256_buf(NULL, 1u, d55) != 0);
  return 0;
}

static void rm_rf_sandbox(const char *path, int depth)
{
  struct stat st;
  if (lstat(path, &st) != 0)
    return;
  if (!S_ISDIR(st.st_mode)) {
    (void)unlink(path);
    return;
  }
  if (depth >= 8)
    return;
  DIR *d = opendir(path);
  if (d != NULL) {
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
      if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
        continue;
      char child[384];
      int n = snprintf(child, sizeof child, "%s/%s", path, entry->d_name);
      if (n > 0 && (size_t)n < sizeof child)
        rm_rf_sandbox(child, depth + 1);
    }
    (void)closedir(d);
  }
  (void)rmdir(path);
}

static int test_vfs_sandbox(void)
{
  const char *tmp = getenv("TMPDIR");
#ifndef SMAC_TEST_SCRATCH_DIR
  char cwd_buf[220];
#endif
  if (tmp == NULL || tmp[0] == '\0') {
#ifdef SMAC_TEST_SCRATCH_DIR
    tmp = SMAC_TEST_SCRATCH_DIR;
#else
    tmp = (getcwd(cwd_buf, sizeof cwd_buf) != NULL) ? cwd_buf : ".";
#endif
  }
  char *real_tmp = realpath(tmp, NULL);
  CHECK(real_tmp != NULL);
  char root[256];
  int rn = snprintf(root, sizeof root, "%s/smac-vfs-XXXXXX", real_tmp);
  free(real_tmp);
  CHECK(rn > 0 && (size_t)rn < sizeof root);
  CHECK(mkdtemp(root) != NULL);
  int rc = 0;
  smac_vfs *vfs = NULL, *dot1 = NULL, *rel1 = NULL, *rel2 = NULL;
  uint8_t *buf = NULL;
  int orig_cwd = -1, sfd = -1;
  FILE *tf = NULL, *zf = NULL;
  size_t len = 0u;
  int mn, close_rc;
  const char *empty_man, *bad_man;

#define SCHECK(cond)                                                       \
  do {                                                                     \
    checks_run++;                                                          \
    if (!(cond)) {                                                         \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
      rc = 1;                                                              \
      goto cleanup;                                                        \
    }                                                                      \
  } while (0)

  char p_base[320], p_ov[320], p_col[320], p_out[320], p_man[320];
  char p_sym[320], p_par[320], p_bad[320], p[384], p2[384];
  char p_esc[320], p_fifodir[320];
  struct stat est2;
  snprintf(p_base, sizeof p_base, "%s/base", root);
  snprintf(p_ov, sizeof p_ov, "%s/ov", root);
  snprintf(p_col, sizeof p_col, "%s/col", root);
  snprintf(p_out, sizeof p_out, "%s/outside.txt", root);
  snprintf(p_man, sizeof p_man, "%s/test.sha256", root);
  snprintf(p_sym, sizeof p_sym, "%s/sym_root", root);
  snprintf(p_par, sizeof p_par, "%s/sym_parent", root);
  snprintf(p_bad, sizeof p_bad, "%s/baddir", root);
  snprintf(p_esc, sizeof p_esc, "%s/esc", root);
  snprintf(p_fifodir, sizeof p_fifodir, "%s/fifodir", root);

  SCHECK(mkdir(p_base, 0755) == 0 && mkdir(p_ov, 0755) == 0 && mkdir(p_col, 0755) == 0);
  snprintf(p, sizeof p, "%s/Sub", p_base);
  SCHECK(mkdir(p, 0755) == 0);
  snprintf(p, sizeof p, "%s/Sub/Alpha.txt", p_base);
  SCHECK(write_file_bytes(p, "base-alpha", 10u) == 0);
  snprintf(p, sizeof p, "%s/empty.dat", p_base);
  SCHECK(write_file_bytes(p, "", 0u) == 0);
  snprintf(p, sizeof p, "%s/EmptyBaseDir", p_base);
  SCHECK(mkdir(p, 0755) == 0);
  SCHECK(write_file_bytes(p_out, "secret", 6u) == 0);

  SCHECK(mkdir(p_esc, 0755) == 0);
  snprintf(p, sizeof p, "%s/escape.txt", p_esc);
  SCHECK(symlink("../outside.txt", p) == 0);
  SCHECK(stat(p, &est2) == 0 && S_ISREG(est2.st_mode));
  SCHECK(smac_vfs_open(p_esc, NULL) == NULL);

  SCHECK(mkdir(p_fifodir, 0755) == 0);
  snprintf(p, sizeof p, "%s/pipe.dat", p_fifodir);
  SCHECK(mkfifo(p, 0600) == 0);
  SCHECK(smac_vfs_open(p_fifodir, NULL) == NULL);

  snprintf(p, sizeof p, "%s/sub", p_ov);
  SCHECK(mkdir(p, 0755) == 0);
  snprintf(p, sizeof p, "%s/sub/alpha.txt", p_ov);
  SCHECK(write_file_bytes(p, "ov-alpha", 8u) == 0);
  snprintf(p, sizeof p, "%s/zeta.txt", p_ov);
  SCHECK(write_file_bytes(p, "zz", 2u) == 0);

  /* Same-root case collision must reject open. */
  snprintf(p, sizeof p, "%s/Dup.txt", p_col);
  snprintf(p2, sizeof p2, "%s/dup.txt", p_col);
  if (write_file_bytes(p, "1", 1u) == 0 && write_file_bytes(p2, "2", 1u) == 0) {
    struct stat st1, st2;
    if (stat(p, &st1) == 0 && stat(p2, &st2) == 0 && st1.st_ino != st2.st_ino)
      SCHECK((vfs = smac_vfs_open(p_col, NULL)) == NULL);
  }

  errno = 0;
  vfs = smac_vfs_open(p_base, p_ov);
  SCHECK(vfs != NULL);
  SCHECK(smac_vfs_count(vfs) == 3u);
  SCHECK(strcmp(smac_vfs_entry_path(vfs, 0u), "empty.dat") == 0);
  SCHECK(strcmp(smac_vfs_entry_path(vfs, 1u), "sub/alpha.txt") == 0);
  SCHECK(strcmp(smac_vfs_entry_path(vfs, 2u), "zeta.txt") == 0);
  SCHECK(smac_vfs_exists(vfs, "SUB\\ALPHA.TXT") == 1);
  SCHECK(smac_vfs_exists(vfs, "escape.txt") == 0);
  SCHECK(smac_vfs_exists(vfs, "../outside.txt") == 0);
  SCHECK(smac_vfs_exists(vfs, "/etc/passwd") == 0);
  SCHECK(smac_vfs_exists(vfs, "sub//alpha.txt") == 0);

  len = 0u;
  SCHECK(smac_vfs_read_file(vfs, "SUB\\alpha.txt", 16u, &buf, &len) == 0);
  SCHECK(len == 8u && memcmp(buf, "ov-alpha", 8u) == 0);
  free(buf);
  buf = NULL;
  SCHECK(smac_vfs_read_file(vfs, "empty.dat", 16u, &buf, &len) == 0);
  SCHECK(buf != NULL && len == 0u);
  free(buf);
  buf = NULL;
  SCHECK(smac_vfs_read_file(vfs, "sub/alpha.txt", 4u, &buf, &len) != 0 && buf == NULL);
  SCHECK(smac_vfs_read_file(vfs, "escape.txt", 64u, &buf, &len) != 0);

  uint8_t d_empty[32], d_alpha[32], d_zeta[32];
  char h_empty[65], h_alpha[65], h_zeta[65];
  SCHECK(smac_vfs_hash_file(vfs, "empty.dat", d_empty) == 0);
  SCHECK(smac_vfs_hash_file(vfs, "sub/alpha.txt", d_alpha) == 0);
  SCHECK(smac_sha256_buf("zz", 2u, d_zeta) == 0);
  smac_sha256_hex(d_empty, h_empty);
  smac_sha256_hex(d_alpha, h_alpha);
  smac_sha256_hex(d_zeta, h_zeta);
  h_zeta[0] = (h_zeta[0] == '0') ? '1' : '0';

  char man[512];
  mn = snprintf(man, sizeof man, "# comment\n%s  ./empty.dat\n%s  sub/alpha.txt\n%s  zeta.txt\n%s  missing.txt\n",
                    h_empty, h_alpha, h_zeta, h_empty);
  SCHECK(mn > 0 && (size_t)mn < sizeof man);
  SCHECK(write_file_bytes(p_man, man, (size_t)mn) == 0);
  smac_vfs_manifest_report rep;
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) == 0);
  SCHECK(rep.total_entries == 4u && rep.verified_ok == 2u && rep.mismatched == 1u &&
        rep.missing == 1u && rep.read_errors == 0u && rep.extra == 0u);

  /* Partial manifest reports unlisted files in extra; empty manifest fails. */
  snprintf(man, sizeof man, "%s  empty.dat\n", h_empty);
  SCHECK(write_file_bytes(p_man, man, strlen(man)) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) == 0);
  SCHECK(rep.total_entries == 1u && rep.verified_ok == 1u && rep.extra == 2u);
  /* Post-open unlisted file in live root must still be flagged in report->extra. */
  snprintf(p, sizeof p, "%s/sneaky.txt", p_base);
  SCHECK(write_file_bytes(p, "hi", 2u) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) == 0);
  SCHECK(rep.total_entries == 1u && rep.verified_ok == 1u && rep.extra == 3u);
  SCHECK(unlink(p) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) == 0);
  SCHECK(rep.total_entries == 1u && rep.verified_ok == 1u && rep.extra == 2u);
  snprintf(p, sizeof p, "%s/EMPTY.DAT", p_ov);
  SCHECK(mkdir(p, 0755) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);
  SCHECK(rmdir(p) == 0);
  snprintf(p, sizeof p, "%s/emptybasedir", p_ov);
  SCHECK(write_file_bytes(p, "ov", 2u) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);
  SCHECK(unlink(p) == 0);

  snprintf(p, sizeof p, "%s/unlisted.fifo", p_base);
  SCHECK(mkfifo(p, 0600) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);
  SCHECK(unlink(p) == 0);

  snprintf(p, sizeof p, "%s/both.txt", p_base);
  snprintf(p2, sizeof p2, "%s/BOTH.TXT", p_ov);
  SCHECK(write_file_bytes(p, "a", 1u) == 0 && write_file_bytes(p2, "b", 1u) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);
  SCHECK(unlink(p) == 0 && unlink(p2) == 0);

  snprintf(p, sizeof p, "%s/zeta.txt", p_base);
  SCHECK(write_file_bytes(p, "shadow", 6u) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);
  SCHECK(unlink(p) == 0);

  snprintf(p, sizeof p, "%s/Sub/Alpha.txt", p_base);
  snprintf(p2, sizeof p2, "%s/shadow_alias.txt", root);
  SCHECK(link(p, p2) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);
  SCHECK(unlink(p2) == 0);

  empty_man = "# only comment\n\n";
  SCHECK(write_file_bytes(p_man, empty_man, strlen(empty_man)) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);

  /* Unreadable, FIFO, malformed, NUL-byte, and duplicate manifests fail cleanly. */
  snprintf(p, sizeof p, "%s/no_such.sha256", root);
  SCHECK(smac_vfs_verify_manifest(vfs, p, &rep) != 0);
  snprintf(p, sizeof p, "%s/fifo.sha256", root);
  SCHECK(mkfifo(p, 0600) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p, &rep) != 0);
  SCHECK(unlink(p) == 0);
  bad_man = "not-a-hash  ./empty.dat\n";
  SCHECK(write_file_bytes(p_man, bad_man, strlen(bad_man)) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);
  char nul_man[128];
  memcpy(nul_man, h_empty, 64u);
  memcpy(nul_man + 64u, "  ./empty.\0dat\n", 15u);
  SCHECK(write_file_bytes(p_man, nul_man, 79u) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);
  snprintf(man, sizeof man, "%s  sub/alpha.txt\n%s  SUB/ALPHA.TXT\n", h_alpha,
           h_empty);
  SCHECK(write_file_bytes(p_man, man, strlen(man)) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);
  snprintf(man, sizeof man, "%s  missing.txt\n%s  Missing.txt\n", h_empty, h_empty);
  SCHECK(write_file_bytes(p_man, man, strlen(man)) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) != 0);
  SCHECK(smac_vfs_read_file(vfs, "sub/alpha.txt", 16u, &buf, &len) == 0 && len == 8u);
  free(buf);
  buf = NULL;

  /* Timestamp change alone preserves verified read; in-place tamper fails strictly on SHA-256. */
  snprintf(p, sizeof p, "%s/sub/alpha.txt", p_ov);
  struct stat ast;
  SCHECK(stat(p, &ast) == 0);
  struct timespec atimes[2];
  atimes[0].tv_sec = 0;
  atimes[0].tv_nsec = UTIME_OMIT;
  atimes[1].tv_sec = ast.st_mtime + 2;
  atimes[1].tv_nsec = 0;
  SCHECK(utimensat(AT_FDCWD, p, atimes, 0) == 0);
  SCHECK(smac_vfs_read_file(vfs, "sub/alpha.txt", 16u, &buf, &len) == 0 &&
        len == 8u && memcmp(buf, "ov-alpha", 8u) == 0);
  free(buf);
  buf = NULL;
  uint8_t pbuf[SMAC_VFS_HEAD_BYTES + 1u];
  size_t pcopied = 0u, ptotal = 0u;
  SCHECK(smac_vfs_entry_head(vfs, "empty.dat", pbuf, SMAC_VFS_HEAD_BYTES,
                             &pcopied, &ptotal) == 0 &&
         pcopied == 0u && ptotal == 0u);
  SCHECK(smac_vfs_entry_head(vfs, "sub/alpha.txt", NULL, 4u, &pcopied,
                             &ptotal) != 0);
  SCHECK(smac_vfs_entry_head(vfs, "sub/alpha.txt", pbuf, 0u, &pcopied,
                             &ptotal) != 0);
  SCHECK(smac_vfs_entry_head(vfs, "sub/alpha.txt", pbuf,
                             SMAC_VFS_HEAD_BYTES + 1u, &pcopied, &ptotal) != 0);
  SCHECK(smac_vfs_entry_head(vfs, "sub/alpha.txt", pbuf, 4u, NULL,
                             &ptotal) != 0);
  SCHECK(smac_vfs_entry_head(vfs, "no/such.txt", pbuf, 4u, &pcopied,
                             &ptotal) != 0);
  SCHECK(smac_vfs_entry_head(vfs, "sub/alpha.txt", pbuf, 3u, &pcopied,
                             &ptotal) == 0 &&
         pcopied == 3u && ptotal == 8u && memcmp(pbuf, "ov-", 3u) == 0);
  SCHECK(smac_vfs_entry_head(vfs, "sub/alpha.txt", pbuf, SMAC_VFS_HEAD_BYTES,
                             &pcopied, NULL) == 0 &&
         pcopied == 8u && memcmp(pbuf, "ov-alpha", 8u) == 0);
  tf = fopen(p, "r+b");
  SCHECK(tf != NULL);
  SCHECK(fwrite("tampered", 1u, 8u, tf) == 8u);
  close_rc = fclose(tf);
  tf = NULL;
  SCHECK(close_rc == 0);
  SCHECK(smac_vfs_read_file(vfs, "sub/alpha.txt", 16u, &buf, &len) != 0 &&
        buf == NULL);
  SCHECK(smac_vfs_entry_head(vfs, "sub/alpha.txt", pbuf, SMAC_VFS_HEAD_BYTES,
                             &pcopied, &ptotal) == 0 &&
         pcopied == 8u && ptotal == 8u && memcmp(pbuf, "ov-alpha", 8u) == 0);

  /* Later manifest matching post-open tampered bytes cannot bypass open-time digest. */
  uint8_t d_tam[32];
  char h_tam[65];
  SCHECK(smac_sha256_buf("tampered", 8u, d_tam) == 0);
  smac_sha256_hex(d_tam, h_tam);
  snprintf(man, sizeof man, "%s  sub/alpha.txt\n", h_tam);
  SCHECK(write_file_bytes(p_man, man, strlen(man)) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) == 0);
  SCHECK(rep.mismatched == 1u && rep.verified_ok == 0u && rep.read_errors == 0u);
  SCHECK(smac_vfs_read_file(vfs, "sub/alpha.txt", 16u, &buf, &len) != 0 &&
        buf == NULL);

  /* Unverified entry same-size in-place tamper fails strictly via open-time SHA-256. */
  snprintf(p, sizeof p, "%s/zeta.txt", p_ov);
  zf = fopen(p, "r+b");
  SCHECK(zf != NULL);
  SCHECK(fwrite("ab", 1u, 2u, zf) == 2u);
  close_rc = fclose(zf);
  zf = NULL;
  SCHECK(close_rc == 0);
  SCHECK(smac_vfs_read_file(vfs, "zeta.txt", 16u, &buf, &len) != 0 &&
        buf == NULL);
  uint8_t d_tmp[32];
  SCHECK(smac_vfs_hash_file(vfs, "zeta.txt", d_tmp) != 0);

  /* Post-open inode replacement must fail even with same bytes. */
  snprintf(p2, sizeof p2, "%s/zeta.new", p_ov);
  SCHECK(write_file_bytes(p2, "zz", 2u) == 0);
  SCHECK(rename(p2, p) == 0);
  SCHECK(smac_vfs_read_file(vfs, "zeta.txt", 16u, &buf, &len) != 0);

  /* Manifest verification must reject a file hard-linked after open. */
  snprintf(p, sizeof p, "%s/empty.dat", p_base);
  snprintf(p2, sizeof p2, "%s/empty_alias.dat", root);
  SCHECK(link(p, p2) == 0);
  snprintf(man, sizeof man, "%s  empty.dat\n", h_empty);
  SCHECK(write_file_bytes(p_man, man, strlen(man)) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) == 0);
  SCHECK(rep.total_entries == 1u && rep.read_errors == 1u && rep.missing == 0u &&
        rep.mismatched == 0u && rep.verified_ok == 0u);
  SCHECK(unlink(p2) == 0);

  /* A missing file and a FIFO replacement must be reported without blocking. */
  SCHECK(unlink(p) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) == 0);
  SCHECK(rep.total_entries == 1u && rep.missing == 1u && rep.mismatched == 0u &&
        rep.read_errors == 0u && rep.verified_ok == 0u);
  SCHECK(mkfifo(p, 0600) == 0);
  SCHECK(smac_vfs_verify_manifest(vfs, p_man, &rep) == 0);
  SCHECK(rep.total_entries == 1u && rep.read_errors == 1u && rep.missing == 0u &&
        rep.mismatched == 0u && rep.verified_ok == 0u);
  SCHECK(smac_vfs_read_file(vfs, "empty.dat", 16u, &buf, &len) != 0);
  SCHECK(smac_vfs_hash_file(vfs, "empty.dat", d_tmp) != 0);
  smac_vfs_close(vfs);
  vfs = NULL;
  SCHECK(unlink(p) == 0);

  /* Relative `.` and `./`-prefixed root paths succeed safely. */
  snprintf(p, sizeof p, "%s/./base", root);
  dot1 = smac_vfs_open(p, NULL);
  SCHECK(dot1 != NULL && smac_vfs_exists(dot1, "Sub/Alpha.txt") == 1);
  smac_vfs_close(dot1);
  dot1 = NULL;
  orig_cwd = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  SCHECK(orig_cwd >= 0);
  SCHECK(chdir(p_base) == 0);
  rel1 = smac_vfs_open(".", NULL);
  rel2 = smac_vfs_open("./Sub", NULL);
  close_rc = fchdir(orig_cwd);
  SCHECK(close_rc == 0);
  close_rc = close(orig_cwd);
  orig_cwd = -1;
  SCHECK(close_rc == 0);
  SCHECK(rel1 != NULL && smac_vfs_exists(rel1, "Sub/Alpha.txt") == 1);
  SCHECK(rel2 != NULL && smac_vfs_exists(rel2, "Alpha.txt") == 1);
  smac_vfs_close(rel1);
  rel1 = NULL;
  smac_vfs_close(rel2);
  rel2 = NULL;

  /* Symlinked roots & intermediate symlink dir components fail. */
  struct stat lst;
  SCHECK(symlink("base", p_sym) == 0);
  SCHECK(stat(p_sym, &lst) == 0 && S_ISDIR(lst.st_mode));
  SCHECK((vfs = smac_vfs_open(p_sym, NULL)) == NULL);
  SCHECK((vfs = smac_vfs_open(p_base, p_sym)) == NULL);
  SCHECK(mkdir(p_par, 0755) == 0);
  snprintf(p, sizeof p, "%s/link", p_par);
  SCHECK(symlink("../base", p) == 0);
  snprintf(p2, sizeof p2, "%s/link/Sub", p_par);
  SCHECK(stat(p2, &lst) == 0 && S_ISDIR(lst.st_mode));
  SCHECK((vfs = smac_vfs_open(p2, NULL)) == NULL);

  /* Sibling directory case collision and file-vs-directory case conflict fail. */
  snprintf(p, sizeof p, "%s/DirA", p_col);
  snprintf(p2, sizeof p2, "%s/dira", p_col);
  if (mkdir(p, 0755) == 0 && mkdir(p2, 0755) == 0) {
    struct stat sd1, sd2;
    if (stat(p, &sd1) == 0 && stat(p2, &sd2) == 0 && sd1.st_ino != sd2.st_ino) {
      snprintf(p, sizeof p, "%s/DirA/a.txt", p_col);
      snprintf(p2, sizeof p2, "%s/dira/b.txt", p_col);
      SCHECK(write_file_bytes(p, "1", 1u) == 0 && write_file_bytes(p2, "2", 1u) == 0);
      snprintf(p, sizeof p, "%s/Dup.txt", p_col);
      unlink(p);
      SCHECK((vfs = smac_vfs_open(p_col, NULL)) == NULL);
      snprintf(p, sizeof p, "%s/DirA/a.txt", p_col); unlink(p);
      snprintf(p2, sizeof p2, "%s/dira/b.txt", p_col); unlink(p2);
    }
  }
  snprintf(p, sizeof p, "%s/DirA", p_col); rmdir(p);
  snprintf(p2, sizeof p2, "%s/dira", p_col); rmdir(p2);
  snprintf(p, sizeof p, "%s/Foo", p_col);
  snprintf(p2, sizeof p2, "%s/foo", p_col);
  if (write_file_bytes(p, "f", 1u) == 0 && mkdir(p2, 0755) == 0) {
    snprintf(p, sizeof p, "%s/foo/bar.txt", p_col);
    SCHECK(write_file_bytes(p, "b", 1u) == 0);
    SCHECK((vfs = smac_vfs_open(p_col, NULL)) == NULL);
    unlink(p);
  }
  snprintf(p, sizeof p, "%s/Foo", p_col); unlink(p);
  snprintf(p2, sizeof p2, "%s/foo", p_col); rmdir(p2);

  /* Backslash in directory name must reject open. */
  SCHECK(mkdir(p_bad, 0755) == 0);
  snprintf(p, sizeof p, "%s/bad\\dir", p_bad);
  SCHECK(mkdir(p, 0755) == 0);
  snprintf(p2, sizeof p2, "%s/bad\\dir/x.txt", p_bad);
  SCHECK(write_file_bytes(p2, "x", 1u) == 0);
  SCHECK((vfs = smac_vfs_open(p_bad, NULL)) == NULL);

  /* Oversized sparse file exceeding scan budget must reject open without hashing. */
  char p_big[320], p_sp[384];
  snprintf(p_big, sizeof p_big, "%s/big", root);
  snprintf(p_sp, sizeof p_sp, "%s/sparse.bin", p_big);
  SCHECK(mkdir(p_big, 0755) == 0);
  sfd = open(p_sp, O_CREAT | O_WRONLY | O_TRUNC, 0600);
  SCHECK(sfd >= 0);
  SCHECK(ftruncate(sfd, (off_t)129 * 1024 * 1024) == 0);
  close_rc = close(sfd);
  sfd = -1;
  SCHECK(close_rc == 0);
  SCHECK((vfs = smac_vfs_open(p_big, NULL)) == NULL);
  SCHECK(unlink(p_sp) == 0);
  SCHECK(rmdir(p_big) == 0);

  /* Hard-linked regular files (st_nlink != 1) must reject open. */
  char p_hl[320], p_hlf[384];
  snprintf(p_hl, sizeof p_hl, "%s/hl", root);
  snprintf(p_hlf, sizeof p_hlf, "%s/alias.txt", p_hl);
  SCHECK(mkdir(p_hl, 0755) == 0);
  SCHECK(link(p_out, p_hlf) == 0);
  SCHECK((vfs = smac_vfs_open(p_hl, NULL)) == NULL);
  SCHECK(unlink(p_hlf) == 0);
  SCHECK(rmdir(p_hl) == 0);

  /* Cross-root file-vs-directory case conflicts fail in either direction. */
  char p_mbase[320], p_mov[320], p_mbase2[320], p_mov2[320], p_merge[384];
  char p_mbase3[320], p_mov3[320];
  snprintf(p_mbase, sizeof p_mbase, "%s/mbase", root);
  snprintf(p_mov, sizeof p_mov, "%s/mov", root);
  SCHECK(mkdir(p_mbase, 0755) == 0);
  SCHECK(mkdir(p_mov, 0755) == 0);
  snprintf(p_merge, sizeof p_merge, "%s/sub", p_mbase);
  SCHECK(mkdir(p_merge, 0755) == 0);
  snprintf(p_merge, sizeof p_merge, "%s/sub/a.txt", p_mbase);
  SCHECK(write_file_bytes(p_merge, "a", 1u) == 0);
  snprintf(p_merge, sizeof p_merge, "%s/Sub", p_mov);
  SCHECK(write_file_bytes(p_merge, "s", 1u) == 0);
  SCHECK((vfs = smac_vfs_open(p_mbase, p_mov)) == NULL);

  /* An empty overlay directory still conflicts with a base file. */
  snprintf(p_mbase3, sizeof p_mbase3, "%s/mbase3", root);
  snprintf(p_mov3, sizeof p_mov3, "%s/mov3", root);
  SCHECK(mkdir(p_mbase3, 0755) == 0);
  SCHECK(mkdir(p_mov3, 0755) == 0);
  snprintf(p_merge, sizeof p_merge, "%s/emptydir", p_mbase3);
  SCHECK(write_file_bytes(p_merge, "e", 1u) == 0);
  snprintf(p_merge, sizeof p_merge, "%s/EmptyDir", p_mov3);
  SCHECK(mkdir(p_merge, 0755) == 0);
  SCHECK((vfs = smac_vfs_open(p_mbase3, p_mov3)) == NULL);

  snprintf(p_mbase2, sizeof p_mbase2, "%s/mbase2", root);
  snprintf(p_mov2, sizeof p_mov2, "%s/mov2", root);
  SCHECK(mkdir(p_mbase2, 0755) == 0);
  SCHECK(mkdir(p_mov2, 0755) == 0);
  snprintf(p_merge, sizeof p_merge, "%s/leaf", p_mbase2);
  SCHECK(write_file_bytes(p_merge, "l", 1u) == 0);
  snprintf(p_merge, sizeof p_merge, "%s/Leaf", p_mov2);
  SCHECK(mkdir(p_merge, 0755) == 0);
  snprintf(p_merge, sizeof p_merge, "%s/Leaf/b.txt", p_mov2);
  SCHECK(write_file_bytes(p_merge, "b", 1u) == 0);
  SCHECK((vfs = smac_vfs_open(p_mbase2, p_mov2)) == NULL);

cleanup:
  if (tf != NULL)
    (void)fclose(tf);
  if (zf != NULL)
    (void)fclose(zf);
  if (sfd >= 0)
    (void)close(sfd);
  free(buf);
  smac_vfs_close(vfs);
  smac_vfs_close(dot1);
  smac_vfs_close(rel1);
  smac_vfs_close(rel2);
  if (orig_cwd >= 0) {
    if (fchdir(orig_cwd) != 0) {
    }
    (void)close(orig_cwd);
  }
  rm_rf_sandbox(root, 0);
  return rc;
}
#undef SCHECK

static int test_owner_manifest(void)
{
  const char *owner_dir = getenv("SMAC_OWNER_DIR");
  if (owner_dir == NULL || owner_dir[0] == '\0')
    return 0;
  struct stat st;
  CHECK(stat(owner_dir, &st) == 0 && S_ISDIR(st.st_mode));
  char manifest[512];
#ifdef SMAC_REPO_ROOT
  int mn = snprintf(manifest, sizeof manifest,
                    "%s/manifests/gog-1.1-pracx-ddraw-en-installed.sha256",
                    SMAC_REPO_ROOT);
#else
  int mn = snprintf(manifest, sizeof manifest,
                    "manifests/gog-1.1-pracx-ddraw-en-installed.sha256");
#endif
  CHECK(mn > 0 && (size_t)mn < sizeof manifest);
  CHECK(stat(manifest, &st) == 0);
  smac_vfs *vfs = smac_vfs_open(owner_dir, NULL);
  CHECK(vfs != NULL);
  smac_vfs_manifest_report rep;
  int vrc = smac_vfs_verify_manifest(vfs, manifest, &rep);
  int ok = (vrc == 0 && rep.total_entries == 1769u &&
            rep.verified_ok == 1769u && rep.missing == 0u &&
            rep.mismatched == 0u && rep.read_errors == 0u && rep.extra == 0u);
  smac_vfs_close(vfs);
  CHECK(ok);
  return 0;
}

int main(void)
{
  if (test_sha256_vectors() != 0 || test_vfs_sandbox() != 0 ||
      test_owner_manifest() != 0)
    return 1;
  printf("vfs: %d checks OK\n", checks_run);
  return 0;
}
