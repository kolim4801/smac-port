/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/replay.h"
#include "native_save_fixture.h"
#include "fmt/sav.h"
#include "fmt/scenario_txt.h"
#include "fmt/map.h"
#include "fmt/txt.h"
#include "rules/rules.h"
#include "sim/internal.h"
#include "ui/session.h"
#include "vfs/vfs.h"

#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #e); \
    exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
static struct smac_replay replay;
static smac_chassis chassis[] = {{.name="Frame", .speed=1, .preq_idx=SMAC_PREQ_NONE}};
static smac_weapon weapons[] = {{.name="Tool", .offense=1, .cost=1, .preq_idx=SMAC_PREQ_NONE}};
static smac_defense defenses[] = {{.name="Shield", .defense=1, .cost=1, .preq_idx=SMAC_PREQ_NONE}};
static smac_reactor reactors[] = {{.name="Core", .power=1, .preq_idx=SMAC_PREQ_NONE}};
static smac_faction factions[2];
static smac_rules rules = {
    .chassis=chassis, .chassis_count=COUNT(chassis),
    .weapons=weapons, .weapon_count=COUNT(weapons),
    .defenses=defenses, .defense_count=COUNT(defenses),
    .reactors=reactors, .reactor_count=COUNT(reactors),
    .factions=factions, .faction_count=COUNT(factions)
};

static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

/* Entirely synthetic v86 framing, two factions and three small settlements. */
static uint8_t *synthetic_sav(size_t *len)
{
    const size_t moff = SMAC_SAV_MAP_OFFSET_SMAC;
    const size_t map_len = SMAC_MAP_EMBEDDED_HEADER_BYTES + 32 * SMAC_MAP_TILE_BYTES + 8;
    const size_t rep = moff + map_len + SMAC_SAV_POST_MAP_FIXED_BYTES;
    const size_t proto = rep + 4 + SMAC_SAV_CONTINENT_COUNT * SMAC_SAV_CONTINENT_BYTES;
    const size_t veh = proto + SMAC_SAV_PROTOTYPE_BLOCK_BYTES;
    const size_t base = veh + SMAC_SAV_VEH_BYTES;
    const size_t tail = base + 4 * SMAC_SAV_BASE_BYTES_SMAC;
    const uint8_t magic[] = {0x54,0x45,0x52,0x52,0x41,0x4e,0,0x1a};
    *len = tail + SMAC_SAV_SCENARIO_PATH_BYTES + SMAC_SAV_TAIL_CORE_BYTES +
           SMAC_SAV_TAIL_FOOTER_BYTES;
    uint8_t *data = calloc(*len, 1);
    CHECK(data);
    memcpy(data, magic, sizeof magic);
    put32(data + 8, 86);
    put32(data + 60, SMAC_SAV_SCENARIO_PATH_FLAG);
    put32(data + 68, 1);
    put32(data + 72, 4);
    uint8_t *m = data + moff;
    put32(m, 8); put32(m + 4, 8);
    put32(m + 20, 32); put32(m + 24, 5);
    put32(m + 2596, 4); put32(m + 2600, 4); put32(m + 2604, 8);
    for (size_t i = 0; i < 32; ++i)
        m[SMAC_MAP_EMBEDDED_HEADER_BYTES + i * SMAC_MAP_TILE_BYTES] = 0x60;
    for (size_t i = 0; i < 2; ++i) {
        uint8_t *f = m - SMAC_SAV_MFACTION_BEFORE_MAP + i * SMAC_SAV_MFACTION_STRIDE;
        memcpy(f, "fac1", 5);
        memcpy(f + 24, "FAC1", 5);
        memcpy(f + 48, "Leader", 7);
        memcpy(f + 896, "Group", 6);
    }
    uint8_t *p = data + proto + 320 * SMAC_SAV_PROTOTYPE_BYTES;
    p[39] = 1; p[41] = 2; p[50] = p[51] = 0xff;
    uint8_t *v = data + veh;
    v[0] = 5; v[2] = 2; v[10] = 0x40; v[11] = 1; v[14] = 1;
    v[46] = v[47] = 0xff;
    for (size_t i = 0; i < 4; ++i) {
        uint8_t *b = data + base + i * SMAC_SAV_BASE_BYTES_SMAC;
        b[0] = (uint8_t)((i & 1u) ? 4 : 0);
        b[2] = (uint8_t)((i >= 2u) ? 4 : 0);
        b[4] = b[5] = (uint8_t)((i & 1u) ? 2 : 1); b[6] = 2;
        snprintf((char *)b + 19, SMAC_SAV_BASE_NAME_BYTES, "Site%zu", i);
        if (i < 2) put32(b + 52, SMAC_SAV_BASE_OBJECTIVE_FLAG);
    }
    memcpy(data + tail, "demo.sc", 8);
    memcpy(data + tail + SMAC_SAV_SCENARIO_PATH_BYTES, "scenarios/demo", 15);
    uint8_t *s = data + tail + 2 * SMAC_SAV_SCENARIO_PATH_BYTES;
    put32(s, 2); put32(s + 4, 2); put32(s + 16, 2140); put32(s + 20, 2180);
    return data;
}

static void synthetic_world(smac_world *w)
{
    size_t len;
    uint8_t *data = synthetic_sav(&len);
    smac_sav sav = {0};
    CHECK(!smac_sav_decode(data, len, SMAC_SAV_VARIANT_SMAC, &sav));
    CHECK(!smac_world_init_from_sav(w, &rules, &sav, 123, 2));
    smac_sav_free(&sav);
    free(data);
}

static void test_dialog_script_parse_and_format(void)
{
    const char text[] =
        "#INTRO\r\n#xs 420\r\n#caption Heading $TITLE0\r\n"
        "#button Continue\r\n#button Back\r\n## comment\r\n; comment\r\n"
        "#lowercase prose\r\nFirst^Second\r\n^^Third\n"
        "#OBJECTIVES\nGoal\n#SCENARIOWARNING\nWarning\n#SCENTIMELIMIT\nLimit\n"
        "#SCENTIMEWIN\nWin\n#SCENTIMELOSS\nLoss\n#SUDDENDEATH\nFinish\n"
        "#SUDDENDEATH0\nFinish again\n#;\n#IGNORED\nHidden\n";
    smac_dialog_script script = {0};
    CHECK(!smac_dialog_script_parse((const uint8_t *)text, sizeof text - 1, &script));
    CHECK(script.entry_count == SMAC_SCEN_MSG_COUNT);
    const smac_dialog_entry *e = smac_dialog_script_find(&script, "INTRO");
    CHECK(e && e->width_hint == 420 && e->button_count == 2);
    CHECK(!strcmp(e->caption, "Heading $TITLE0"));
    CHECK(!strcmp(e->buttons[0], "Continue") && !strcmp(e->buttons[1], "Back"));
    CHECK(!strcmp(e->body, "First\nSecond\n\nThird"));
    CHECK(!smac_dialog_script_find(&script, "IGNORED"));
    for (int i = 0; i < SMAC_SCEN_MSG_COUNT; ++i) {
        e = smac_dialog_script_find_scenario_msg(&script, (smac_scenario_msg_kind)i);
        CHECK(e && e->body_len);
        smac_replay_mix_mem(&replay, e->key, strlen(e->key));
        smac_replay_mix_mem(&replay, e->body, e->body_len);
    }
    smac_dialog_vars vars = {
        .title={"T0", "T1"}, .name={NULL, "N1", "N2"},
        .faction={NULL, NULL, "F2", "F3"}, .date={NULL,NULL,NULL,NULL,"D4"},
        .year={2140}, .num={-2,-1,0,1,2}
    };
    char out[256], tiny[3] = {'x','x','x'};
    CHECK(!smac_dialog_format_text(
        "$TITLE0 $TITLE1 $NAME1 $NAME2 $FACTION2 $FACTION3 $DATE4 $YEAR0 "
        "$NUM0 $NUM1 $NUM2 $NUM3 $NUM4 $FOO9 $NUM5", &vars, out, sizeof out));
    CHECK(!strcmp(out, "T0 T1 N1 N2 F2 F3 D4 2140 -2 -1 0 1 2 $FOO9 $NUM5"));
    smac_replay_mix_mem(&replay, out, strlen(out));
    CHECK(!smac_dialog_format_text("$TITLE0/$NUM0/$FOO9", NULL, out, sizeof out));
    CHECK(!strcmp(out, "/0/$FOO9"));
    CHECK(!smac_dialog_format_text("abcdef", NULL, tiny, sizeof tiny));
    CHECK(!strcmp(tiny, "ab") && tiny[2] == '\0');
    CHECK(smac_dialog_format_text("x", NULL, NULL, 1) == -1);
    smac_dialog_script saved = script;
    CHECK(smac_dialog_script_parse((const uint8_t *)text, sizeof text - 1, NULL) == -1);
    CHECK(smac_dialog_script_parse((const uint8_t *)"#A\nX\0Y", 7, &script) == -1);
    CHECK(!memcmp(&saved, &script, sizeof saved));
    CHECK(smac_dialog_script_parse((const uint8_t *)text,
          (size_t)SMAC_TXT_MAX_FILE_BYTES + 1, &script) == -1);
    CHECK(!memcmp(&saved, &script, sizeof saved));
    const char cutoff[] = "#INTRO\nVisible\n# ;\n#OBJECTIVES\nHidden\n";
    CHECK(!smac_dialog_script_parse((const uint8_t *)cutoff, sizeof cutoff - 1, &script));
    CHECK(script.entry_count == 1 && !smac_dialog_script_find(&script, "OBJECTIVES"));
    smac_dialog_script_free(&script);
}

static void mix_world(const smac_world *w)
{
    smac_replay_mix_u64(&replay, 1, smac_world_hash(w));
}

static void test_scenario_sav_import_and_objectives(void)
{
    smac_world w = {0};
    smac_sav sav = {0};
    size_t len;
    uint8_t *data = synthetic_sav(&len);
    CHECK(!smac_sav_decode(data, len, SMAC_SAV_VARIANT_SMAC, &sav));
    CHECK(sav.has_scenario_path == 1 && sav.year_current == 0);
    CHECK(!strcmp(sav.scenario_subpath, "scenarios/demo"));
    CHECK(sav.objective_victory_count == 2 && sav.objective_instant_count == 2);
    CHECK(sav.scenario_start_year == 2140 && sav.scenario_end_year == 2180);
    CHECK(sav.bases[0].is_objective == 1 && sav.bases[2].is_objective == 0 && sav.bases[3].is_objective == 0);
    CHECK(!smac_world_init_from_sav(&w, &rules, &sav, 123, 2));
    CHECK(w.year == 2141 && w.scenario.active == 1);
    CHECK(w.protos[320].active && w.protos[320].name[0]);
    CHECK(w.units[0].x == 4 && w.units[0].y == 2);
    smac_sim_recalc_base(&w, 0);
    CHECK(w.bases[0].state_flags & SMAC_BASE_FLAG_OBJECTIVE);
    CHECK(smac_world_faction_objectives(&w, 1) == 1);
    CHECK(smac_world_faction_objectives(&w, 2) == 1);
    smac_sim_transfer_base(&w, 1, 1);
    CHECK(w.bases[1].state_flags & SMAC_BASE_FLAG_OBJECTIVE);
    CHECK(smac_world_faction_objectives(&w, 1) == 2);
    CHECK(smac_world_faction_objectives(&w, 2) == 0);
    CHECK(smac_world_check_victory(&w) == 1 && w.victory_type == SMAC_VICTORY_SCENARIO);
    smac_score_report score;
    CHECK(!smac_world_compute_score(&w, 1, &score) && score.victory_bonus > 0);
    smac_ui_state ui = {0};
    smac_iso_assets assets = {0};
    uint32_t *fb = calloc(320 * 240, sizeof *fb);
    CHECK(fb);
    smac_ui_init(&ui, &w, NULL, 320, 240);
    ui.screen = SMAC_UI_SCREEN_ENDING;
    CHECK(!smac_ui_render(&ui, &w, &assets, fb, 320, 240));
    smac_ui_free(&ui);
    free(fb);
    mix_world(&w);
    for (unsigned mode = 0; mode < 4; ++mode) {
        synthetic_world(&w);
        w.scenario.objective_instant_count = SMAC_SCENARIO_OBJ_DISABLED;
        for (unsigned years = 1; years <= 20; ++years) {
            w.year = w.scenario.end_year - years;
            CHECK(smac_world_retirement_warning_years(&w) == (int32_t)years);
        }
        w.year = w.scenario.end_year - 21;
        CHECK(!smac_world_retirement_warning_years(&w));
        if (mode == 0) smac_sim_transfer_base(&w, 1, 1);
        if (mode >= 2) w.scenario.objective_victory_count = 0;
        if (mode == 2) smac_sim_transfer_base(&w, 1, 1);
        if (mode == 3) {
            CHECK(!smac_editor_set_base_objective(&w, w.bases[0].id, 0));
            CHECK(!smac_editor_set_base_objective(&w, w.bases[1].id, 0));
        }
        w.year = w.scenario.end_year;
        CHECK(!smac_world_retirement_warning_years(&w));
        smac_sim_advance_victory_round(&w);
        CHECK(smac_world_check_victory(&w) == 1);
        CHECK(w.victory_type == (mode == 1 ? SMAC_VICTORY_DEFEAT :
              mode == 3 ? SMAC_VICTORY_TIME : SMAC_VICTORY_SCENARIO));
        if (mode == 0 || mode == 2) CHECK(w.victory_faction == 1);
        mix_world(&w);
    }
    synthetic_world(&w);
    smac_scenario_state cfg = w.scenario;
    CHECK(!smac_editor_set_scenario_rules(&w, &cfg));
    CHECK(!smac_editor_set_base_objective(&w, w.bases[2].id, 1));
    CHECK(smac_world_faction_objectives(&w, 1) == 2);
    CHECK(!smac_editor_set_base_objective(&w, w.bases[2].id, 0));
    uint64_t before = smac_world_hash(&w);
    CHECK(smac_editor_set_scenario_rules(NULL, &cfg) == -1);
    CHECK(smac_editor_set_scenario_rules(&w, NULL) == -1);
    cfg.active = 2;
    CHECK(smac_editor_set_scenario_rules(&w, &cfg) == -1);
    cfg = w.scenario; cfg.end_year = cfg.start_year - 1;
    CHECK(smac_editor_set_scenario_rules(&w, &cfg) == -1);
    cfg = w.scenario; cfg.objective_victory_count = 10000;
    CHECK(smac_editor_set_scenario_rules(&w, &cfg) == -1);
    cfg = w.scenario; cfg.objective_instant_count = -1;
    CHECK(smac_editor_set_scenario_rules(&w, &cfg) == -1);
    CHECK(smac_editor_set_base_objective(NULL, 1, 1) == -1);
    CHECK(smac_editor_set_base_objective(&w, UINT32_MAX, 1) == -1);
    CHECK(smac_world_hash(&w) == before);
    mix_world(&w);
    smac_world_free(&w);
    smac_sav_free(&sav);
    free(data);
}

static void rewrite_checksum(uint8_t *data, size_t len)
{
    struct smac_replay hash;
    smac_replay_init(&hash);
    smac_replay_mix_mem(&hash, data, len - 8);
    uint64_t digest = smac_replay_digest(&hash);
    for (unsigned i = 0; i < 8; ++i) data[len - 8 + i] = (uint8_t)(digest >> (8u * i));
}

static void roundtrip(smac_world *w)
{
    uint8_t *data = NULL;
    size_t len = 0;
    uint64_t before = smac_world_hash(w);
    CHECK(!smac_world_save_native(w, &data, &len));
    CHECK(data[8] == 12);
    CHECK(!smac_world_load_native(data, len, w->rules, w));
    CHECK(smac_world_hash(w) == before);
    free(data);
}

static void reject_native(uint8_t *data, size_t len, smac_world *w)
{
    smac_world saved = *w;
    uint64_t before = smac_world_hash(w);
    rewrite_checksum(data, len);
    CHECK(smac_world_load_native(data, len, w->rules, w) == -1);
    CHECK(!memcmp(&saved, w, sizeof saved) && smac_world_hash(w) == before);
}

static void test_native_v10_and_v9_compat(void)
{
    _Static_assert(SMAC_SIM_NATIVE_VERSION == 12, "scenario save version");
    smac_world w = {0};
    smac_faction custom = {0};
    synthetic_world(&w);
    CHECK(!smac_faction_init_default(&custom, "CUSTOM1", "Custom Group", "Leader"));
    CHECK(!smac_editor_set_faction_rules(&w, 1, &custom));
    roundtrip(&w);
    mix_world(&w);
    uint8_t *data = NULL;
    size_t len = 0;
    CHECK(!smac_world_save_native(&w, &data, &len));
    const size_t active = len - 8 - 31;
    CHECK(data[active] == 1);
    uint8_t *bad = malloc(len + 1);
    CHECK(bad);
    for (unsigned mode = 0; mode < 6; ++mode) {
        memcpy(bad, data, len);
        size_t bad_len = len;
        switch (mode) {
        case 0: bad[active] = 2; break;
        case 1: --bad_len; break;
        case 2: put32(bad + active + 9, 2139); break;
        case 3: put32(bad + active + 13, 10000); break;
        case 4: put32(bad + active + 17, UINT32_MAX); break;
        default: bad[bad_len++] = 0; break;
        }
        reject_native(bad, bad_len, &w);
    }
    free(bad);
    free(data);
    /* Keep a recorded scenario victory while removing its scenario payload. */
    w.victory_type = SMAC_VICTORY_SCENARIO;
    w.victory_faction = 1; w.victory_winners_mask = 2; w.victory_turn = w.turn;
    CHECK(!smac_world_save_native(&w, &data, &len));
    bad = malloc(len);
    CHECK(bad);
    memcpy(bad, data, active);
    bad[active] = 0; bad[active + 1] = 0; bad[active + 2] = 0;
    reject_native(bad, active + 3 + 8, &w);
    free(bad); free(data);
    synthetic_world(&w);
    CHECK(!smac_editor_set_faction_rules(&w, 1, &custom));
    smac_scenario_state off = {0};
    CHECK(!smac_editor_set_scenario_rules(&w, &off));
    uint64_t before = smac_world_hash(&w);
    CHECK(!smac_world_save_native(&w, &data, &len));
    CHECK(data[len - 11] == 0 && data[len - 10] == 0 && data[len - 9] == 0);
    len = strip_v12_native_fields(data, len, &w) - 3;
    data[8] = 9;
    rewrite_checksum(data, len);
    CHECK(!smac_world_load_native(data, len, &rules, &w));
    CHECK(w.custom_factions[1] && smac_world_hash(&w) == before);
    CHECK((w.bases[0].state_flags & (SMAC_BASE_FLAG_OBJECTIVE | SMAC_BASE_FLAG_SOLD_FAC)) ==
          SMAC_BASE_FLAG_OBJECTIVE);
    mix_world(&w);
    free(data);
    smac_faction_free(&custom);
    smac_world_free(&w);
}

static void path_join(char *out, size_t cap, const char *dir, const char *name)
{
    int n = snprintf(out, cap, "%s/%s", dir, name);
    CHECK(n >= 0 && (size_t)n < cap);
}

static FILE *create_file(const char *dir, const char *name)
{
    char path[2048];
    path_join(path, sizeof path, dir, name);
    FILE *f = fopen(path, "wb");
    CHECK(f);
    return f;
}

static void write_bytes(const char *dir, const char *name, const void *data, size_t len)
{
    FILE *f = create_file(dir, name);
    CHECK(fwrite(data, 1, len, f) == len);
    CHECK(!fclose(f));
}

static void write_text(const char *dir, const char *name, const char *text)
{
    write_bytes(dir, name, text, strlen(text));
}

static void write_rules_fixture(const char *dir, unsigned first_rule)
{
    FILE *f = create_file(dir, "alpha.txt");
    CHECK(fprintf(f,
        "#RULES\n%u\nTechA\n#WORLDSIZE\n1\nSizeOne, 24, 48\n"
        "#TECHNOLOGY\nFirst Tech, TechA, 1, 2, 3, 4, None, None, 00000000\n"
        "Second Tech, TechB, 4, 3, 2, 1, TechA, None, 00000000\n"
        "#CHASSIS\nFrame,M1, Frame2,M1, Def1,M2, Def2,M1, 1, 0, 0, 0, 1, 1, None, Off1,M2, Off2,M1,\n"
        "#REACTORS\nPower, Pwr, 1, None\n#WEAPONS\nTool, Tl, 1, 0, 1, 0, None\n"
        "#DEFENSES\nShield, Sh, 1, 0, 1, None\n#ABILITIES\nOption, 1, TechA, , 0101, Option\n"
        "#UNITS\n1\nPrototype, Frame, Tool, Shield, 8, 1, 0, TechA, 0, 0000\n"
        "#FACILITIES\n", first_rule) >= 0);
    for (size_t i = 0; i < SMAC_RULES_BASE_FACILITY_SLOTS; ++i)
        CHECK(fprintf(f, "Building%zu, 4, 1, TechA, None, Description\n", i) >= 0);
    for (size_t i = 0; i < SMAC_RULES_BASE_PROJECT_SLOTS; ++i)
        CHECK(fprintf(f, "Project%zu, 20, 0, TechA, None, Description, 1, 2, 3, 4, 5,\n", i) >= 0);
    CHECK(fputs("#TERRAIN\n", f) >= 0);
    for (unsigned i = 0; i < 20; ++i)
        CHECK(fprintf(f, "Order%u, None, Sea%u, Disable, 4, Cmd, x, X\n", i, i) >= 0);
    CHECK(fputs("#RESOURCEINFO\n", f) >= 0);
    for (unsigned i = 0; i < 9; ++i)
        CHECK(fprintf(f, "Res%u, 2, 1, 1, 0\n", i) >= 0);
    CHECK(fputs("#WORLDBUILDER\n", f) >= 0);
    for (unsigned i = 0; i < 25; ++i) CHECK(fputs("10\n", f) >= 0);
    CHECK(fputs("3,6,12,18,24\n36\n#TIMECONTROLS\n", f) >= 0);
    for (unsigned i = 0; i < 6; ++i)
        CHECK(fprintf(f, "TC%u, 0, 1, 2, 3, 4, 5, 6,\n", i) >= 0);
    CHECK(fputs("#CITIZENS\n", f) >= 0);
    for (unsigned i = 0; i < 7; ++i)
        CHECK(fprintf(f, "Spec%u, Specs%u, TechA, None, 1, 1, 0, 0000000\n", i, i) >= 0);
    for (unsigned i = 0; i < 3; ++i)
        CHECK(fprintf(f, "Folk%u, Folks%u,\n", i, i) >= 0);
    CHECK(fputs(
        "#SOCIO\n"
        "ECONOMY, EFFIC, SUPPORT, TALENT, MORALE, POLICE, GROWTH, PLANET, PROBE, INDUSTRY, RESEARCH\n"
        "ECONOMY, EFFIC, SUPPORT, TALENT, MORALE, POLICE, GROWTH, PLANET, PROBE, INDUSTRY, RESEARCH\n"
        "Politics, Economics, Values, Future Society\n"
        "Frontier, None\nPolice State, None\nDemocracy, None\nFundamentalist, None\n"
        "Simple, None\nFree Market, TechA\nPlanned, None\nGreen, None\n"
        "Survival, None\nPower, None\nKnowledge, None\nWealth, None\n"
        "None, None\nCybernetic, None\nEudaimonic, None\nThought Control, None\n#DIFF\n", f) >= 0);
    for (unsigned i = 0; i < 6; ++i) CHECK(fprintf(f, "Level%u,\n", i) >= 0);
    for (unsigned i = 6; i < 14; ++i) CHECK(fprintf(f, "Adj%u\n", i) >= 0);
    CHECK(fputs("#PROPOSALS\nProposal, None, Description\n"
                "#NATURAL\nSiteOne, One\nSiteTwo, Two\n#FACTIONS\nfac1, FAC1\n", f) >= 0);
    CHECK(!fclose(f));
    f = create_file(dir, "fac1.txt");
    CHECK(fputs("#FAC1\nGroup, Member, Members, F, 1, Leader, F, 0, 0, 0, 0, 0\n"
                "TECH, TechA, TECH, 1\nEconomics, Green, PLANET\n"
                "Politics, Democratic, nil\nAdj1, Adj2,\nAide1, Aide2, Place\n", f) >= 0);
    for (size_t i = 6; i < SMAC_RULES_FACTION_SECTION_LINES; ++i)
        CHECK(fputs("Text\n", f) >= 0);
    CHECK(fputs("#BASES\nSiteOne\nSiteTwo\n#END\n", f) >= 0);
    CHECK(!fclose(f));
}

static void remove_tree(const char *path)
{
    struct stat st;
    CHECK(!lstat(path, &st));
    if (!S_ISDIR(st.st_mode)) {
        CHECK(!unlink(path));
        return;
    }
    DIR *dir = opendir(path);
    CHECK(dir);
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) { CHECK(!errno); break; }
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        char child[2048];
        path_join(child, sizeof child, path, entry->d_name);
        remove_tree(child);
    }
    CHECK(!closedir(dir));
    CHECK(!rmdir(path));
}

static void test_vfs_overlay_session(void)
{
    const char *scratch = getenv("TMPDIR");
    if (!scratch || !*scratch || access(scratch, W_OK) != 0 ||
        !strcmp(scratch, "/tmp") || !strncmp(scratch, "/tmp/", 5))
        scratch = access("/srv/storage/tmp", W_OK) == 0 ? "/srv/storage/tmp" : ".";
    char root[2048], bundles[2048], overlay[2048];
    path_join(root, sizeof root, scratch, "smac-scenarios-XXXXXX");
    CHECK(mkdtemp(root));
    path_join(bundles, sizeof bundles, root, "scenarios");
    CHECK(!mkdir(bundles, 0700));
    path_join(overlay, sizeof overlay, bundles, "demo");
    CHECK(!mkdir(overlay, 0700));
    write_rules_fixture(root, 3);
    write_rules_fixture(overlay, 5);
    write_text(root, "scenario.txt", "#INTRO\n#caption Base heading\nBase introduction\n#OBJECTIVES\nBase goal\n");
    write_text(root, "tutor.txt", "#LESSON\nBase lesson\n");
    write_text(overlay, "scenario.txt", "#INTRO\n#caption Bundle $TITLE0\nBundle introduction\n#OBJECTIVES\nBundle goal $NUM0\n");
    write_text(overlay, "tutor.txt", "#LESSON\nBundle lesson\n");
    size_t len;
    uint8_t *data = synthetic_sav(&len);
    write_bytes(overlay, "demo.sc", data, len);
    free(data);
    smac_world w = {0};
    smac_map map = {0};
    synthetic_world(&w);
    CHECK(!smac_world_export_map(&w, 0, 123, &map));
    CHECK(!smac_map_encode(&map, &data, &len));
    write_bytes(root, "demo.mp", data, len);
    free(data);
    smac_map_free(&map);
    smac_world_free(&w);
    smac_session s = {0};
    smac_session_cfg cfg = {.data_dir=root, .map_rel="demo.mp", .human_mask=2,
                            .has_seed=1, .seed=123, .vw=320, .vh=240};
    CHECK(!smac_session_open(&s, &cfg, NULL));
    uint64_t base_fp = smac_rules_fingerprint(&s.rules);
    CHECK(s.world.rules_fingerprint == base_fp && !s.world.scenario.active);
    CHECK(s.rules.rules[0].values[0] == 3);
    CHECK(!strcmp(smac_dialog_script_find(&s.scenario_script, "INTRO")->caption, "Base heading"));
    CHECK(!strcmp(smac_dialog_script_find(&s.tutor_script, "LESSON")->body, "Base lesson"));
    CHECK(!smac_session_render(&s));
    mix_world(&s.world);
    smac_session_close(&s);
    cfg.map_rel = NULL; cfg.scenario_rel = "scenarios/demo/demo.sc";
    CHECK(!smac_session_open(&s, &cfg, NULL));
    uint64_t bundle_fp = smac_rules_fingerprint(&s.rules);
    CHECK(bundle_fp != base_fp && s.world.rules_fingerprint == bundle_fp);
    CHECK(s.rules.rules[0].values[0] == 5);
    CHECK(s.world.scenario.active == 1 && !strcmp(s.ui.status_msg, "Bundle Leader"));
    char out[256];
    CHECK(!smac_session_format_scenario_msg(&s, SMAC_SCEN_MSG_OBJECTIVES, 1, out, sizeof out));
    CHECK(strstr(out, "Bundle goal") && !strstr(out, "Base goal"));
    CHECK(!strcmp(smac_dialog_script_find(&s.tutor_script, "LESSON")->body, "Bundle lesson"));
    CHECK(!smac_session_render(&s));
    mix_world(&s.world);
    smac_session_close(&s);
    cfg.map_rel = "demo.mp"; cfg.scenario_rel = NULL; cfg.overlay_dir = overlay;
    CHECK(!smac_session_open(&s, &cfg, NULL));
    CHECK(s.world.rules_fingerprint == bundle_fp && !s.world.scenario.active);
    CHECK(!strcmp(smac_dialog_script_find(&s.tutor_script, "LESSON")->body, "Bundle lesson"));
    CHECK(!smac_session_render(&s));
    mix_world(&s.world);
    smac_session_close(&s);
    char absent[2048];
    path_join(absent, sizeof absent, root, "absent");
    cfg.overlay_dir = absent;
    CHECK(smac_session_open(&s, &cfg, NULL) != 0);
    cfg.overlay_dir = NULL; cfg.map_rel = NULL; cfg.scenario_rel = "../demo.sc";
    CHECK(smac_session_open(&s, &cfg, NULL) != 0);
    smac_session_close(&s);
    remove_tree(root);
}

static unsigned char lower_ascii(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + ('a' - 'A')) : c;
}

static uint64_t path_hash(const char *path)
{
    uint64_t h = UINT64_C(14695981039346656037);
    while (*path) {
        h ^= lower_ascii((unsigned char)*path++);
        h *= UINT64_C(1099511628211);
    }
    return h;
}

static const char *find_hash(const smac_vfs *vfs, uint64_t hash)
{
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        if (path_hash(path) == hash) return path;
    }
    CHECK(0);
    return NULL;
}

static int suffix(const char *path, const char *ext)
{
    size_t n = strlen(path), m = strlen(ext);
    if (n < m) return 0;
    for (size_t i = 0; i < m; ++i)
        if (lower_ascii((unsigned char)path[n - m + i]) != (unsigned char)ext[i]) return 0;
    return 1;
}

static uint8_t *read_vfs(const smac_vfs *vfs, const char *path, size_t *len)
{
    uint8_t *data = NULL;
    CHECK(!smac_vfs_read_file(vfs, path, SMAC_SAV_MAX_FILE_BYTES, &data, len));
    return data;
}

static void read_script(const smac_vfs *vfs, const char *path, smac_dialog_script *script)
{
    size_t len;
    uint8_t *data = read_vfs(vfs, path, &len);
    CHECK(!smac_dialog_script_parse(data, len, script));
    free(data);
}

static void check_messages(const smac_dialog_script *script, int require_sudden_death)
{
    int limit = require_sudden_death ? SMAC_SCEN_MSG_COUNT : SMAC_SCEN_MSG_SUDDEN_DEATH;
    for (int i = 0; i < limit; ++i)
        CHECK(smac_dialog_script_find_scenario_msg(script, (smac_scenario_msg_kind)i));
    char out[16384];
    smac_dialog_vars vars = {.title={"T"}, .num={1,2,3,4,5}};
    const smac_dialog_entry *intro = smac_dialog_script_find_scenario_msg(script, SMAC_SCEN_MSG_INTRO);
    const smac_dialog_entry *goal = smac_dialog_script_find_scenario_msg(script, SMAC_SCEN_MSG_OBJECTIVES);
    const char *intro_txt = intro->body ? intro->body : intro->caption;
    const char *goal_txt = goal->body ? goal->body : goal->caption;
    CHECK(!smac_dialog_format_text(intro_txt, &vars, out, sizeof out));
    CHECK(!smac_dialog_format_text(goal_txt, &vars, out, sizeof out));
}

static void bundle_file(char *out, size_t cap, const char *path, const char *name)
{
    const char *slash = strrchr(path, '/');
    size_t n = slash ? (size_t)(slash - path + 1) : 0;
    CHECK(n < cap && strlen(name) < cap - n);
    memcpy(out, path, n);
    memcpy(out + n, name, strlen(name) + 1);
}

/* This opt-in corpus never contributes to the synthetic replay stream. */
static void test_owner_scenarios_and_maps(void)
{
    const char *dir = getenv("SMAC_OWNER_DIR");
    if (!dir || !*dir) return;
    smac_vfs *base_vfs = smac_vfs_open(dir, NULL);
    CHECK(base_vfs);
    smac_rules base_rules = {0}, exp_rules = {0};
    smac_dialog_script scenario_script = {0}, tutor_script = {0};
    CHECK(!smac_rules_load(base_vfs, find_hash(base_vfs, UINT64_C(0xe1161c9015027a4d)), &base_rules));
    CHECK(!smac_rules_load(base_vfs, find_hash(base_vfs, UINT64_C(0x1685918632c7e40f)), &exp_rules));
    CHECK(!smac_rules_validate(&base_rules) && !smac_rules_validate(&exp_rules));
    uint64_t base_fp = smac_rules_fingerprint(&base_rules);
    read_script(base_vfs, find_hash(base_vfs, UINT64_C(0x5a57351ae2adf789)), &scenario_script);
    read_script(base_vfs, find_hash(base_vfs, UINT64_C(0x3cd9940f432a2d79)), &tutor_script);
    check_messages(&scenario_script, 1);
    CHECK(tutor_script.entry_count >= 100);
    size_t sc_count = 0, mp_count = 0, alpha_override_count = 0, full_script_count = 0;
    size_t tutor_override_count = 0, obj_scenario_count = 0, tested_obj_completion = 0;
    const char *override_path = NULL, *objective_path = NULL, *map_path = NULL;
    for (size_t i = 0; i < smac_vfs_count(base_vfs); ++i) {
        const char *path = smac_vfs_entry_path(base_vfs, i);
        if (!suffix(path, ".sc")) continue;
        ++sc_count;
        char local[2048];
        smac_rules local_rules = {0};
        const smac_rules *r = &base_rules;
        bundle_file(local, sizeof local, path, "alpha.txt");
        if (smac_vfs_exists(base_vfs, local)) {
            CHECK(!smac_rules_load(base_vfs, local, &local_rules));
            CHECK(!smac_rules_validate(&local_rules));
            CHECK(smac_rules_fingerprint(&local_rules) != base_fp);
            r = &local_rules;
            ++alpha_override_count;
            if (!override_path) override_path = path;
        }
        size_t len;
        uint8_t *data = read_vfs(base_vfs, path, &len);
        smac_sav sav = {0};
        smac_world w = {0};
        CHECK(!smac_sav_decode(data, len, SMAC_SAV_VARIANT_SMAC, &sav));
        CHECK(!smac_world_init_from_sav(&w, r, &sav, 123, 0));
        CHECK(w.scenario.active == 1);
        free(data);
        smac_sav_free(&sav);
        roundtrip(&w);
        CHECK(!smac_world_end_turn(&w));
        CHECK(!smac_world_end_turn(&w));
        bundle_file(local, sizeof local, path, "scenario.txt");
        if (smac_vfs_exists(base_vfs, local)) {
            smac_dialog_script script = {0};
            int need_sd = w.scenario.objective_instant_count > 0 &&
                          w.scenario.objective_instant_count < SMAC_SCENARIO_OBJ_DISABLED;
            read_script(base_vfs, local, &script);
            check_messages(&script, need_sd);
            if (smac_dialog_script_find_scenario_msg(&script, SMAC_SCEN_MSG_SUDDEN_DEATH) &&
                smac_dialog_script_find_scenario_msg(&script, SMAC_SCEN_MSG_SUDDEN_DEATH_ALT))
                ++full_script_count;
            smac_dialog_script_free(&script);
        }
        bundle_file(local, sizeof local, path, "tutor.txt");
        if (smac_vfs_exists(base_vfs, local)) {
            smac_dialog_script script = {0};
            read_script(base_vfs, local, &script);
            CHECK(script.entry_count >= 100);
            ++tutor_override_count;
            smac_dialog_script_free(&script);
        }
        size_t objectives = 0;
        for (size_t b = 0; b < w.base_count; ++b)
            if (w.bases[b].alive && (w.bases[b].state_flags & SMAC_BASE_FLAG_OBJECTIVE)) ++objectives;
        if (objectives) {
            ++obj_scenario_count;
            if (!objective_path) objective_path = path;
        }
        if (!tested_obj_completion && !w.victory_type && w.scenario.objective_instant_count > 0 &&
            w.scenario.objective_instant_count < SMAC_SCENARIO_OBJ_DISABLED &&
            objectives >= (size_t)w.scenario.objective_instant_count) {
            uint8_t fac = w.active_faction;
            for (size_t b = 0; b < w.base_count; ++b)
                if (w.bases[b].alive && (w.bases[b].state_flags & SMAC_BASE_FLAG_OBJECTIVE) &&
                    w.bases[b].faction_id != fac)
                    smac_sim_transfer_base(&w, b, fac);
            CHECK(smac_world_check_victory(&w) == 1 && w.victory_type == SMAC_VICTORY_SCENARIO);
            ++tested_obj_completion;
        }
        smac_world_free(&w);
        smac_rules_free(&local_rules);
    }
    for (size_t i = 0; i < smac_vfs_count(base_vfs); ++i) {
        const char *path = smac_vfs_entry_path(base_vfs, i);
        if (!suffix(path, ".mp")) continue;
        ++mp_count;
        if (!map_path) map_path = path;
        size_t len;
        uint8_t *data = read_vfs(base_vfs, path, &len);
        smac_map map = {0};
        smac_world w = {0};
        CHECK(!smac_map_decode(data, len, &map));
        CHECK(!smac_world_init_from_map(&w, &base_rules, &map, 123, 2));
        roundtrip(&w);
        CHECK(!smac_world_end_turn(&w));
        free(data);
        smac_map_free(&map);
        smac_world_free(&w);
    }
    CHECK(sc_count >= 16 && mp_count >= 4);
    CHECK(alpha_override_count >= 1 && tutor_override_count >= 1 && full_script_count >= 11);
    CHECK(obj_scenario_count >= 4 && tested_obj_completion >= 1);
    const char *paths[] = {override_path, objective_path, map_path};
    for (size_t i = 0; i < COUNT(paths); ++i) {
        CHECK(paths[i]);
        smac_session s = {0};
        smac_session_cfg cfg = {.data_dir=dir, .has_seed=1, .seed=123, .vw=800, .vh=600};
        if (i == 2) cfg.map_rel = paths[i];
        else cfg.scenario_rel = paths[i];
        CHECK(!smac_session_open(&s, &cfg, NULL));
        if (i == 0) CHECK(s.world.rules_fingerprint != base_fp);
        if (i == 1) {
            size_t objectives = 0;
            for (size_t b = 0; b < s.world.base_count; ++b)
                if (s.world.bases[b].state_flags & SMAC_BASE_FLAG_OBJECTIVE) ++objectives;
            CHECK(objectives > 0);
        }
        CHECK(!smac_session_render(&s));
        smac_session_close(&s);
    }
    smac_dialog_script_free(&scenario_script);
    smac_dialog_script_free(&tutor_script);
    smac_rules_free(&base_rules);
    smac_rules_free(&exp_rules);
    smac_vfs_close(base_vfs);
}

int main(void)
{
    CHECK(!smac_faction_init_default(&factions[0], "FAC1", "Group One", "Leader"));
    CHECK(!smac_faction_init_default(&factions[1], "FAC2", "Group Two", "Leader"));
    smac_replay_init(&replay);
    test_dialog_script_parse_and_format();
    test_scenario_sav_import_and_objectives();
    test_native_v10_and_v9_compat();
    test_vfs_overlay_session();
    test_owner_scenarios_and_maps();
    for (size_t i = 0; i < COUNT(factions); ++i) smac_faction_free(&factions[i]);
    printf("L4_SCENARIO_DIGEST=%016" PRIx64 "\n", smac_replay_digest(&replay));
    return 0;
}
