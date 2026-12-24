/* SPDX-License-Identifier: GPL-3.0-or-later */
/* vfs: verified read-only game roots, scenario/mod overlay precedence,
 * deterministic case-insensitive lookup, and manifest verification. */
#ifndef SMAC_VFS_H
#define SMAC_VFS_H

#include "core/sha256.h"

#include <stddef.h>
#include <stdint.h>

typedef struct smac_vfs smac_vfs;

typedef struct {
  size_t total_entries;
  size_t verified_ok;
  size_t missing;
  size_t mismatched;
  size_t read_errors;
  size_t extra;
} smac_vfs_manifest_report;

/* Module id as listed in MASTER-PLAN.md §3 / smac_components(). */
const char *smac_vfs_component(void);

/* Opens static read-only game roots (`base_root` required, `overlay_root` optional).
 * Never opens files for writing or alters file contents or directory structure.
 * Targets Linux >= 5.6 with openat2 using
 * `RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_XDEV` and O_PATH with
 * /proc/self/fd. Fails closed if these facilities are unavailable at runtime.
 * Uses best-effort O_NOATIME, falling back to O_RDONLY on EPERM so containers,
 * OverlayFS, and shared mounts work. Use a read-only or noatime mount or
 * copy-import if strict atime immutability is required.
 * Rejects symlinked root components, `..`, symlinks and special files
 * (FIFOs/devices/sockets) anywhere inside roots, hard links (st_nlink != 1),
 * mount crossings, same-root case collisions, cross-root
 * file-vs-directory conflicts (including empty directories), and trees
 * exceeding the caps. Designed for static game installs. */
smac_vfs *smac_vfs_open(const char *base_root, const char *overlay_root);
enum { SMAC_VFS_MAX_OVERLAYS = 16 };
smac_vfs *smac_vfs_open_overlays(const char *base_root,
                                 const char *const *overlays,
                                 size_t overlay_count);
void smac_vfs_close(smac_vfs *vfs);

size_t smac_vfs_count(const smac_vfs *vfs);
uint64_t smac_vfs_path_hash(const char *path);
const char *smac_vfs_find_by_hash(const smac_vfs *vfs, uint64_t path_hash);
/* Returns canonical normalized relative path (overlay precedence applied,
 * sorted lexicographically by ASCII-lowercase key); NULL if idx >= count. */
const char *smac_vfs_entry_path(const smac_vfs *vfs, size_t idx);
int smac_vfs_exists(const smac_vfs *vfs, const char *relpath);

/* Bounded read enforcing root containment (`RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS`
 * on Linux) and full SHA-256 match against the immutable open-time snapshot;
 * caller frees *out_buf. Rejects modified files, symlinks, non-regular files,
 * and reads exceeding `max_bytes`. */
int smac_vfs_read_file(const smac_vfs *vfs, const char *relpath,
                       size_t max_bytes, uint8_t **out_buf, size_t *out_len);

enum { SMAC_VFS_HEAD_BYTES = 16 };

/* Returns up to `SMAC_VFS_HEAD_BYTES` leading bytes and the total byte size
 * captured in the immutable open-time snapshot during `smac_vfs_open` (no
 * extra disk I/O or heap allocation). Use `smac_vfs_read_file`,
 * `smac_vfs_hash_file`, or `smac_vfs_verify_manifest` for live disk
 * re-verification. Rejects `out_buf == NULL`, `cap == 0`,
 * `cap > SMAC_VFS_HEAD_BYTES`, `out_copied == NULL`, or absent paths.
 * Returns 0 on success. */
int smac_vfs_entry_head(const smac_vfs *vfs, const char *relpath,
                        uint8_t *out_buf, size_t cap,
                        size_t *out_copied, size_t *out_total_len);

/* Stream-hash one file inside VFS into `out_digest` and verify against the
 * open-time SHA-256 snapshot and containment checks; returns 0 on success. */
int smac_vfs_hash_file(const smac_vfs *vfs, const char *relpath,
                       uint8_t out_digest[SMAC_SHA256_DIGEST_SIZE]);

/* Atomically reads `<64-lower-hex>  [./]<relpath>` lines in `manifest_path`
 * (4 MiB and 16,384-entry caps). Rejects empty manifests, syntax errors,
 * NUL bytes, and duplicates.
 * Counts entries absent from the VFS or returning ENOENT/ENOTDIR as `missing`.
 * Counts readable regular files diverging from the manifest or open-time
 * snapshot (dev/ino/size/SHA-256) as `mismatched`. Timestamp-only touches with
 * unchanged bytes remain valid.
 * Counts unreadable files, non-regular files (including FIFOs and symlinks),
 * hard links, I/O errors, and files exceeding the 128 MiB per-file or 2 GiB
 * total hash budget as `read_errors`.
 * Counts unlisted live or indexed files in `report->extra`. Returns -1 on
 * unlisted special files (FIFOs/devices/sockets), symlinks inside roots, or
 * post-open base/overlay conflicts across roots (shadowing or colliding new
 * extras). Intended for static installs because POSIX provides no
 * cross-file atomic lock without OS snapshots. */
int smac_vfs_verify_manifest(const smac_vfs *vfs, const char *manifest_path,
                             smac_vfs_manifest_report *report);

#endif
