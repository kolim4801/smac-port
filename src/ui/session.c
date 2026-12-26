/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/session.h"
#include "ui/internal.h"
#include "fmt/txt.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int is_abs_path(const char *p)
{
    if (!p) return 0;
    return p[0] == '/' || (isalpha((unsigned char)p[0]) && p[1] == ':' && (p[2] == '/' || p[2] == '\\'));
}

static const uint64_t BASE_RULES_HASH = 0xe1161c9015027a4dULL;
static const uint64_t EXP_RULES_HASH = 0x1685918632c7e40fULL;
static const uint64_t DEFAULT_MAP_HASH = 0xbe37d52f6712c58cULL;
static const uint64_t TERRAIN_PCX_HASH = 0x132112a6d33b1799ULL;
static const uint64_t TER1_PCX_HASH = 0xf2d1957bb36954feULL;
static const uint64_t CONSOLE2_PCX_HASH = 0x783d069409b6a8e5ULL;
static const uint64_t CONSOLE_PCX_HASH = 0x61d87bee369df9d7ULL;
static const uint64_t UI_FONT_HASH = 0x6c0b013a45b13ad2ULL;
static const uint64_t CONSOLE2_X_PCX_HASH = 0xcef5f40d2628f581ULL;
static const uint64_t CONSOLE_X_PCX_HASH = 0x16ee42258f704c17ULL;
static const uint64_t INTERFACE_PCX_HASH = 0xb42e5a9cac4d026dULL;
static const uint64_t NEWICONS_PCX_HASH = 0x0372e021e687ad90ULL;
static const uint64_t CONSOLE_EXTRAS_HASH = 0x344265f7e84bd0b8ULL;
static const uint64_t MENU_PCX_HASH = 0xb3335489bfe4daa7ULL;
static const uint64_t OPENINGA_PCX_HASH = 0x6c9e46b79caf8ccfULL;
static const uint64_t XOPENINGA_PCX_HASH = 0x18189589d5496749ULL;
static const uint64_t PICKFAC_PCX_HASH = 0xa3687e5467e7c15bULL;
static const uint64_t DESWIN_PCX_HASH = 0x0b49956d9bea5c6eULL;
static const uint64_t SOCWIN_PCX_HASH = 0xbcf64ffdf3c66c7fULL;
static const uint64_t FRAME_PCX_HASH = 0xc25c8ea0f25c59bbULL;
static const uint64_t HOLOBOOK_PCX_HASH = 0xedd7c07b7064fe21ULL;
static const uint64_t COUNCIL_SM_PCX_HASH = 0x2bbfc2b315eb4824ULL;
static const uint64_t REPORT_PCX_HASH = 0x8e428d982d3763c6ULL;
static const uint64_t HOF_PCX_HASH = 0x570790aef5c3a117ULL;
static const uint64_t BOLD_FONT_HASH = 0x00bbbb035e884870ULL;
static const uint64_t TITLE_FONT_HASH = 0x3cb096124faefc54ULL;
static const uint64_t SCENARIO_TXT_HASH = 0x5a57351ae2adf789ULL;
static const uint64_t TUTOR_TXT_HASH = 0x3cd9940f432a2d79ULL;
static const uint64_t model_hashes[SMAC_ISO_MODEL_COUNT] = {
    0xbfb6b95810e10e32ULL, 0x5f579af48779e187ULL, 0x6d8b97facfee39cfULL,
    0x81b04a837086f074ULL, 0xddbd8d8794cabae4ULL, 0xd727482d80d6289cULL,
    0xe34e18119890cc11ULL
};

static const char *find_by_hash(const smac_vfs *vfs, uint64_t want)
{
    return smac_vfs_find_by_hash(vfs, want);
}

static int load_optional_script(const smac_vfs *vfs, uint64_t hash,
                                smac_dialog_script *out)
{
    const char *path = find_by_hash(vfs, hash);
    if (!path) return 0;

    uint8_t *buf = NULL;
    size_t len = 0;
    if (smac_vfs_read_file(vfs, path, SMAC_TXT_MAX_FILE_BYTES, &buf, &len) != 0)
        return -1;
    int rc = smac_dialog_script_parse(buf, len, out);
    free(buf);
    return rc == 0 ? 0 : -1;
}

static void load_optional_script_ci(const smac_vfs *vfs, const char *rel_name,
                                    smac_dialog_script *out)
{
    (void)load_optional_script(vfs, smac_audio_path_hash(rel_name), out);
}

static void load_faction_scripts(smac_session *s)
{
    for (uint8_t fac = 1; fac < SMAC_SIM_MAX_FACTIONS; ++fac) {
        smac_dialog_script *script = &s->faction_scripts[fac];
        smac_dialog_script_free(script);
        const smac_sim_faction *f = &s->world.factions[fac];
        if (!f->active || !f->file_stem[0]) continue;
        char path[sizeof f->file_stem + sizeof ".txt"];
        snprintf(path, sizeof path, "%s.txt", f->file_stem);
        load_optional_script_ci(s->vfs, path, script);
    }
}

static int resolve_overlay_root(const smac_session_cfg *cfg, char *buf,
                                 size_t cap, const char **out)
{
    *out = NULL;
    if (cfg->overlay_dir && *cfg->overlay_dir) {
        *out = cfg->overlay_dir;
        return 0;
    }
    if (!cfg->scenario_rel || !*cfg->scenario_rel || is_abs_path(cfg->scenario_rel))
        return 0;
    const char *s1 = strrchr(cfg->scenario_rel, '/');
    const char *s2 = strrchr(cfg->scenario_rel, '\\');
    const char *slash = s1;
    if (s2 && (!slash || s2 > slash)) slash = s2;
    if (!slash || slash == cfg->scenario_rel) return 0;

    size_t base_len = strlen(cfg->data_dir);
    while (base_len > 1u && cfg->data_dir[base_len - 1u] == '/') --base_len;
    size_t dir_len = (size_t)(slash - cfg->scenario_rel);
    size_t sep_len = cfg->data_dir[base_len - 1u] == '/' ? 0u : 1u;
    if (base_len >= cap || sep_len >= cap - base_len ||
        dir_len >= cap - base_len - sep_len)
        return -1;
    memcpy(buf, cfg->data_dir, base_len);
    if (sep_len) buf[base_len] = '/';
    memcpy(buf + base_len + sep_len, cfg->scenario_rel, dir_len);
    buf[base_len + sep_len + dir_len] = '\0';
    *out = buf;
    return 0;
}

static void build_scenario_vars(const smac_world *w, uint8_t faction_id,
                                 char date4[32], smac_dialog_vars *vars)
{
    uint8_t fac = (faction_id >= 1 && faction_id < SMAC_SIM_MAX_FACTIONS &&
                   w->factions[faction_id].active) ? faction_id : w->active_faction;
    uint8_t win = (w->victory_faction >= 1 && w->victory_faction < SMAC_SIM_MAX_FACTIONS &&
                   w->factions[w->victory_faction].active) ? w->victory_faction : fac;
    *vars = (smac_dialog_vars){0};
    snprintf(date4, 32, "M.Y. %u", (unsigned)w->year);
    vars->date[4] = date4;
    vars->title[0] = "Leader";
    vars->title[1] = "Leader";
    vars->name[1] = w->factions[win].leader_name;
    vars->name[2] = w->factions[fac].leader_name;
    vars->faction[2] = w->factions[win].formal_name;
    vars->faction[3] = w->factions[fac].formal_name;
    vars->year[0] = (int32_t)(w->year <= (uint32_t)INT32_MAX ? w->year : INT32_MAX);
    vars->num[0] = w->scenario.active ? w->scenario.objective_victory_count : SMAC_SCENARIO_OBJ_DISABLED;
    vars->num[1] = w->scenario.active ? w->scenario.objective_instant_count : SMAC_SCENARIO_OBJ_DISABLED;
    vars->num[2] = smac_world_faction_objectives(w, fac);
    vars->num[3] = smac_world_mandatory_retirement_year(w);
    vars->num[4] = smac_world_retirement_warning_years(w);
}

static const char *dialog_body(const smac_dialog_entry *entry)
{
    if (!entry) return NULL;
    if (entry->body && entry->body[0]) return entry->body;
    return entry->caption[0] ? entry->caption : NULL;
}

static void sync_diplo_flavour(smac_session *s)
{
    s->ui.diplo_flavour[0] = '\0';
    if (s->ui.screen != SMAC_UI_SCREEN_DIPLO) return;
    const smac_world *w = &s->world;
    uint8_t target = smac_ui_diplo_target(&s->ui, w);
    if (!target || target >= SMAC_SIM_MAX_FACTIONS) return;
    uint16_t flags = smac_world_diplo_flags(w, w->active_faction, target);
    const smac_dialog_script *script = &s->faction_scripts[target];
    const char *body = NULL;
    if (flags & (SMAC_DIPLO_TREATY | SMAC_DIPLO_PACT))
        body = dialog_body(smac_dialog_script_find(script, "FACTIONTREATY"));
    else if (flags & SMAC_DIPLO_TRUCE)
        body = dialog_body(smac_dialog_script_find(script, "FACTIONTRUCE"));
    if (!body) body = dialog_body(smac_dialog_script_find(script, "BLURB"));
    if (!body) return;

    char date4[32];
    smac_dialog_vars vars;
    build_scenario_vars(w, target, date4, &vars);
    (void)smac_dialog_format_text(body, &vars, s->ui.diplo_flavour,
                                  sizeof s->ui.diplo_flavour);
}

static void sync_leader_portrait_flc(smac_session *s)
{
    const smac_world *w = &s->world;
    const char *stem = NULL;
    uint8_t fac = 0;

    switch (s->ui.screen) {
    case SMAC_UI_SCREEN_DIPLO:
        fac = smac_ui_diplo_target(&s->ui, w);
        if (fac >= 1 && fac < SMAC_SIM_MAX_FACTIONS && w->factions[fac].active)
            stem = w->factions[fac].file_stem;
        break;
    case SMAC_UI_SCREEN_COUNCIL:
        fac = w->council.governor_faction;
        if (fac < 1 || fac >= SMAC_SIM_MAX_FACTIONS || !w->factions[fac].active)
            fac = w->active_faction;
        if (fac >= 1 && fac < SMAC_SIM_MAX_FACTIONS)
            stem = w->factions[fac].file_stem;
        break;
    case SMAC_UI_SCREEN_SETUP: {
        uint8_t idx = s->ui.setup_faction_idx < 7 ? s->ui.setup_faction_idx : 0;
        uint8_t ridx = s->ui.setup_roster[idx];
        if (s->rules.factions && ridx < s->rules.faction_count)
            stem = s->rules.factions[ridx].file_stem;
        fac = (uint8_t)(idx + 1u);
        break;
    }
    default:
        break;
    }

    if (!stem || !stem[0] ||
        (s->leader_flc_failed_stem[0] && smac_txt_ieq(s->leader_flc_failed_stem, stem))) {
        s->assets.active_portrait_flc = (smac_iso_sprite){0};
        s->assets.active_portrait_faction = 0;
        smac_portrait_flc_close(&s->leader_flc);
        return;
    }
    if (smac_portrait_flc_open_vfs(&s->leader_flc, s->vfs, stem) != 0) {
        snprintf(s->leader_flc_failed_stem, sizeof s->leader_flc_failed_stem, "%s", stem);
        s->assets.active_portrait_flc = (smac_iso_sprite){0};
        s->assets.active_portrait_faction = 0;
        return;
    }
    s->leader_flc_failed_stem[0] = '\0';
    s->assets.active_portrait_faction =
        smac_portrait_flc_sprite(&s->leader_flc, &s->assets.active_portrait_flc) ? fac : 0;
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
        int rc = is_abs_path(scenario)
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

static void load_assets(smac_session *s, const smac_session_cfg *cfg)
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

    const uint64_t console_hashes[] = {
        CONSOLE2_X_PCX_HASH, CONSOLE_X_PCX_HASH, CONSOLE2_PCX_HASH, CONSOLE_PCX_HASH
    };
    for (size_t i = s->world.ruleset_is_expansion ? 0u : 2u;
         i < sizeof(console_hashes) / sizeof(console_hashes[0]); ++i) {
        path = find_by_hash(s->vfs, console_hashes[i]);
        if (path && smac_vfs_read_file(s->vfs, path, 4u * small_limit, &buf, &len) == 0) {
            int rc = smac_iso_assets_load_console_pcx(&s->assets, buf, len);
            free(buf);
            if (rc == 0) break;
        }
    }

    path = find_by_hash(s->vfs, INTERFACE_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 4u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_interface_pcx(&s->assets, buf, len);
        free(buf);
    }
    path = find_by_hash(s->vfs, NEWICONS_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 4u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_newicons_pcx(&s->assets, buf, len);
        free(buf);
    }
    path = find_by_hash(s->vfs, CONSOLE_EXTRAS_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 4u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_console_extras_pcx(&s->assets, buf, len);
        free(buf);
    }
    path = find_by_hash(s->vfs, MENU_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 2u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_menu_pcx(&s->assets, buf, len);
        free(buf);
    }
    path = find_by_hash(s->vfs, s->world.ruleset_is_expansion
                        ? XOPENINGA_PCX_HASH : OPENINGA_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 4u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_sprite_pcx(&s->assets.title_bg, buf, len, 0, 0, 0, 0, 0, 0);
        free(buf);
    }
    path = find_by_hash(s->vfs, PICKFAC_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 4u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_sprite_pcx(&s->assets.pickfac_bg, buf, len, 520, 5, 250, 74, 0, 1);
        free(buf);
    }
    path = find_by_hash(s->vfs, FRAME_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 4u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_sprite_pcx(&s->assets.screen_frame, buf, len, 0, 0, 0, 0, 0, 0);
        free(buf);
    }
    path = find_by_hash(s->vfs, DESWIN_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 2u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_sprite_pcx(&s->assets.workshop_bg, buf, len, 23, 0, 545, 368, 0, 1);
        free(buf);
    }
    path = find_by_hash(s->vfs, SOCWIN_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 2u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_sprite_pcx(&s->assets.socio_icons, buf, len, 0, 0, 0, 0, 0, 1);
        free(buf);
    }
    path = find_by_hash(s->vfs, COUNCIL_SM_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_sprite_pcx(&s->assets.council_emblem, buf, len, 0, 0, 0, 0, 0, 0);
        free(buf);
    }
    path = find_by_hash(s->vfs, REPORT_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_sprite_pcx(&s->assets.report_icons, buf, len, 0, 0, 0, 0, 0, 1);
        free(buf);
    }
    path = find_by_hash(s->vfs, HOLOBOOK_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 2u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_sprite_pcx(&s->assets.holobook_bg, buf, len, 0, 0, 0, 0, 0, 0);
        free(buf);
    }
    path = find_by_hash(s->vfs, HOF_PCX_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, 2u * small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_sprite_pcx(&s->assets.hof_bg, buf, len, 0, 0, 0, 0, 0, 0);
        free(buf);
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

    static const char *const chassis_cvrs[] = {
        "VI.cvr", "VSP.cvr", "VHTp.cvr", "VFL.cvr", "VCU.cvr", "VJTp.cvr",
        "VCT.cvr", "VGS.cvr", "VRCP00.cvr", "VTA.cvr", "VCL.cvr", "Vpt.cvr",
        "Nw.cvr", "Ni.cvr", "nlc.cvr", "VGMC.cvr", "VGMT.cvr", "VHR.cvr",
        "Vm.cvr", "VCUW.cvr"
    };
    static const char *const weapon_cvrs[] = {
        "Vw00.cvr", "VW01.cvr", "VW02.cvr", "Vw03.cvr", "VW04.cvr", "VW05.cvr",
        "VW06.cvr", "VW07.cvr", "Vw08.cvr", "Vw09.cvr", "VW10.cvr", "VW11.cvr",
        "Vw12.cvr", "Vw13.cvr", "VW14.cvr", "VWNAA.cvr"
    };
    static const char *const special_cvrs[] = {
        "Sdp.cvr", "Sags.cvr", "Sas.cvr", "Scd.cvr", "Scj.cvr", "Sft.cvr",
        "Sht.cvr", "Ssf.cvr"
    };
    static const struct {
        const char *const *names;
        unsigned count;
    } extra_cvrs[] = {
        {chassis_cvrs, sizeof chassis_cvrs / sizeof chassis_cvrs[0]},
        {weapon_cvrs, sizeof weapon_cvrs / sizeof weapon_cvrs[0]},
        {special_cvrs, sizeof special_cvrs / sizeof special_cvrs[0]}
    };
    for (unsigned kind = 0; kind < sizeof extra_cvrs / sizeof extra_cvrs[0]; ++kind) {
        for (unsigned idx = 0; idx < extra_cvrs[kind].count; ++idx) {
            const char *name = extra_cvrs[kind].names[idx];
            path = smac_vfs_find_by_hash(s->vfs, smac_audio_path_hash(name));
            if (path && smac_vfs_read_file(s->vfs, path, small_limit, &buf, &len) == 0) {
                smac_iso_assets_load_extra_cvr(&s->assets, kind, idx, buf, len);
                free(buf);
            }
        }
    }

    uint32_t ref_h = cfg->vh > 768u ? cfg->vh : 768u;
    uint32_t ui_size = (uint32_t)((13u * (uint64_t)ref_h + 384u) / 768u);
    uint32_t title_size = (uint32_t)((16u * (uint64_t)ref_h + 384u) / 768u);
    uint16_t ui_px = (uint16_t)(ui_size > 24u ? 24u : ui_size < 13u ? 13u : ui_size);
    uint16_t title_px = (uint16_t)(title_size > 30u ? 30u : title_size < 16u ? 16u : title_size);
    path = find_by_hash(s->vfs, UI_FONT_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_font_ttf(&s->assets, buf, len, ui_px);
        free(buf);
    }
    path = find_by_hash(s->vfs, BOLD_FONT_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_bold_font_ttf(&s->assets, buf, len, ui_px);
        free(buf);
    }
    path = find_by_hash(s->vfs, TITLE_FONT_HASH);
    if (path && smac_vfs_read_file(s->vfs, path, small_limit, &buf, &len) == 0) {
        smac_iso_assets_load_title_font_ttf(&s->assets, buf, len, title_px);
        free(buf);
    }
}

static int apply_start_screen(smac_session *s, const smac_session_cfg *cfg)
{
    if (!cfg->has_start_screen) return 0;
    smac_ui_screen previous = s->ui.screen;
    switch ((smac_ui_screen)cfg->start_screen) {
    case SMAC_UI_SCREEN_BASE: {
        uint32_t base_id = 0;
        for (size_t i = 0; i < s->world.base_count; ++i) {
            const smac_sim_base *base = &s->world.bases[i];
            if (!base->alive || base->faction_id != s->world.active_faction) continue;
            base_id = base->id;
            break;
        }
        /* Only an explicit generated-world preview may consume a Colony Pod. */
        if (!base_id && cfg->use_worldgen) {
            for (size_t i = 0; i < s->world.unit_count; ++i) {
                const smac_sim_unit *unit = &s->world.units[i];
                if (!unit->alive || unit->faction_id != s->world.active_faction ||
                    unit->proto_id >= s->world.proto_count ||
                    s->world.protos[unit->proto_id].plan != 8) continue;
                if (smac_world_found_base(&s->world, unit->id, NULL, &base_id) != 0)
                    return -1;
                s->ui.selected_unit_id = 0;
                break;
            }
        }
        if (base_id) smac_ui_open_base_screen(&s->ui, base_id);
        break;
    }
    case SMAC_UI_SCREEN_SOCIO: smac_ui_open_socio(&s->ui, &s->world); break;
    case SMAC_UI_SCREEN_WORKSHOP: smac_ui_open_workshop(&s->ui, &s->world); break;
    case SMAC_UI_SCREEN_DIPLO: smac_ui_open_diplo(&s->ui, &s->world); break;
    case SMAC_UI_SCREEN_COUNCIL: smac_ui_open_council(&s->ui, &s->world); break;
    case SMAC_UI_SCREEN_DATALINKS: smac_ui_open_datalinks(&s->ui, &s->world, 0, 0); break;
    case SMAC_UI_SCREEN_REPORTS: smac_ui_open_reports(&s->ui, &s->world, 0); break;
    case SMAC_UI_SCREEN_MAP:
    case SMAC_UI_SCREEN_TITLE:
    case SMAC_UI_SCREEN_SETUP:
    case SMAC_UI_SCREEN_ENDING:
        s->ui.screen = (smac_ui_screen)cfg->start_screen;
        break;
    case SMAC_UI_SCREEN_MODS: smac_ui_open_mods(&s->ui); break;
    case SMAC_UI_SCREEN_MULTIPLAYER: smac_ui_open_multiplayer(&s->ui); break;
    default: return -1;
    }
    /* Keep private game screens behind the initial hotseat curtain. */
    if (previous == SMAC_UI_SCREEN_HANDOVER || previous == SMAC_UI_SCREEN_RECONNECT) {
        s->ui.reconnect_return_screen = (uint8_t)s->ui.screen;
        s->ui.screen = previous;
    }
    return 0;
}

static int faction_rules_are_alien(const smac_faction *rules)
{
    if (!rules) return 0;
    for (size_t i = 0; i < rules->mod_count && i < SMAC_RULES_MAX_MODS; ++i) {
        if (smac_txt_ieq(rules->mods[i].kind, "ALIEN")) return 1;
    }
    return 0;
}

static smac_audio_theme resolve_amb_theme(const smac_session *s)
{
    if (s->ui.screen == SMAC_UI_SCREEN_TITLE || s->ui.screen == SMAC_UI_SCREEN_SETUP)
        return SMAC_AUDIO_THEME_START;

    uint8_t fac = s->world.active_faction;
    if (fac < SMAC_SIM_MAX_FACTIONS) {
        const char *stem = s->world.factions[fac].file_stem;
        if (smac_txt_ieq(stem, "caretake") || smac_txt_ieq(stem, "usurper") ||
            (s->world.ruleset_is_expansion &&
             faction_rules_are_alien(smac_world_faction_rules(&s->world, fac))))
            return SMAC_AUDIO_THEME_SET_A;
        if (smac_txt_ieq(stem, "gaians") || smac_txt_ieq(stem, "fungboy"))
            return SMAC_AUDIO_THEME_SET_G;
        if (smac_txt_ieq(stem, "believe") || smac_txt_ieq(stem, "angels"))
            return SMAC_AUDIO_THEME_SET_B;
        if (smac_txt_ieq(stem, "morgan") || smac_txt_ieq(stem, "pirates"))
            return SMAC_AUDIO_THEME_SET_M;
        if (smac_txt_ieq(stem, "peace") || smac_txt_ieq(stem, "drone"))
            return SMAC_AUDIO_THEME_SET_P;
        if (smac_txt_ieq(stem, "spartans") || smac_txt_ieq(stem, "hive"))
            return SMAC_AUDIO_THEME_SET_S;
        if (smac_txt_ieq(stem, "univ") || smac_txt_ieq(stem, "cyborg"))
            return SMAC_AUDIO_THEME_SET_U;
    }
    return s->world.ruleset_is_expansion ? SMAC_AUDIO_THEME_SET_A : SMAC_AUDIO_THEME_START;
}

static void sync_amb_theme(smac_session *s)
{
    smac_audio_theme next = resolve_amb_theme(s);
    if ((uint8_t)next != s->active_amb_theme) {
        (void)smac_audio_set_theme(&s->audio, next);
        s->active_amb_theme = (uint8_t)next;
    }
}

static void collect_base_audio_state(const smac_world *w, uint8_t fac,
                                     uint16_t out_fac_counts[128], uint32_t *riots, uint32_t *golden)
{
    memset(out_fac_counts, 0, 128 * sizeof *out_fac_counts);
    *riots = *golden = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *base = &w->bases[i];
        if (!base->alive || base->faction_id != fac)
            continue;
        for (unsigned fid = 0; fid < 128; ++fid) {
            if ((base->facilities_mask[fid / 64u] & (UINT64_C(1) << (fid % 64u))) &&
                out_fac_counts[fid] < UINT16_MAX)
                ++out_fac_counts[fid];
        }
        if (base->state_flags & SMAC_BASE_FLAG_RIOT) ++*riots;
        if (base->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE) ++*golden;
    }
}

static uint32_t current_interlude_mask(const smac_session *s, uint8_t fac)
{
    const smac_world *w = &s->world;
    uint32_t mask = 0;
    if (w->turn >= 15) mask |= 1u << 0;
    if (w->turn >= 35) mask |= 1u << 1;
    if (w->turn >= 60) mask |= 1u << 2;

    if (!fac || fac >= SMAC_SIM_MAX_FACTIONS || !w->factions[fac].is_human)
        return mask;
    if (w->factions[fac].tech_count >= 5) mask |= 1u << 3;
    if (w->factions[fac].tech_count >= 15) mask |= 1u << 4;

    if (!w->rules || !w->rules->facilities) return mask;
    uint64_t built[2] = {0, 0};
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *base = &w->bases[i];
        if (!base->alive || base->faction_id != fac) continue;
        built[0] |= base->facilities_mask[0];
        built[1] |= base->facilities_mask[1];
    }
    for (size_t f = 0; f < w->rules->facility_count && f < 128u; ++f) {
        if ((built[f / 64u] & (UINT64_C(1) << (f % 64u))) &&
            w->rules->facilities[f].is_project)
            return mask | (1u << 5);
    }
    return mask;
}

static uint8_t eliminated_factions_mask(const smac_world *w)
{
    uint8_t mask = 0;
    for (unsigned f = 0; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (w->factions[f].eliminated) mask |= (uint8_t)(1u << f);
    }
    return mask;
}

static void snapshot_faction_audio_state(smac_session *s, uint8_t fac)
{
    const smac_world *w = &s->world;
    memcpy(s->prev_tech_mask[fac], w->factions[fac].tech_mask,
           sizeof s->prev_tech_mask[fac]);
    collect_base_audio_state(w, fac, s->prev_fac_counts[fac],
                             &s->prev_riot_count[fac], &s->prev_golden_count[fac]);
    s->prev_low_energy[fac] = w->factions[fac].energy_credits < 10;
}

static void snapshot_all_audio_state(smac_session *s)
{
    for (uint8_t fac = 1; fac < SMAC_SIM_MAX_FACTIONS; ++fac) {
        snapshot_faction_audio_state(s, fac);
        s->interludes_shown_mask[fac] = current_interlude_mask(s, fac);
    }
    s->ui.interludes_shown_mask = s->interludes_shown_mask[s->world.active_faction];
    s->prev_eliminated_mask = eliminated_factions_mask(&s->world);
    s->modal_queue_head = s->modal_queue_count = 0;
}

static void queue_voice_if_present(smac_session *s, const char *rel_path, int interrupt)
{
    uint64_t hash = smac_audio_path_hash(rel_path);
    if (smac_audio_find_vfs_by_hash(s->vfs, hash))
        (void)smac_audio_queue_speech_hash(&s->audio, hash, 1, interrupt);
}

static void drain_ui_audio_evts(smac_session *s)
{
    for (unsigned i = 0; i < s->ui.audio_evt_count; ++i) {
        const smac_ui_audio_evt *e = &s->ui.audio_evts[i];
        switch (e->kind) {
        case SMAC_UI_AEVT_CUE:
            (void)smac_audio_play_cue(&s->audio, (smac_audio_cue)e->cue);
            break;
        case SMAC_UI_AEVT_BATTLE:
            (void)smac_audio_play_battle(&s->audio);
            break;
        case SMAC_UI_AEVT_SPEECH_PATH:
            queue_voice_if_present(s, e->path, e->interrupt);
            break;
        }
    }
    smac_ui_clear_audio_evts(&s->ui);
}

static const smac_dialog_entry *pending_modal_entry(const smac_session *s,
                                                   const smac_pending_modal *modal)
{
    char key[24];
    if (modal->kind == 3) {
        snprintf(key, sizeof key, "INTERLUDE%u", (unsigned)modal->script_idx);
        return smac_dialog_script_find(&s->interlude_script, key);
    }
    if (modal->kind == 1)
        snprintf(key, sizeof key, "TECH%d", modal->art_id);
    else
        snprintf(key, sizeof key, "FAC%d", modal->art_id + 1);
    return smac_dialog_script_find(&s->blurbs_script, key);
}

static void queue_pending_modal(smac_session *s, uint8_t faction_id, uint8_t kind,
                                int16_t art_id, uint8_t script_idx)
{
    if (s->modal_queue_count >= SMAC_SESSION_MODAL_QUEUE_CAP)
        return;
    for (unsigned i = 0; i < s->modal_queue_count; ++i) {
        unsigned slot = (s->modal_queue_head + i) % SMAC_SESSION_MODAL_QUEUE_CAP;
        const smac_pending_modal *pending = &s->modal_queue[slot];
        if (pending->faction_id == faction_id && pending->kind == kind &&
            pending->art_id == art_id && pending->script_idx == script_idx)
            return;
    }

    smac_pending_modal modal = {
        .faction_id = faction_id, .kind = kind, .art_id = art_id, .script_idx = script_idx
    };
    if (pending_modal_entry(s, &modal)) {
        unsigned tail = (s->modal_queue_head + s->modal_queue_count) % SMAC_SESSION_MODAL_QUEUE_CAP;
        s->modal_queue[tail] = modal;
        ++s->modal_queue_count;
    }
}

static int flush_pending_modal(smac_session *s)
{
    if (!s->modal_queue_count || s->ui.screen != SMAC_UI_SCREEN_MAP ||
        s->ui.modal_open || s->movie.active)
        return 0;

    unsigned offset = 0;
    unsigned slot = s->modal_queue_head;
    while (offset < s->modal_queue_count &&
           s->modal_queue[slot].faction_id != s->ui.viewer_faction) {
        ++offset;
        slot = (slot + 1u) % SMAC_SESSION_MODAL_QUEUE_CAP;
    }
    if (offset == s->modal_queue_count)
        return 0;

    smac_pending_modal modal = s->modal_queue[slot];
    if (offset == 0) {
        s->modal_queue_head = (slot + 1u) % SMAC_SESSION_MODAL_QUEUE_CAP;
    } else {
        for (++offset; offset < s->modal_queue_count; ++offset) {
            unsigned next = (slot + 1u) % SMAC_SESSION_MODAL_QUEUE_CAP;
            s->modal_queue[slot] = s->modal_queue[next];
            slot = next;
        }
    }
    --s->modal_queue_count;

    const smac_dialog_entry *entry = pending_modal_entry(s, &modal);
    if (!entry)
        return 0;

    const smac_rules *rules = s->world.rules;
    const char *title = entry->caption;
    const char *body = dialog_body(entry);
    if (modal.kind == 3) {
        if (!title[0]) title = "Interlude";
        body = entry->body;
    } else if (rules) {
        size_t id = (size_t)modal.art_id;
        if (modal.kind == 1 && rules->techs && id < rules->tech_count && rules->techs[id].name[0])
            title = rules->techs[id].name;
        else if (modal.kind == 2 && rules->facilities && id < rules->facility_count)
            title = rules->facilities[id].name;
    }
    smac_ui_open_modal(&s->ui, modal.kind, modal.art_id, title, body);
    return 1;
}

static int observe_world_audio_deltas(smac_session *s)
{
    sync_amb_theme(s);
    if (s->movie.active || s->ui.screen == SMAC_UI_SCREEN_HANDOVER ||
        s->ui.screen == SMAC_UI_SCREEN_RECONNECT || s->ui.screen == SMAC_UI_SCREEN_TITLE ||
        s->ui.screen == SMAC_UI_SCREEN_SETUP)
        return 0;

    const smac_world *w = &s->world;
    uint8_t cur_elim = eliminated_factions_mask(w);
    if (cur_elim & ~s->prev_eliminated_mask)
        (void)smac_audio_play_cue(&s->audio, SMAC_AUDIO_CUE_FACTION_GONE);
    s->prev_eliminated_mask = cur_elim;

    uint8_t fac = w->active_faction;
    if (fac >= 1 && fac < SMAC_SIM_MAX_FACTIONS && w->factions[fac].active &&
        w->factions[fac].is_human && s->ui.viewer_faction == fac) {
        char path[40];
        uint64_t added_tech[2] = {
            w->factions[fac].tech_mask[0] & ~s->prev_tech_mask[fac][0],
            w->factions[fac].tech_mask[1] & ~s->prev_tech_mask[fac][1]
        };
        if (added_tech[0] || added_tech[1])
            (void)smac_audio_play_cue(&s->audio, SMAC_AUDIO_CUE_NEW_DATA);
        for (unsigned word = 0; word < 2; ++word) {
            uint64_t added = added_tech[word];
            for (unsigned tech = word * 64u; added; ++tech, added >>= 1) {
                if (!(added & UINT64_C(1))) continue;
                snprintf(path, sizeof path, "voices/tech%u.mp3", tech);
                queue_voice_if_present(s, path, 0);
                queue_pending_modal(s, fac, 1, (int16_t)tech, 0);
            }
        }

        uint16_t cur_fac_counts[128];
        uint32_t riots, golden;
        collect_base_audio_state(w, fac, cur_fac_counts, &riots, &golden);
        const smac_rules *rules = w->rules;
        for (unsigned facility = 0; facility < 128; ++facility) {
            if (cur_fac_counts[facility] <= s->prev_fac_counts[fac][facility]) continue;
            snprintf(path, sizeof path, "voices/fac%u.mp3", facility + 1u);
            uint64_t hash = smac_audio_path_hash(path);
            if (smac_audio_find_vfs_by_hash(s->vfs, hash)) {
                (void)smac_audio_queue_speech_hash(&s->audio, hash, 1, 0);
            } else {
                snprintf(path, sizeof path, "voices/fac%u0.mp3", facility + 1u);
                queue_voice_if_present(s, path, 0);
            }
            if (rules && rules->facilities && facility < rules->facility_count &&
                rules->facilities[facility].is_project)
                queue_pending_modal(s, fac, 2, (int16_t)facility, 0);
        }

        if (riots > s->prev_riot_count[fac])
            (void)smac_audio_play_cue(&s->audio, SMAC_AUDIO_CUE_DRONE_RIOT);
        else if (riots < s->prev_riot_count[fac])
            (void)smac_audio_play_cue(&s->audio, SMAC_AUDIO_CUE_DRONE_RIOT_END);
        if (golden > s->prev_golden_count[fac])
            (void)smac_audio_play_cue(&s->audio, SMAC_AUDIO_CUE_GOLDEN_AGE);
        else if (golden < s->prev_golden_count[fac])
            (void)smac_audio_play_cue(&s->audio, SMAC_AUDIO_CUE_GOLDEN_AGE_END);
        if (!s->prev_low_energy[fac] && w->factions[fac].energy_credits < 10)
            (void)smac_audio_play_cue(&s->audio, SMAC_AUDIO_CUE_LOW_ENERGY);

        uint32_t newly_reached = current_interlude_mask(s, fac) & ~s->interludes_shown_mask[fac];
        for (unsigned idx = 0; idx < 6; ++idx) {
            uint32_t bit = 1u << idx;
            if (!(newly_reached & bit)) continue;
            s->interludes_shown_mask[fac] |= bit;
            queue_pending_modal(s, fac, 3, -1, (uint8_t)idx);
        }
        s->ui.interludes_shown_mask = s->interludes_shown_mask[fac];
        snapshot_faction_audio_state(s, fac);
    }
    return flush_pending_modal(s);
}

static uint64_t built_projects_mask(const smac_world *w)
{
    if (!w || !w->rules || !w->rules->facilities) return 0u;
    size_t first = w->rules->facility_count;
    for (size_t i = 0; i < w->rules->facility_count && i < 128u; ++i) {
        if (w->rules->facilities[i].is_project) {
            first = i;
            break;
        }
    }
    if (first >= w->rules->facility_count) return 0u;
    uint64_t mask = 0u;
    for (size_t b = 0; b < w->base_count; ++b) {
        const smac_sim_base *base = &w->bases[b];
        if (!base->alive) continue;
        for (size_t pid = first; pid < w->rules->facility_count && pid - first < 64u && pid < 128u; ++pid) {
            if (base->facilities_mask[pid / 64u] & (UINT64_C(1) << (pid % 64u)))
                mask |= UINT64_C(1) << (pid - first);
        }
    }
    return mask;
}

int smac_session_open(smac_session *s, const smac_session_cfg *cfg, smac_seats *seats_opt)
{
    if (!s || !cfg || !cfg->data_dir || !*cfg->data_dir || !cfg->vw || !cfg->vh)
        return -1;
    if (cfg->vw > SIZE_MAX / sizeof(uint32_t) / cfg->vh) return -1;

    smac_session tmp = {0};
    smac_portrait_flc_init(&tmp.leader_flc);
    tmp.leader_flc_failed_stem[0] = '\0';
    if (cfg->overlay_dir_count > 0 && cfg->overlay_dirs) {
        tmp.vfs = smac_vfs_open_overlays(cfg->data_dir, cfg->overlay_dirs, cfg->overlay_dir_count);
    } else {
        size_t mod_overlay_count = 0;
        char mod_dirs[SMAC_VFS_MAX_OVERLAYS][1280];
        const char *mod_ptrs[SMAC_VFS_MAX_OVERLAYS];

        if ((!cfg->overlay_dir || !*cfg->overlay_dir) && cfg->save_path && *cfg->save_path) {
            const char *s1 = strrchr(cfg->save_path, '/');
            const char *s2 = strrchr(cfg->save_path, '\\');
            const char *sep = s1;
            if (s2 && (!sep || s2 > sep)) sep = s2;

            if (sep) {
                char save_dir[256];
                size_t dir_len = 0;
                if (sep == cfg->save_path) {
                    dir_len = 1;
                } else if (sep == cfg->save_path + 2 && isalpha((unsigned char)cfg->save_path[0]) && cfg->save_path[1] == ':') {
                    dir_len = 3;
                } else {
                    dir_len = (size_t)(sep - cfg->save_path);
                }
                if (dir_len < sizeof(save_dir)) {
                    memcpy(save_dir, cfg->save_path, dir_len);
                    save_dir[dir_len] = '\0';
                } else {
                    save_dir[0] = '\0';
                    dir_len = 0;
                }

                if (dir_len > 0) {
                    char mods_cfg_path[512];
                    int n = (save_dir[dir_len - 1] == '/' || save_dir[dir_len - 1] == '\\')
                        ? snprintf(mods_cfg_path, sizeof(mods_cfg_path), "%smods.cfg", save_dir)
                        : snprintf(mods_cfg_path, sizeof(mods_cfg_path), "%s/mods.cfg", save_dir);

                    if (n >= 0 && (size_t)n < sizeof(mods_cfg_path)) {
                        FILE *f = fopen(mods_cfg_path, "r");
                        if (f) {
                            char line[128];
                            while (fgets(line, sizeof(line), f) && mod_overlay_count < SMAC_VFS_MAX_OVERLAYS) {
                                char *start = line;
                                while (*start && isspace((unsigned char)*start)) start++;
                                char *end = start + strlen(start);
                                while (end > start && isspace((unsigned char)end[-1])) end--;
                                *end = '\0';

                                if (!*start || strcmp(start, ".") == 0 || strcmp(start, "..") == 0 ||
                                    strchr(start, '/') || strchr(start, '\\'))
                                    continue;

                                char cand[1280];
                                struct stat st;
                                int ok = 0;

                                size_t dlen = strlen(cfg->data_dir);
                                int cn = (dlen > 0 && (cfg->data_dir[dlen - 1] == '/' || cfg->data_dir[dlen - 1] == '\\'))
                                    ? snprintf(cand, sizeof(cand), "%sMods/%s", cfg->data_dir, start)
                                    : snprintf(cand, sizeof(cand), "%s/Mods/%s", cfg->data_dir, start);

                                if (cn >= 0 && (size_t)cn < sizeof(cand) && stat(cand, &st) == 0 && S_ISDIR(st.st_mode)) {
                                    ok = 1;
                                } else {
                                    cn = (save_dir[dir_len - 1] == '/' || save_dir[dir_len - 1] == '\\')
                                        ? snprintf(cand, sizeof(cand), "%sMods/%s", save_dir, start)
                                        : snprintf(cand, sizeof(cand), "%s/Mods/%s", save_dir, start);

                                    if (cn >= 0 && (size_t)cn < sizeof(cand) && stat(cand, &st) == 0 && S_ISDIR(st.st_mode)) {
                                        ok = 1;
                                    }
                                }

                                if (ok) {
                                    int mn = snprintf(mod_dirs[mod_overlay_count], sizeof(mod_dirs[mod_overlay_count]), "%s", cand);
                                    if (mn >= 0 && (size_t)mn < sizeof(mod_dirs[mod_overlay_count])) {
                                        mod_ptrs[mod_overlay_count] = mod_dirs[mod_overlay_count];
                                        mod_overlay_count++;
                                    }
                                }
                            }
                            fclose(f);
                        }
                    }
                }
            }
        }

        if (mod_overlay_count > 0) {
            tmp.vfs = smac_vfs_open_overlays(cfg->data_dir, mod_ptrs, mod_overlay_count);
        } else {
            char overlay_buf[1024];
            const char *overlay_root = NULL;
            if (resolve_overlay_root(cfg, overlay_buf, sizeof(overlay_buf), &overlay_root) != 0)
                goto fail;
            tmp.vfs = smac_vfs_open(cfg->data_dir, overlay_root);
        }
    }
    if (!tmp.vfs) goto fail;

    const char *rules_path = find_by_hash(tmp.vfs, cfg->use_expansion
                                         ? EXP_RULES_HASH : BASE_RULES_HASH);
    if (!rules_path || smac_rules_load(tmp.vfs, rules_path, &tmp.rules) != 0 ||
        smac_rules_validate(&tmp.rules) != 0)
        goto fail;
    (void)smac_rules_load_faction_roster(&tmp.rules, tmp.vfs);
    if (load_world(&tmp, cfg) != 0)
        goto fail;
    if (cfg->smart_ai) tmp.world.smart_ai = 1u;
    if (cfg->bugfix_rules) tmp.world.bugfix_rules = 1u;

    load_assets(&tmp, cfg);
    if (cfg->hd_pack_dir && cfg->hd_pack_dir[0])
        (void)smac_iso_assets_load_hd_pack(&tmp.assets, cfg->hd_pack_dir);
    tmp.assets.vfs = tmp.vfs;
    if (load_optional_script(tmp.vfs, SCENARIO_TXT_HASH, &tmp.scenario_script) != 0 ||
        load_optional_script(tmp.vfs, TUTOR_TXT_HASH, &tmp.tutor_script) != 0)
        goto fail;
    if (cfg->use_expansion) {
        load_optional_script_ci(tmp.vfs, "blurbsx.txt", &tmp.blurbs_script);
        load_optional_script_ci(tmp.vfs, "interludex.txt", &tmp.interlude_script);
    }
    if (tmp.blurbs_script.entry_count == 0)
        load_optional_script_ci(tmp.vfs, "Blurbs.txt", &tmp.blurbs_script);
    if (tmp.interlude_script.entry_count == 0)
        load_optional_script_ci(tmp.vfs, "Interlude.txt", &tmp.interlude_script);
    load_faction_scripts(&tmp);
    tmp.fb = calloc((size_t)cfg->vw * cfg->vh, sizeof(*tmp.fb));
    if (!tmp.fb) goto fail;
    tmp.vw = cfg->vw;
    tmp.vh = cfg->vh;
    tmp.loaded = 1;
    smac_ui_init(&tmp.ui, &tmp.world, seats_opt, tmp.vw, tmp.vh);
    if (cfg->has_graphics_mode) {
        tmp.ui.prefs.graphics_mode = (uint8_t)(cfg->graphics_mode <= 2u ? cfg->graphics_mode : 2u);
    } else {
        const char *mode = getenv("SMAC_GRAPHICS_MODE");
        if (mode) {
            if (strcmp(mode, "0") == 0 || strcmp(mode, "classic") == 0)
                tmp.ui.prefs.graphics_mode = 0u;
            else if (strcmp(mode, "1") == 0 || strcmp(mode, "enhanced") == 0)
                tmp.ui.prefs.graphics_mode = 1u;
            else if (strcmp(mode, "2") == 0 || strcmp(mode, "ultra") == 0)
                tmp.ui.prefs.graphics_mode = 2u;
        }
    }
    tmp.ui.cam.graphics_mode = tmp.ui.prefs.graphics_mode;
    tmp.ui.render_alpha = 1.0f;
    tmp.ui.prefs.smart_ai = tmp.world.smart_ai;
    tmp.ui.prefs.bugfix_rules = tmp.world.bugfix_rules;
    snprintf(tmp.ui.data_dir, sizeof tmp.ui.data_dir, "%.255s", cfg->data_dir);
    tmp.ui.reveal_map = cfg->reveal_map;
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
    tmp.ui.setup_world_size = cfg->use_worldgen ? cfg->gen_opts.world_size_idx : 2;
    tmp.ui.setup_difficulty = cfg->use_worldgen ? cfg->gen_opts.difficulty
        : tmp.world.factions[tmp.world.active_faction].difficulty;
    if (cfg->save_path && *cfg->save_path &&
        smac_ui_set_save_path(&tmp.ui, cfg->save_path) != 0) goto fail;
    if (apply_start_screen(&tmp, cfg) != 0) goto fail;
    sync_diplo_flavour(&tmp);
    if (tmp.world.scenario.active && tmp.ui.screen == SMAC_UI_SCREEN_MAP) {
        const smac_dialog_entry *intro = smac_dialog_script_find_scenario_msg(
            &tmp.scenario_script, SMAC_SCEN_MSG_INTRO);
        if (intro && intro->caption[0]) {
            char date4[32];
            smac_dialog_vars vars;
            build_scenario_vars(&tmp.world, tmp.world.active_faction, date4, &vars);
            smac_dialog_format_text(intro->caption, &vars, tmp.ui.status_msg,
                                    sizeof(tmp.ui.status_msg));
        }
    }

    smac_audio_init(&tmp.audio, tmp.vfs,
                    (cfg->has_seed ? cfg->seed : UINT64_C(0x534d4143)) ^ UINT64_C(0xA0D10));
    snapshot_all_audio_state(&tmp);
    smac_ui_clear_audio_evts(&tmp.ui);
    smac_audio_theme theme = resolve_amb_theme(&tmp);
    tmp.active_amb_theme = (uint8_t)theme;
    (void)smac_audio_set_theme(&tmp.audio, theme);
    smac_movie_index_init(&tmp.movie_index);
    (void)smac_movie_index_load(&tmp.movie_index, tmp.vfs);
    smac_movie_init(&tmp.movie);
    if (tmp.world.victory_type != SMAC_VICTORY_NONE ||
        tmp.ui.screen == SMAC_UI_SCREEN_ENDING)
        tmp.ending_movie_shown = 1u;
    tmp.world.rules = &tmp.rules;
    tmp.project_movies_shown = built_projects_mask(&tmp.world);

    smac_session_close(s);
    *s = tmp;
    s->world.rules = &s->rules;
    smac_ui_layout lay;
    smac_ui_compute_layout_for_ui(&s->ui, s->vw, s->vh, &lay);
    smac_iso_camera pcam = s->ui.cam;
    pcam.graphics_mode = s->ui.prefs.graphics_mode;
    pcam.hide_grid = !s->ui.prefs.show_grid;
    pcam.view_h = (lay.has_console && lay.bottom_bar.y > 0) ? (uint16_t)lay.bottom_bar.y : 0;
    pcam.anim_tick = s->ui.anim_tick;
    uint8_t pviewer = (s->ui.reveal_map || (s->ui.editor_omniscient &&
        (s->ui.screen == SMAC_UI_SCREEN_EDITOR || s->ui.editor_paint_mode))) ? 0 : s->ui.viewer_faction;
    if (lay.has_console && s->assets.console_bezel.rgba && lay.console_panel.h > 0) {
        uint16_t opaque_y = 0;
        if (smac_iso_ensure_console_cache(&s->assets, s->vw, (unsigned)lay.console_panel.h,
                                          lay.console_panel.y, &opaque_y) == 0 &&
            opaque_y > 0 && opaque_y < s->vh)
            pcam.clip_h = opaque_y;
    } else if (!lay.has_console && lay.bottom_bar.y > 0 && lay.bottom_bar.h > 0 &&
               (unsigned)lay.bottom_bar.y < s->vh) {
        pcam.clip_h = (uint16_t)lay.bottom_bar.y;
    }
    smac_iso_prewarm(&s->world, &s->assets, &pcam, pviewer, s->vw, s->vh);
    sync_leader_portrait_flc(s);
    return 0;

fail:
    smac_session_close(&tmp);
    return -1;
}

void smac_session_close(smac_session *s)
{
    if (!s) return;
    s->leader_flc_failed_stem[0] = '\0';
    s->assets.active_portrait_flc = (smac_iso_sprite){0};
    s->assets.active_portrait_faction = 0;
    smac_portrait_flc_close(&s->leader_flc);
    smac_movie_close(&s->movie);
    smac_audio_free(&s->audio);
    free(s->fb);
    smac_ui_free(&s->ui);
    s->assets.vfs = NULL;
    smac_iso_assets_free(&s->assets);
    smac_world_free(&s->world);
    smac_rules_free(&s->rules);
    smac_dialog_script_free(&s->scenario_script);
    smac_dialog_script_free(&s->tutor_script);
    smac_dialog_script_free(&s->blurbs_script);
    smac_dialog_script_free(&s->interlude_script);
    for (unsigned fac = 0; fac < SMAC_SIM_MAX_FACTIONS; ++fac)
        smac_dialog_script_free(&s->faction_scripts[fac]);
    if (s->vfs) smac_vfs_close(s->vfs);
    *s = (smac_session){0};
}

int smac_session_resize(smac_session *s, unsigned vw, unsigned vh)
{
    if (!s || !s->loaded || vw < 320u || vh < 240u || vw > 4096u || vh > 4096u)
        return -1;
    if (vw == s->vw && vh == s->vh) return 0;

    uint32_t *new_fb = calloc((size_t)vw * vh, sizeof *new_fb);
    if (!new_fb) return -1;
    free(s->fb);
    s->fb = new_fb;
    s->vw = vw;
    s->vh = vh;
    smac_ui_resize(&s->ui, vw, vh);
    return 0;
}

int smac_session_format_scenario_msg(const smac_session *s, smac_scenario_msg_kind kind,
                                     uint8_t faction_id, char *out, size_t out_cap)
{
    if (!s || !s->loaded || !out || out_cap == 0u) return -1;
    const smac_dialog_entry *entry = smac_dialog_script_find_scenario_msg(
        &s->scenario_script, kind);
    if (!entry) return -1;
    const char *text = (entry->body && entry->body[0]) ? entry->body : entry->caption;
    char date4[32];
    smac_dialog_vars vars;
    build_scenario_vars(&s->world, faction_id, date4, &vars);
    return smac_dialog_format_text(text, &vars, out, out_cap);
}

int smac_session_render(smac_session *s)
{
    if (!s || !s->loaded || !s->fb) return -1;
    s->ui.cam.graphics_mode = s->ui.prefs.graphics_mode;
    if (s->movie.active) {
        int rc = smac_movie_render(&s->movie, s->fb, s->vw, s->vh, &s->assets);
        if (rc == 0 && !s->ui.gpu_shader_active && s->ui.prefs.shader_mode != 0u)
            smac_ui_apply_shader_fb(s->fb, s->vw, s->vh, s->ui.prefs.shader_mode);
        return rc;
    }
    return smac_ui_render(&s->ui, &s->world, &s->assets, s->fb, s->vw, s->vh);
}

int smac_session_render_interp(smac_session *s, double alpha)
{
    if (!s || !s->loaded || !s->fb) return -1;
    if (isnan(alpha) || alpha > 1.0) alpha = 1.0;
    else if (alpha < 0.0) alpha = 0.0;

    s->ui.render_alpha = (float)alpha;
    int rc = smac_session_render(s);
    s->ui.render_alpha = 1.0f;
    return rc;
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

int smac_session_play_cue(smac_session *s, smac_audio_cue cue)
{
    if (!s || !s->loaded) return -1;
    return smac_audio_play_cue(&s->audio, cue);
}

size_t smac_session_mix_audio(smac_session *s, int16_t *out_stereo, size_t frames)
{
    if (!s || !s->loaded) return 0u;
    return smac_audio_mix(&s->audio, out_stereo, frames);
}

int smac_session_play_intro_movie(smac_session *s)
{
    if (!s || !s->loaded) return -1;
    uint64_t hashes[3] = {
        s->world.ruleset_is_expansion ? SMAC_MOVIE_HASH_OPENINGX : SMAC_MOVIE_HASH_OPENING,
        SMAC_MOVIE_HASH_OPENING,
        SMAC_MOVIE_HASH_OPEN
    };
    for (size_t i = 0u; i < 3u; ++i) {
        if (smac_movie_open_vfs_hash(&s->movie, s->vfs, hashes[i], &s->audio) == 0)
            return 0;
    }
    return -1;
}

int smac_session_play_project_movie(smac_session *s, int32_t project_index)
{
    if (!s || !s->loaded || project_index < 0) return -1;
    uint64_t h = smac_movie_index_lookup(&s->movie_index, project_index);
    if (!h) return -1;
    return smac_movie_open_vfs_hash(&s->movie, s->vfs, h, &s->audio);
}

static uint64_t faction_movie_hash(const smac_world *w, uint8_t fid)
{
    if (!w || !fid || fid >= SMAC_SIM_MAX_FACTIONS) return 0;
    const smac_faction *fr = smac_world_faction_rules(w, fid);
    const char *stem = fr && fr->file_stem[0] ? fr->file_stem : w->factions[fid].file_stem;
    if (!stem[0] || !memchr(stem, '\0', SMAC_RULES_MAX_ID) || strpbrk(stem, "/\\")) return 0;
    char path[SMAC_RULES_MAX_ID + sizeof "movies/.wve"];
    int n = snprintf(path, sizeof path, "movies/%s.wve", stem);
    if (n < 0 || (size_t)n >= sizeof path) return 0;
    uint64_t hash = smac_vfs_path_hash(path);
    if (hash == SMAC_MOVIE_HASH_VICTORY_A || hash == SMAC_MOVIE_HASH_VICTORY_B ||
        hash == SMAC_MOVIE_HASH_TRANSCEND || hash == SMAC_MOVIE_HASH_THEYTRANSCEND ||
        hash == SMAC_MOVIE_HASH_DEFEAT_M || hash == SMAC_MOVIE_HASH_DEFEAT_W ||
        hash == SMAC_MOVIE_HASH_DEFEAT_A || hash == SMAC_MOVIE_HASH_OPENING ||
        hash == SMAC_MOVIE_HASH_OPENINGX || hash == SMAC_MOVIE_HASH_OPEN)
        return 0;
    return hash;
}

int smac_session_play_ending_movie(smac_session *s)
{
    if (!s || !s->loaded || s->world.victory_type == SMAC_VICTORY_NONE) return -1;
    uint8_t fac = s->ui.viewer_faction;
    int viewer_won = fac == 0 || (fac < SMAC_SIM_MAX_FACTIONS &&
        (s->world.victory_faction == fac ||
         (s->world.victory_winners_mask & (1u << fac)) != 0));
    uint64_t hashes[3] = {0};
    size_t nh = 0;
    if (s->world.victory_type == SMAC_VICTORY_DEFEAT ||
        s->world.victory_type == SMAC_VICTORY_RETIREMENT || !viewer_won) {
        if (s->world.victory_type == SMAC_VICTORY_TRANSCENDENCE)
            hashes[nh++] = SMAC_MOVIE_HASH_THEYTRANSCEND;
        const smac_faction *fr = smac_world_faction_rules(&s->world, fac);
        int is_female = fr && (fr->leader_gender[0] == 'F' || fr->leader_gender[0] == 'f');
        if (faction_rules_are_alien(fr)) {
            hashes[nh++] = SMAC_MOVIE_HASH_DEFEAT_A;
            hashes[nh++] = SMAC_MOVIE_HASH_DEFEAT_M;
        } else if (is_female) {
            hashes[nh++] = SMAC_MOVIE_HASH_DEFEAT_W;
            hashes[nh++] = SMAC_MOVIE_HASH_DEFEAT_M;
        } else {
            hashes[nh++] = SMAC_MOVIE_HASH_DEFEAT_M;
        }
    } else {
        uint8_t wf = (s->world.victory_faction > 0 && s->world.victory_faction < SMAC_SIM_MAX_FACTIONS)
                   ? s->world.victory_faction : fac;
        uint64_t winner_clip = faction_movie_hash(&s->world, wf);
        /* VICTORY_A/B are SMAX Progenitor endings (close_us/close_ct); never play them for human wins. */
        if (s->world.victory_type == SMAC_VICTORY_TRANSCENDENCE) {
            hashes[nh++] = SMAC_MOVIE_HASH_TRANSCEND;
        } else if (s->world.victory_type == SMAC_VICTORY_PROGENITOR &&
                   wf > 0 && wf < SMAC_SIM_MAX_FACTIONS) {
            const smac_faction *wfr = smac_world_faction_rules(&s->world, wf);
            const char *stem = (wfr && wfr->file_stem[0]) ? wfr->file_stem : s->world.factions[wf].file_stem;
            if (smac_txt_ieq(stem, "caretake"))
                hashes[nh++] = SMAC_MOVIE_HASH_VICTORY_B;
            else if (smac_txt_ieq(stem, "usurper"))
                hashes[nh++] = SMAC_MOVIE_HASH_VICTORY_A;
        }
        if (winner_clip) hashes[nh++] = winner_clip;
    }
    for (size_t i = 0; i < nh; ++i)
        if (smac_movie_open_vfs_hash(&s->movie, s->vfs, hashes[i], &s->audio) == 0)
            return 0;
    return -1;
}

static void check_world_movie_triggers(smac_session *s)
{
    if (!s || !s->loaded || s->movie.active) return;

    uint64_t cur = built_projects_mask(&s->world);
    uint64_t added = cur & ~s->project_movies_shown;
    if (added) {
        for (int32_t p = 0; p < 64; ++p) {
            uint64_t bit = UINT64_C(1) << (unsigned)p;
            if (!(added & bit)) continue;
            s->project_movies_shown |= bit;
            if (smac_session_play_project_movie(s, p) == 0) return;
        }
    }

    if (!s->ending_movie_shown && s->ui.screen == SMAC_UI_SCREEN_ENDING) {
        s->ending_movie_shown = 1u;
        (void)smac_session_play_ending_movie(s);
    }
}

int smac_session_tick(smac_session *s, uint32_t dt_ms)
{
    if (!s || !s->loaded) return 0;
    smac_audio_service_reloads(&s->audio);
    if (s->movie.active) {
        sync_leader_portrait_flc(s);
        drain_ui_audio_evts(s);
        int was_paused = s->movie.paused;
        uint32_t prev_frame = s->movie.frames_shown;
        int still = smac_movie_step(&s->movie, dt_ms);
        int dirty = observe_world_audio_deltas(s);
        return dirty || !still || (!was_paused && s->movie.frames_shown != prev_frame);
    }
    int dirty = smac_ui_tick_camera(&s->ui, &s->world);
    if (s->ui.anim_unit_id && s->ui.anim_duration_ms > 0) {
        s->ui.anim_prev_progress_ms = s->ui.anim_progress_ms;
        s->ui.anim_progress_ms += dt_ms;
        if (s->ui.anim_progress_ms >= s->ui.anim_duration_ms) {
            s->ui.anim_unit_id = 0;
            s->ui.anim_progress_ms = 0;
            s->ui.anim_prev_progress_ms = 0;
        }
        dirty = 1;
    }
    if (s->ui.fx_active && s->ui.fx_ticks_left > 0) {
        --s->ui.fx_ticks_left;
        if (s->ui.fx_shake_ticks > 0)
            --s->ui.fx_shake_ticks;
        if (s->ui.fx_ticks_left == 0) {
            s->ui.fx_active = 0;
            s->ui.fx_shake_ticks = 0;
        }
        dirty = 1;
    }
    if (smac_ui_step_ai_turn(&s->ui, &s->world, s->ui.ai_turn_seats) > 0)
        dirty = 1;
    check_world_movie_triggers(s);
    smac_ui_multiplayer_tick(&s->ui, &s->world);
    drain_ui_audio_evts(s);
    dirty |= observe_world_audio_deltas(s);
    sync_diplo_flavour(s);
    sync_leader_portrait_flc(s);
    if (!s->movie.active && s->leader_flc.active) {
        char prev_stem[sizeof(s->leader_flc.stem)];
        snprintf(prev_stem, sizeof prev_stem, "%s", s->leader_flc.stem);
        int stepped = smac_portrait_flc_step(&s->leader_flc, dt_ms);
        if (!s->leader_flc.active) {
            snprintf(s->leader_flc_failed_stem, sizeof s->leader_flc_failed_stem, "%s", prev_stem);
            s->assets.active_portrait_flc = (smac_iso_sprite){0};
            s->assets.active_portrait_faction = 0;
            dirty = 1;
        } else if (stepped) {
            if (!smac_portrait_flc_sprite(&s->leader_flc, &s->assets.active_portrait_flc)) {
                s->assets.active_portrait_flc = (smac_iso_sprite){0};
                s->assets.active_portrait_faction = 0;
            }
            dirty = 1;
        }
    }
    if (s->ui.mp_ctx != NULL && s->ui.screen == SMAC_UI_SCREEN_MULTIPLAYER) {
        dirty = 1;
    }
    return (s->movie.active || dirty) ? 1 : 0;
}

int smac_session_handle_event(smac_session *s, smac_seats *seats,
                              const smac_input_event *ev)
{
    if (!s || !s->loaded || !ev) return 0;
    if (s->movie.active) {
        if (seats && ev->device >= 0 && !smac_seats_authoritative(seats, ev->device))
            return 0;
        switch (ev->cmd) {
        case SMAC_CMD_MENU:
        case SMAC_CMD_CONTEXT:
            smac_movie_toggle_pause(&s->movie);
            return 1;
        case SMAC_CMD_SELECT:
        case SMAC_CMD_CANCEL:
        case SMAC_CMD_NAV_BACK:
            smac_movie_skip(&s->movie);
            observe_world_audio_deltas(s);
            return 1;
        default:
            return 0;
        }
    }
    smac_ui_screen prev_screen = s->ui.screen;
    int handled = smac_ui_handle_event(&s->ui, &s->world, seats, ev);
    if (handled > 0) {
        if (prev_screen == SMAC_UI_SCREEN_SETUP &&
            s->ui.screen != SMAC_UI_SCREEN_SETUP &&
            s->ui.screen != SMAC_UI_SCREEN_TITLE) {
            snapshot_all_audio_state(s);
            s->leader_flc_failed_stem[0] = '\0';
            load_faction_scripts(s);
            for (uint8_t fid = 1; fid < SMAC_SIM_MAX_FACTIONS; ++fid) {
                if (!s->world.factions[fid].active ||
                    !s->world.factions[fid].file_stem[0])
                    continue;
                const char *fpcx = find_faction_pcx(s->vfs, s->world.factions[fid].file_stem);
                uint8_t *fbuf = NULL;
                size_t flen = 0;
                if (fpcx && smac_vfs_read_file(s->vfs, fpcx, 8u * 1024u * 1024u, &fbuf, &flen) == 0) {
                    smac_iso_assets_load_faction_pcx(&s->assets, fid, fbuf, flen);
                    free(fbuf);
                }
            }
        }
        int menu_click = ev->cmd == SMAC_CMD_MENU || ev->cmd == SMAC_CMD_SELECT;
        for (unsigned i = 0; menu_click && i < s->ui.audio_evt_count; ++i) {
            const smac_ui_audio_evt *e = &s->ui.audio_evts[i];
            if (e->kind == SMAC_UI_AEVT_CUE && e->cue == SMAC_AUDIO_CUE_MENU_CLICK)
                menu_click = 0;
        }
        drain_ui_audio_evts(s);
        if (menu_click)
            (void)smac_audio_play_cue(&s->audio, SMAC_AUDIO_CUE_MENU_CLICK);
        check_world_movie_triggers(s);
        observe_world_audio_deltas(s);
    } else if (handled == 0) {
        handled = flush_pending_modal(s);
    }
    sync_diplo_flavour(s);
    sync_leader_portrait_flc(s);
    return handled;
}
