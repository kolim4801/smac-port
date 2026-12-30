/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_SETUP_VERSION
#define SMAC_SETUP_VERSION "1.0.4"
#endif
#include "gogsetup/gogsetup_wizard.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const gog_ids[] = { "1207658936", NULL };
static const char *const folder_hints[] = { "Sid Meier's Alpha Centauri", "Alpha Centauri", "SMAC", NULL };
static const char *const exe_prefixes[] = { "setup_sid_meiers_alpha_centauri", "setup_alpha_centauri", NULL };
static const GogOptionSpec options[] = {
    { "ruleset", "Ruleset", GOG_OPT_CHOICE, "smac", { "SMAC", "Alien Crossfire (SMAX)" }, { "smac", "smax" }, 2 },
    { "graphics_mode", "Graphics", GOG_OPT_CHOICE, "2", { "Ultra", "Enhanced", "Classic" }, { "2", "1", "0" }, 3 },
    { "window_mode", "Window Mode", GOG_OPT_CHOICE, "fullscreen", { "Fullscreen", "1280x720", "1024x768", "800x600" }, { "fullscreen", "1280x720", "1024x768", "800x600" }, 4 },
    { "ui_scale_pct", "UI Scale", GOG_OPT_CHOICE, "100", { "100%", "125%", "150%" }, { "100", "125", "150" }, 3 },
    { "vsync", "Enable VSync", GOG_OPT_BOOL, "true", { NULL }, { NULL }, 0 },
    { "smart_ai", "Smart AI", GOG_OPT_BOOL, "false", { NULL }, { NULL }, 0 },
    { "bugfix_rules", "Bugfix Rules", GOG_OPT_BOOL, "true", { NULL }, { NULL }, 0 }
};
static bool resolve_data_dir(const char *cand, char *out, size_t cap)
{
    char dir[GOG_MAX_PATH], found[GOG_MAX_PATH];
    size_t i;
    for (i = 0; i < 2; ++i) {
        if (i == 0) { if (!gog_canonical_dir(cand, dir, sizeof dir)) continue; }
        else if (!gog_ci_find(cand, "app", found, sizeof found) ||
                 !gog_canonical_dir(found, dir, sizeof dir)) continue;
        if (gog_ci_find(dir, "alpha.txt", found, sizeof found) && gog_is_file(found))
            return gog_canonical_dir(dir, out, cap);
    }
    return false;
}
static const char *choice(const GogLauncherConfig *cfg, const char *key, const char *fallback,
                          const char *const *values, size_t count)
{
    const char *v = gog_cfg_get(cfg, key);
    size_t i;
    for (i = 0; v && i < count; ++i) if (!strcmp(v, values[i])) return values[i];
    return fallback;
}
static bool equal(const char *s, size_t len, const char *name)
{
    size_t i;
    if (strlen(name) != len) return false;
    for (i = 0; i < len; ++i) if (tolower((unsigned char)s[i]) != (unsigned char)name[i]) return false;
    return true;
}
static bool merge_settings(const char *path, const char *const *values)
{
    static const char *const keys[] = { "width", "height", "fullscreen", "vsync", "graphics_mode", "ui_scale_pct", "smart_ai", "bugfix_rules" };
    enum { INPUT_MAX = 65536, OUTPUT_MAX = 131072 };
    char *input = malloc(INPUT_MAX), *output = malloc(OUTPUT_MAX);
    size_t len = 0, used = 0, pos = 0, i;
    unsigned seen = 0, sections = 0;
    int section = 0;
    bool missing = false, ok = false;
    if (!input || !output) goto done;
    if (!gog_read_file_bounded(path, input, INPUT_MAX, &len, &missing) && !missing) goto done;
#define APPEND(p, n) do { size_t n_ = (n); if (n_ > OUTPUT_MAX - used) goto done; memcpy(output + used, (p), n_); used += n_; } while (0)
#define ADD_KEY(k) do { if (used && output[used - 1] != '\n') APPEND("\n", 1); APPEND(keys[k], strlen(keys[k])); APPEND("=", 1); APPEND(values[k], strlen(values[k])); APPEND("\n", 1); } while (0)
#define MISSING(s) do { for (i = (s) == 1 ? 0u : 6u; i < ((s) == 1 ? 6u : 8u); ++i) if (!(seen & (1u << i))) { ADD_KEY(i); seen |= 1u << i; } } while (0)
    while (pos < len) {
        size_t end = pos, a, b, eq;
        while (end < len && input[end] != '\n') ++end;
        a = pos; b = end;
        while (a < b && isspace((unsigned char)input[a])) ++a;
        while (b > a && isspace((unsigned char)input[b - 1])) --b;
        if (b > a && input[a] == '[' && input[b - 1] == ']') {
            if (section) MISSING(section);
            section = equal(input + a, b - a, "[video]") ? 1 : equal(input + a, b - a, "[game]") ? 2 : 0;
            if (section) sections |= 1u << section;
        } else if (section && a < b && input[a] != ';' && input[a] != '#') {
            eq = a; while (eq < b && input[eq] != '=') ++eq;
            if (eq < b) {
                size_t k = eq;
                while (k > a && isspace((unsigned char)input[k - 1])) --k;
                for (i = section == 1 ? 0u : 6u; i < (section == 1 ? 6u : 8u); ++i)
                    if (equal(input + a, k - a, keys[i])) break;
                if (i < (section == 1 ? 6u : 8u)) {
                    ADD_KEY(i); seen |= 1u << i; pos = end < len ? end + 1 : end; continue;
                }
            }
        }
        APPEND(input + pos, end - pos + (end < len));
        pos = end < len ? end + 1 : end;
    }
    if (section) MISSING(section);
    for (section = 1; section <= 2; ++section) if (!(sections & (1u << section))) {
        if (used && output[used - 1] != '\n') APPEND("\n", 1);
        if (section == 1) APPEND("[video]\n", 8); else APPEND("[game]\n", 7);
        MISSING(section);
    }
    ok = gog_write_file_atomic(path, output, used);
#undef MISSING
#undef ADD_KEY
#undef APPEND
done:
    free(input); free(output); return ok;
}
static bool write_native_config(const char *prefix, const char *data_dir, const char *secondary,
                                const GogLauncherConfig *cfg, char *err, size_t err_cap)
{
    static const char *const modes[] = { "fullscreen", "1280x720", "1024x768", "800x600" };
    static const char *const graphics[] = { "2", "1", "0" }, *const scales[] = { "100", "125", "150" };
    const char *mode = choice(cfg, "window_mode", "fullscreen", modes, 4);
    const char *values[8];
    char path[GOG_MAX_PATH];
    (void)data_dir; (void)secondary;
    values[0] = !strcmp(mode, "1280x720") ? "1280" : !strcmp(mode, "1024x768") ? "1024" : "800";
    values[1] = !strcmp(mode, "1280x720") ? "720" : !strcmp(mode, "1024x768") ? "768" : "600";
    values[2] = !strcmp(mode, "fullscreen") ? "true" : "false";
    values[3] = gog_cfg_get_bool(cfg, "vsync", true) ? "true" : "false";
    values[4] = choice(cfg, "graphics_mode", "2", graphics, 3);
    values[5] = choice(cfg, "ui_scale_pct", "100", scales, 3);
    values[6] = gog_cfg_get_bool(cfg, "smart_ai", false) ? "true" : "false";
    values[7] = gog_cfg_get_bool(cfg, "bugfix_rules", true) ? "true" : "false";
    if (!gog_path_join(path, sizeof path, prefix, "smacport.ini") || !merge_settings(path, values)) {
        if (err && err_cap) (void)snprintf(err, err_cap, "Could not write smacport.ini");
        return false;
    }
    return true;
}
static size_t build_launch_argv(const char *prefix, const char *engine, const char *data,
                                const char *secondary, const GogLauncherConfig *cfg,
                                char *buf, size_t cap, const char **out, size_t max)
{
    static const char *const rules[] = { "smac", "smax" };
    char settings[GOG_MAX_PATH];
    const char *args[7]; size_t i, used = 0;
    (void)secondary;
    if (!buf || !out || !engine || !data || max <= 7 || !gog_path_join(settings, sizeof settings, prefix, "smacport.ini")) return 0;
    args[0] = engine; args[1] = "--data-dir"; args[2] = data; args[3] = "--settings";
    args[4] = settings; args[5] = "--ruleset"; args[6] = choice(cfg, "ruleset", "smac", rules, 2);
    for (i = 0; i < 7; ++i) { size_t n = strlen(args[i]) + 1; if (n > cap - used) { out[0] = NULL; return 0; } memcpy(buf + used, args[i], n); out[i] = buf + used; used += n; }
    out[7] = NULL; return 7;
}
static const GogPortSpec g_smac_spec = {
    .port_id = "smacport", .display_name = "Alpha Centauri Native Port", .version = SMAC_SETUP_VERSION,
    .engine_exe_name = "smacport", .setup_exe_name = "smacport-setup-gui",
    .default_win_dir = "SMAC-Port", .default_unix_dir = "smacport",
    .website_url = "https://goodoldgames.dev/en/page/alpha-centauri", .repo_url = "https://github.com/kolim4801/smac-port",
    .disclaimer = "This clean-room port is licensed under GPL-3.0-or-later and includes no copyrighted game assets. It requires your own GOG Sid Meier's Alpha Centauri Planetary Pack. Not affiliated with Firaxis, EA, or GOG.com.",
    .source_label = "SMAC Game Folder / GOG .exe:", .source_hint = "Contains alpha.txt (and alphax.txt for Alien Crossfire)",
    .gog_ids = gog_ids, .folder_hints = folder_hints, .gog_exe_prefixes = exe_prefixes,
    .options = options, .option_count = sizeof options / sizeof options[0],
    .resolve_data_dir = resolve_data_dir, .write_native_config = write_native_config, .build_launch_argv = build_launch_argv
};
int main(int argc, char **argv) { return gogsetup_run_main(&g_smac_spec, argc, argv); }
