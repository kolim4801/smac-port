/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/session.h"
#include "ui/internal.h"

#include <stdio.h>
#include <stdlib.h>

static const uint64_t BASE_RULES_HASH = 0xe1161c9015027a4dULL;
static const uint64_t EXP_RULES_HASH = 0x1685918632c7e40fULL;
static const uint64_t DEFAULT_MAP_HASH = 0xbe37d52f6712c58cULL;
static const uint64_t TERRAIN_PCX_HASH = 0x132112a6d33b1799ULL;
static const uint64_t TER1_PCX_HASH = 0xf2d1957bb36954feULL;
static const uint64_t CONSOLE2_PCX_HASH = 0x783d069409b6a8e5ULL;
static const uint64_t CONSOLE_PCX_HASH = 0x61d87bee369df9d7ULL;
static const uint64_t UI_FONT_HASH = 0x6c0b013a45b13ad2ULL;
static const uint64_t model_hashes[SMAC_ISO_MODEL_COUNT] = {
    0xbfb6b95810e10e32ULL, 0x5f579af48779e187ULL, 0x6d8b97facfee39cfULL,
    0x81b04a837086f074ULL, 0xddbd8d8794cabae4ULL, 0xd727482d80d6289cULL,
    0xe34e18119890cc11ULL
};

static const char *find_by_hash(const smac_vfs *vfs, uint64_t want)
{
    size_t count = smac_vfs_count(vfs);
    for (size_t i = 0; i < count; ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        const unsigned char *p = (const unsigned char *)path;
        uint64_t hash = 14695981039346656037ULL;
        for (; *p; ++p) {
            unsigned char c = *p;
            if (c >= 0x41 && c <= 0x5a) c += 0x20;
            hash ^= c;
            hash *= 1099511628211ULL;
        }
        if (hash == want) return path;
    }
    return NULL;
}

static const char *find_faction_pcx(const smac_vfs *vfs, const char *stem)
{
    if (!vfs || !stem || !*stem) return NULL;

    char want[64];
    int len = snprintf(want, sizeof(want), "%s.pcx", stem);
    if (len < 0 || (size_t)len >= sizeof(want)) return NULL;

    for (size_t i = 0; i < (size_t)len; ++i) {
        unsigned char c = (unsigned char)want[i];
        if (c >= 0x41 && c <= 0x5a) want[i] = (char)(c + 0x20);
    }

    size_t count = smac_vfs_count(vfs);
    for (size_t i = 0; i < count; ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        const char *base = path;
        for (const char *p = path; *p; ++p) {
            if (*p == '/' || *p == '\\') base = p + 1;
        }

        size_t j = 0;
        for (; base[j] && want[j]; ++j) {
            unsigned char c = (unsigned char)base[j];
            if (c >= 0x41 && c <= 0x5a) c += 0x20;
            if (c != (unsigned char)want[j]) break;
        }
        if (!base[j] && !want[j]) return path;
    }
    return NULL;
}

static int read_external_file(const char *path, size_t max_bytes,
                              uint8_t **out_buf, size_t *out_len)
{
    uint8_t *buf = malloc(max_bytes);
    if (!buf) return -1;

    FILE *file = fopen(path, "rb");
    if (!file) {
        free(buf);
        return -1;
    }

    size_t len = fread(buf, 1, max_bytes, file);
    int failed = (len == max_bytes && fgetc(file) != EOF) || ferror(file);
    if (fclose(file) != 0) failed = 1;
    if (failed) {
        free(buf);
        return -1;
    }

    *out_buf = buf;
    *out_len = len;
    return 0;
}

static int load_world(smac_session *s, const smac_session_cfg *cfg)
{
    uint64_t seed = cfg->has_seed ? cfg->seed : 0x534d4143ULL;
    uint8_t *buf = NULL;
    size_t len = 0;
    const char *scenario = cfg->scenario_rel;

    if (cfg->use_worldgen) {
        if ((cfg->scenario_rel && *cfg->scenario_rel) ||
            (cfg->map_rel && *cfg->map_rel))
            return -1;

        uint8_t human_mask = cfg->human_mask ? cfg->human_mask : 0x02u;
        return smac_world_init_generated(&s->world, &s->rules, &cfg->gen_opts,
                                         seed, human_mask);
    }

    if (scenario && *scenario) {
        int rc = *scenario == '/'
            ? read_external_file(scenario, SMAC_SAV_MAX_FILE_BYTES, &buf, &len)
            : smac_vfs_read_file(s->vfs, scenario, SMAC_SAV_MAX_FILE_BYTES, &buf, &len);
        if (rc != 0) return -1;

        smac_sav sav = {0};
        smac_sav_variant variant = cfg->use_expansion
            ? SMAC_SAV_VARIANT_SMAX : SMAC_SAV_VARIANT_SMAC;
        rc = smac_sav_decode(buf, len, variant, &sav);
        free(buf);
        if (rc == 0)
            rc = smac_world_init_from_sav(&s->world, &s->rules, &sav, seed, cfg->human_mask);
        smac_sav_free(&sav);
        return rc;
    }

    uint8_t human_mask = cfg->human_mask ? cfg->human_mask : 0x02u;
    const char *path = cfg->map_rel && *cfg->map_rel
        ? cfg->map_rel : find_by_hash(s->vfs, DEFAULT_MAP_HASH);
    if (!path || smac_vfs_read_file(s->vfs, path, 8u * 1024u * 1024u, &buf, &len) != 0)
        return -1;

    smac_map map = {0};
    int rc = smac_map_decode(buf, len, &map);
    free(buf);
    if (rc == 0)
        rc = smac_world_init_from_map(&s->world, &s->rules, &map, seed, human_mask);
    smac_map_free(&map);
    return rc;
}

static void load_assets(smac_session *s)
{
    uint8_t *buf = NULL;
    size_t len = 0;
    const size_t small_limit = 2u * 1024u * 1024u;

    smac_iso_assets_init(&s->assets);
    const char *path = find_by_hash(s->vfs, TERRAIN_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 2u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_terrain_pcx(&s->assets, buf, len);
        free(buf);
    }

    path = find_by_hash(s->vfs, TER1_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 4u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_ter_pcx(&s->assets, buf, len);
        free(buf);
    }

    const uint64_t console_hashes[] = {CONSOLE2_PCX_HASH, CONSOLE_PCX_HASH};
    for (size_t i = 0; i < sizeof(console_hashes) / sizeof(console_hashes[0]); ++i) {
        path = find_by_hash(s->vfs, console_hashes[i]);
        if (path && smac_vfs_read_file(s->vfs, path, 4u * small_limit, &buf, &len) == 0) {
            int rc = smac_iso_assets_load_console_pcx(&s->assets, buf, len);
            free(buf);
            if (rc == 0) break;
        }
    }

    for (size_t faction_id = 1; faction_id < SMAC_SIM_MAX_FACTIONS; ++faction_id) {
        if (!s->world.factions[faction_id].active ||
            !s->world.factions[faction_id].file_stem[0])
            continue;
        path = find_faction_pcx(s->vfs, s->world.factions[faction_id].file_stem);
        if (path && smac_vfs_read_file(s->vfs, path, 4u * small_limit, &buf, &len) == 0) {
            smac_iso_assets_load_faction_pcx(&s->assets, (uint8_t)faction_id, buf, len);
            free(buf);
        }
    }

    for (unsigned slot = SMAC_ISO_MODEL_COLONY; slot < SMAC_ISO_MODEL_COUNT; ++slot) {
        path = find_by_hash(s->vfs, model_hashes[slot]);
        if (path && smac_vfs_read_file(s->vfs, path, small_limit, &buf, &len) == 0) {
            smac_iso_assets_load_model_cvr(&s->assets, slot, buf, len);
            free(buf);
        }
    }

    path = find_by_hash(s->vfs, UI_FONT_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_font_ttf(&s->assets, buf, len, 13);
        free(buf);
    }
}

int smac_session_open(smac_session *s, const smac_session_cfg *cfg, smac_seats *seats_opt)
{
    if (!s || !cfg || !cfg->data_dir || !*cfg->data_dir || !cfg->vw || !cfg->vh)
        return -1;
    if (cfg->vw > SIZE_MAX / sizeof(uint32_t) / cfg->vh) return -1;

    smac_session tmp = {0};
    tmp.vfs = smac_vfs_open(cfg->data_dir, NULL);
    if (!tmp.vfs) goto fail;

    const char *rules_path = find_by_hash(tmp.vfs, cfg->use_expansion
                                         ? EXP_RULES_HASH : BASE_RULES_HASH);
    if (!rules_path || smac_rules_load(tmp.vfs, rules_path, &tmp.rules) != 0 ||
        smac_rules_validate(&tmp.rules) != 0 || load_world(&tmp, cfg) != 0)
        goto fail;

    load_assets(&tmp);
    tmp.fb = calloc((size_t)cfg->vw * cfg->vh, sizeof(*tmp.fb));
    if (!tmp.fb) goto fail;
    tmp.vw = cfg->vw;
    tmp.vh = cfg->vh;
    tmp.loaded = 1;
    smac_ui_init(&tmp.ui, &tmp.world, seats_opt, tmp.vw, tmp.vh);
    if (seats_opt && smac_ui_count_humans(&tmp.world) >= 2) {
        int i = 0;
        for (; i < SMAC_INPUT_MAX_DEVICES; ++i)
            if (seats_opt->dev[i].in_use && seats_opt->dev[i].player >= 2) break;
        if (i == SMAC_INPUT_MAX_DEVICES) {
            for (i = 0; i < SMAC_INPUT_MAX_DEVICES; ++i) {
                const smac_device *dev = &seats_opt->dev[i];
                if (dev->in_use && (dev->kind == SMAC_DEV_MOUSE_KB || dev->kind == SMAC_DEV_TOUCH))
                    smac_seats_set_shared(seats_opt, i, 1);
            }
        }
    }
    if (tmp.assets.console_bezel.rgba && tmp.assets.console_bezel.w && tmp.assets.console_bezel.h) {
        tmp.ui.console_bezel_w = tmp.assets.console_bezel.w;
        tmp.ui.console_bezel_h = tmp.assets.console_bezel.h;
        tmp.ui.show_minimap = 1;
    }
    if (smac_ui_advance_ai_and_handover(&tmp.ui, &tmp.world, seats_opt) != 0) goto fail;
    if (cfg->save_path && *cfg->save_path &&
        smac_ui_set_save_path(&tmp.ui, cfg->save_path) != 0) goto fail;

    smac_session_close(s);
    *s = tmp;
    s->world.rules = &s->rules;
    return 0;

fail:
    smac_session_close(&tmp);
    return -1;
}

void smac_session_close(smac_session *s)
{
    if (!s) return;
    free(s->fb);
    smac_ui_free(&s->ui);
    smac_iso_assets_free(&s->assets);
    smac_world_free(&s->world);
    smac_rules_free(&s->rules);
    if (s->vfs) smac_vfs_close(s->vfs);
    *s = (smac_session){0};
}

int smac_session_render(smac_session *s)
{
    if (!s || !s->loaded || !s->fb) return -1;
    return smac_ui_render(&s->ui, &s->world, &s->assets, s->fb, s->vw, s->vh);
}

int smac_session_write_ppm(const smac_session *s, const char *path)
{
    if (!s || !s->loaded || !s->fb || !path || !*path) return -1;

    size_t row_bytes = (size_t)s->vw * 3u;
    uint8_t *row = malloc(row_bytes);
    if (!row) return -1;

    FILE *file = fopen(path, "wb");
    if (!file) {
        free(row);
        return -1;
    }

    int failed = fprintf(file, "P6\n%u %u\n255\n", s->vw, s->vh) < 0;
    const uint32_t *pixel = s->fb;
    for (unsigned y = 0; y < s->vh && !failed; ++y) {
        for (size_t x = 0; x < row_bytes; x += 3) {
            uint32_t p = *pixel++;
            row[x] = (uint8_t)(p >> 24);
            row[x + 1] = (uint8_t)(p >> 16);
            row[x + 2] = (uint8_t)(p >> 8);
        }
        failed = fwrite(row, 1, row_bytes, file) != row_bytes;
    }

    if (fclose(file) != 0) failed = 1;
    free(row);
    return failed ? -1 : 0;
}
