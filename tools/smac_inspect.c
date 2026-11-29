/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fmt/map.h"
#include "fmt/pcx.h"
#include "fmt/txt.h"
#include "rules/rules.h"
#include "vfs/vfs.h"

enum {
    INSPECT_PCX_MAX_BYTES = 32u * 1024u * 1024u,
    INSPECT_SMALL_MAX_BYTES = 16u * 1024u * 1024u,
    INSPECT_MEDIA_MAX_BYTES = 128u * 1024u * 1024u
};

typedef int (*magic_check_fn)(const uint8_t *buf, size_t len, size_t total_len);

typedef struct {
    const char *ext;
    size_t max_bytes;
    magic_check_fn check;
    size_t total;
    size_t ok;
    size_t failed;
} magic_spec;

static int magic_cvr(const uint8_t *b, size_t n, size_t total)
{
    (void)total;
    return n >= 4u && memcmp(b, "CVR\0", 4u) == 0;
}

static int magic_wav(const uint8_t *b, size_t n, size_t total)
{
    (void)total;
    return n >= 12u && memcmp(b, "RIFF", 4u) == 0 &&
           memcmp(b + 8u, "WAVE", 4u) == 0;
}

static int mpeg_l3_frame_valid(const uint8_t *b, size_t n)
{
    return n >= 4u && b[0] == 0xFFu && (b[1] & 0xE0u) == 0xE0u &&
           ((b[1] >> 3) & 0x03u) != 0x01u &&
           ((b[1] >> 1) & 0x03u) == 0x01u &&
           (b[2] >> 4) != 0x0Fu &&
           ((b[2] >> 2) & 0x03u) != 0x03u;
}

static int id3v2_tag_bytes(const uint8_t *b, size_t n, size_t *out_end)
{
    if (n < 10u || memcmp(b, "ID3", 3u) != 0 ||
        b[3] == 0xFFu || b[4] == 0xFFu ||
        ((b[6] | b[7] | b[8] | b[9]) & 0x80u) != 0u)
        return 0;
    size_t payload = ((size_t)b[6] << 21) | ((size_t)b[7] << 14) |
                     ((size_t)b[8] << 7) | (size_t)b[9];
    size_t hdr = (b[3] == 4u && (b[5] & 0x10u) != 0u) ? 20u : 10u;
    *out_end = payload + hdr;
    return 1;
}

static int inspect_mp3(const smac_vfs *vfs, const char *rel, size_t max_bytes)
{
    uint8_t head[SMAC_VFS_HEAD_BYTES];
    size_t head_len = 0u, total_len = 0u;
    if (smac_vfs_entry_head(vfs, rel, head, sizeof head, &head_len,
                            &total_len) != 0 ||
        total_len > max_bytes)
        return 0;
    if (mpeg_l3_frame_valid(head, head_len))
        return 1;
    size_t tag_end = 0u;
    if (!id3v2_tag_bytes(head, head_len, &tag_end) ||
        tag_end > total_len || total_len - tag_end < 4u)
        return 0;
    uint8_t *buf = NULL;
    size_t len = 0u;
    if (smac_vfs_read_file(vfs, rel, max_bytes, &buf, &len) != 0)
        return 0;
    size_t off = tag_end;
    while (off < len && buf[off] == 0u)
        ++off;
    int ok = (off < len) && mpeg_l3_frame_valid(buf + off, len - off);
    free(buf);
    return ok;
}

static int magic_amb(const uint8_t *b, size_t n, size_t total)
{
    (void)total;
    return n >= 4u && memcmp(b, "prgm", 4u) == 0;
}

static int magic_wve(const uint8_t *b, size_t n, size_t total)
{
    (void)total;
    return n >= 4u && memcmp(b, "SCHl", 4u) == 0;
}

static int magic_flc(const uint8_t *b, size_t n, size_t total)
{
    return total >= 128u && n >= 6u && b[4] == 0x12u && b[5] == 0xAFu;
}

static int magic_ttf(const uint8_t *b, size_t n, size_t total)
{
    (void)total;
    return n >= 4u && ((b[0] == 0u && b[1] == 1u && b[2] == 0u && b[3] == 0u) ||
                      memcmp(b, "OTTO", 4u) == 0 || memcmp(b, "true", 4u) == 0);
}

static int magic_sc(const uint8_t *b, size_t n, size_t total)
{
    static const uint8_t sig[12] = {
        'T', 'E', 'R', 'R', 'A', 'N', 0x00u, 0x1Au, 0x56u, 0x00u, 0x00u, 0x00u
    };
    (void)total;
    return n >= sizeof sig && memcmp(b, sig, sizeof sig) == 0;
}

static const char *path_ext(const char *rel)
{
    const char *slash = strrchr(rel, '/');
    const char *base = slash ? slash + 1 : rel;
    const char *dot = strrchr(base, '.');
    return (dot && dot[1]) ? dot + 1 : "";
}

static int parse_args(int argc, char **argv, const char **root, const char **manifest)
{
    *root = NULL;
    *manifest = NULL;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--manifest") == 0) {
            if (*manifest != NULL || i + 1 >= argc || argv[i + 1][0] == '\0')
                return -1;
            *manifest = argv[++i];
        } else if (argv[i][0] == '-' || argv[i][0] == '\0' || *root != NULL) {
            return -1;
        } else {
            *root = argv[i];
        }
    }
    return *root != NULL ? 0 : -1;
}

static int inspect_rules(const smac_vfs *vfs, const char *prefix,
                         const char *relpath, int *failed)
{
    if (!smac_vfs_exists(vfs, relpath)) {
        printf("%s_present=0\n%s_ok=0\n", prefix, prefix);
        return 0;
    }

    smac_rules rules = {0};
    if (smac_rules_load(vfs, relpath, &rules) != 0) {
        *failed = 1;
        printf("%s_present=1\n%s_ok=0\n", prefix, prefix);
        return 1;
    }

    printf("%s_present=1\n%s_ok=1\n%s_rules=%zu\n%s_world_sizes=%zu\n"
           "%s_techs=%zu\n%s_chassis=%zu\n%s_reactors=%zu\n"
           "%s_weapons=%zu\n%s_defenses=%zu\n%s_abilities=%zu\n"
           "%s_units=%zu\n%s_facilities=%zu\n%s_factions=%zu\n"
           "%s_terrain=%zu\n%s_resources=%zu\n%s_time_controls=%zu\n"
           "%s_citizens=%zu\n%s_socio_models=%zu\n%s_natural_landmarks=%zu\n",
           prefix, prefix,
           prefix, rules.rule_count,
           prefix, rules.world_size_count,
           prefix, rules.tech_count,
           prefix, rules.chassis_count,
           prefix, rules.reactor_count,
           prefix, rules.weapon_count,
           prefix, rules.defense_count,
           prefix, rules.ability_count,
           prefix, rules.unit_count,
           prefix, rules.facility_count,
           prefix, rules.faction_count,
           prefix, rules.terrain_count,
           prefix, rules.resource_count,
           prefix, rules.time_control_count,
           prefix, rules.citizen_count,
           prefix, rules.socio_model_count,
           prefix, rules.natural_landmark_count);
    smac_rules_free(&rules);
    return 1;
}

int main(int argc, char **argv)
{
    const char *game_root = NULL;
    const char *manifest_path = NULL;
    if (parse_args(argc, argv, &game_root, &manifest_path) != 0) {
        fprintf(stderr, "usage: smac_inspect <game_root> [--manifest <path>]\n");
        return 2;
    }

    smac_vfs *vfs = smac_vfs_open(game_root, NULL);
    if (!vfs) {
        fprintf(stderr, "smac_inspect: failed to open game root\n");
        return 1;
    }

    int failed = 0;
    if (manifest_path) {
        smac_vfs_manifest_report rep = {0};
        int rc = smac_vfs_verify_manifest(vfs, manifest_path, &rep);
        int manifest_ok = (rc == 0 && rep.total_entries > 0u &&
                           rep.verified_ok == rep.total_entries &&
                           rep.missing == 0u && rep.mismatched == 0u &&
                           rep.read_errors == 0u && rep.extra == 0u);
        if (!manifest_ok)
            failed = 1;
        printf("manifest_verify_ok=%d\nmanifest_total=%zu\nmanifest_ok=%zu\n"
               "manifest_missing=%zu\nmanifest_mismatched=%zu\n"
               "manifest_read_errors=%zu\nmanifest_extra=%zu\n",
               manifest_ok ? 1 : 0, rep.total_entries, rep.verified_ok,
               rep.missing, rep.mismatched, rep.read_errors, rep.extra);
    }

    magic_spec specs[] = {
        {"cvr", INSPECT_SMALL_MAX_BYTES, magic_cvr, 0, 0, 0},
        {"wav", INSPECT_SMALL_MAX_BYTES, magic_wav, 0, 0, 0},
        {"mp3", INSPECT_SMALL_MAX_BYTES, NULL, 0, 0, 0},
        {"amb", INSPECT_SMALL_MAX_BYTES, magic_amb, 0, 0, 0},
        {"wve", INSPECT_MEDIA_MAX_BYTES, magic_wve, 0, 0, 0},
        {"flc", INSPECT_MEDIA_MAX_BYTES, magic_flc, 0, 0, 0},
        {"ttf", INSPECT_SMALL_MAX_BYTES, magic_ttf, 0, 0, 0},
        {"sc",  INSPECT_SMALL_MAX_BYTES, magic_sc,  0, 0, 0},
    };
    size_t pcx_total = 0, pcx_ok = 0, pcx_failed = 0, pcx_max_w = 0, pcx_max_h = 0;
    uint64_t pcx_pixels = 0;
    size_t mp_total = 0, mp_ok = 0, mp_failed = 0;
    uint64_t mp_tiles = 0, mp_landmarks = 0;
    size_t other_total = 0;
    size_t file_count = smac_vfs_count(vfs);

    for (size_t i = 0; i < file_count; ++i) {
        const char *rel = smac_vfs_entry_path(vfs, i);
        const char *ext = path_ext(rel);
        uint8_t *buf = NULL;
        size_t len = 0;
        if (smac_txt_ieq(ext, "pcx")) {
            ++pcx_total;
            smac_pcx_image img = {0};
            if (smac_vfs_read_file(vfs, rel, INSPECT_PCX_MAX_BYTES, &buf, &len) == 0 &&
                smac_pcx_decode(buf, len, &img) == 0) {
                ++pcx_ok;
                if (img.width > pcx_max_w) pcx_max_w = img.width;
                if (img.height > pcx_max_h) pcx_max_h = img.height;
                pcx_pixels += (uint64_t)img.width * (uint64_t)img.height;
            } else {
                ++pcx_failed;
                failed = 1;
            }
            smac_pcx_free(&img);
            free(buf);
        } else if (smac_txt_ieq(ext, "mp")) {
            ++mp_total;
            smac_map map = {0};
            if (smac_vfs_read_file(vfs, rel, SMAC_MAP_MAX_FILE_BYTES, &buf, &len) == 0 &&
                smac_map_decode(buf, len, &map) == 0) {
                ++mp_ok;
                mp_tiles += (uint64_t)map.tile_count;
                mp_landmarks += (uint64_t)map.landmark_count;
            } else {
                ++mp_failed;
                failed = 1;
            }
            smac_map_free(&map);
            free(buf);
        } else {
            int matched = 0;
            for (size_t s = 0; s < sizeof specs / sizeof specs[0]; ++s) {
                if (smac_txt_ieq(ext, specs[s].ext)) {
                    matched = 1;
                    ++specs[s].total;
                    int ok;
                    if (specs[s].check == NULL) {
                        ok = inspect_mp3(vfs, rel, specs[s].max_bytes);
                    } else {
                        uint8_t head[SMAC_VFS_HEAD_BYTES];
                        size_t head_len = 0u, total_len = 0u;
                        ok = smac_vfs_entry_head(vfs, rel, head, sizeof head,
                                                 &head_len, &total_len) == 0 &&
                             total_len <= specs[s].max_bytes &&
                             specs[s].check(head, head_len, total_len);
                    }
                    if (ok) {
                        ++specs[s].ok;
                    } else {
                        ++specs[s].failed;
                        failed = 1;
                    }
                    break;
                }
            }
            if (!matched) ++other_total;
        }
    }

    printf("files_total=%zu\npcx_total=%zu\npcx_ok=%zu\npcx_failed=%zu\n"
           "pcx_max_width=%zu\npcx_max_height=%zu\npcx_total_pixels=%" PRIu64 "\n"
           "mp_total=%zu\nmp_ok=%zu\nmp_failed=%zu\n"
           "mp_total_tiles=%" PRIu64 "\nmp_total_landmarks=%" PRIu64 "\n",
           file_count, pcx_total, pcx_ok, pcx_failed, pcx_max_w, pcx_max_h,
           pcx_pixels, mp_total, mp_ok, mp_failed, mp_tiles, mp_landmarks);
    size_t magic_total = 0;
    for (size_t s = 0; s < sizeof specs / sizeof specs[0]; ++s) {
        magic_total += specs[s].total;
        printf("%s_total=%zu\n%s_ok=%zu\n%s_failed=%zu\n",
               specs[s].ext, specs[s].total,
               specs[s].ext, specs[s].ok,
               specs[s].ext, specs[s].failed);
    }
    printf("other_total=%zu\n", other_total);

    int alpha_present = inspect_rules(vfs, "alpha", "alpha.txt", &failed);
    int alphax_present = inspect_rules(vfs, "alphax", "alphax.txt", &failed);
    if ((!alpha_present && !alphax_present) ||
        (pcx_total + mp_total + magic_total) == 0u) {
        fprintf(stderr, "smac_inspect: no recognized game rules or assets found\n");
        failed = 1;
    }
    if (fflush(stdout) != 0 || ferror(stdout))
        failed = 1;
    smac_vfs_close(vfs);
    return failed ? 1 : 0;
}
