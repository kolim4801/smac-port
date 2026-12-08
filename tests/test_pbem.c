/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "net/pbem.h"
#include "sim/world.h"
#include "sim/internal.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef SMAC_TEST_SCRATCH_DIR
#define SMAC_TEST_SCRATCH_DIR "."
#endif

#define CHECK(e) do { if (!(e)) { fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #e); exit(EXIT_FAILURE); } } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

_Static_assert(SMAC_PBEM_HEADER_BYTES == 192, "PBEM header must be 192 bytes");

static smac_rule_row rows[70] = {
    [0]={1,{1},{3}}, [1]={1,{1},{2}}, [2]={2,{3,2},{3,2}}, [5]={1,{1},{100}}, [6]={1,{1},{2}}, [7]={1,{1},{10}}, [12]={1,{1},{4}}, [13]={1,{1},{8}}, [17]={2,{1,1},{3,2}}, [21]={1,{1},{25}}, [59]={1,{1},{1}}, [61]={1,{1},{1}}, [69]={1,{1},{1}}
};
static smac_resource_info resources[9] = {
    [0]={"Water",1,0,0,0}, [1]={"Center",3,2,3,0}, [2]={"Flat",1,1,1,0}, [3]={"Moist",2,1,1,0}
};
static smac_chassis chassis[] = {
    {.name="Foot",.speed=1,.triad=0,.preq_idx=SMAC_PREQ_NONE},
    {.name="Speeder",.speed=2,.triad=0,.preq_idx=SMAC_PREQ_NONE},
    {.name="Hull",.speed=2,.triad=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Jet",.speed=4,.triad=2,.range=2,.preq_idx=SMAC_PREQ_NONE}
};
static smac_reactor reactors[] = {
    {.name="Fission",.power=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Fusion",.power=2,.preq_idx=5}
};
static smac_weapon weapons[] = {
    {.name="Tool",.preq_idx=SMAC_PREQ_NONE},
    {.name="Hand",.offense=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Laser",.offense=2,.preq_idx=SMAC_PREQ_NONE},
    {.name="Particle",.offense=4,.preq_idx=5},
    {.name="Probe Team",.mode=11,.preq_idx=SMAC_PREQ_NONE},
    {.name="Transport",.mode=7,.preq_idx=SMAC_PREQ_NONE}
};
static smac_defense defenses[] = {
    {.name="Scout",.defense=1,.preq_idx=SMAC_PREQ_NONE},
    {.name="Synth",.defense=3,.preq_idx=6}
};
static smac_unit_proto units[7] = {
    {.name="Settler", .chassis_name="Foot", .weapon_name="Tool", .defense_name="Scout", .plan=8, .cost=4, .preq_idx=SMAC_PREQ_NONE},
    {.name="Former", .chassis_name="Foot", .weapon_name="Tool", .defense_name="Scout", .plan=9, .cost=2, .preq_idx=SMAC_PREQ_NONE},
    {.name="Scout", .chassis_name="Foot", .weapon_name="Hand", .defense_name="Scout", .plan=0, .cost=2, .preq_idx=SMAC_PREQ_NONE},
    {.name="Rover", .chassis_name="Speeder", .weapon_name="Laser", .defense_name="Scout", .plan=0, .cost=3, .preq_idx=SMAC_PREQ_NONE},
    {.name="Probe", .chassis_name="Speeder", .weapon_name="Probe Team", .defense_name="Scout", .plan=11, .cost=3, .preq_idx=SMAC_PREQ_NONE},
    {.name="Transport", .chassis_name="Hull", .weapon_name="Transport", .defense_name="Scout", .plan=7, .carry=2, .cost=3, .preq_idx=SMAC_PREQ_NONE},
    {.name="Jet", .chassis_name="Jet", .weapon_name="Laser", .defense_name="Scout", .plan=4, .cost=4, .preq_idx=SMAC_PREQ_NONE}
};
static smac_facility facilities[8] = {
    {.name="Headquarters", .cost=50, .preq_idx=SMAC_PREQ_NONE},
    {.name="Recreation Commons", .cost=40, .preq_idx=SMAC_PREQ_NONE},
    {.name="Recycling Tanks", .cost=40, .preq_idx=SMAC_PREQ_NONE},
    {.name="Perimeter Defense", .cost=50, .preq_idx=SMAC_PREQ_NONE},
    {.name="Network Node", .cost=50, .preq_idx=SMAC_PREQ_NONE},
    {.name="Children's Creche", .cost=40, .preq_idx=SMAC_PREQ_NONE},
    {.name="Stockpile Energy", .cost=0, .preq_idx=SMAC_PREQ_NONE},
    {.name="Telepathic Matrix", .is_project=1, .cost=100, .preq_idx=SMAC_PREQ_NONE}
};
static smac_citizen citizens[2] = {
    {.singular="Worker", .is_specialist=0, .preq_idx=SMAC_PREQ_NONE, .obsolete_idx=-1},
    {.singular="Doctor", .is_specialist=1, .psych=2, .preq_idx=SMAC_PREQ_NONE, .obsolete_idx=-1}
};
static smac_terrain_order terrain[12] = {
    [0]={"Farm", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [2]={"Mine", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [3]={"Solar Collector", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [4]={"Forest", .turns=2, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_NONE},
    [5]={"Road", .turns=1, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_DISABLE},
    [6]={"Sensor", .turns=1, .preq_idx=SMAC_PREQ_NONE, .sea_preq_idx=SMAC_PREQ_DISABLE}
};
static smac_tech techs[7] = {
    [0] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE}, [1] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE},
    [2] = {.flags=0x10, .preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE}, [3] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE},
    [4] = {.preq1_idx=SMAC_PREQ_NONE, .preq2_idx=SMAC_PREQ_NONE}, [5] = {.preq1_idx=0, .preq2_idx=SMAC_PREQ_NONE}, [6] = {.preq1_idx=2, .preq2_idx=SMAC_PREQ_NONE}
};
static smac_faction factions[7] = {
    {.file_stem = "FAC1", .ai = {1, 1, 0, 0, 0}, .favored = {.category = "Politics", .model = "Police State"},
     .aversion = {.category = "Politics", .model = "Democratic"}},
    {.file_stem = "FAC2", .ai = {-1, 0, 1, 0, 0}, .favored = {.category = "Politics", .model = "Democratic"}},
    {.file_stem = "FAC3", .ai = {0, 0, 0, 1, 1}},
    {.file_stem = "FAC4", .ai = {0, 1, 1, 1, 1}}, {.file_stem = "FAC5", .ai = {0, 1, 1, 1, 1}},
    {.file_stem = "FAC6", .ai = {0, 1, 1, 1, 1}}, {.file_stem = "FAC7", .ai = {0, 1, 1, 1, 1}}
};
static smac_rules rules;
static smac_socio_model models[SMAC_RULES_SOCIO_MODELS];

static smac_map make_map(void) {
    static smac_map_tile tiles[48*48/2];
    for(size_t i=0; i<48*48/2; ++i) tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    return (smac_map){.axis_x=48, .axis_y=48, .tiles=tiles, .tile_count=48*48/2};
}

static void place(smac_world *w, size_t index, int16_t x, int16_t y) {
    int16_t old_x = w->units[index].x, old_y = w->units[index].y;
    w->units[index].x = x; w->units[index].y = y;
    smac_sim_refresh_unit_tile_flag(w, old_x, old_y);
    smac_sim_refresh_unit_tile_flag(w, x, y);
}

static void setup(smac_world *w, uint64_t seed) {
    smac_world_free(w); *w = (smac_world){0};
    for (size_t i = 0; i < COUNT(models); ++i) {
        models[i].category_idx = (int32_t)(i / 4);
        models[i].slot_idx = (int32_t)(i % 4);
        models[i].preq_idx = (i == 1 || i == 2) ? 4 : SMAC_PREQ_NONE;
    }
    for (size_t i = 0; i < COUNT(terrain); ++i)
        if (!terrain[i].name[0])
            terrain[i].preq_idx = terrain[i].sea_preq_idx = SMAC_PREQ_DISABLE;

    rules = (smac_rules){
        .rules = rows, .rule_count = COUNT(rows),
        .resources = resources, .resource_count = COUNT(resources),
        .chassis = chassis, .chassis_count = COUNT(chassis),
        .reactors = reactors, .reactor_count = COUNT(reactors),
        .weapons = weapons, .weapon_count = COUNT(weapons),
        .defenses = defenses, .defense_count = COUNT(defenses),
        .units = units, .unit_count = COUNT(units),
        .facilities = facilities, .facility_count = COUNT(facilities),
        .citizens = citizens, .citizen_count = COUNT(citizens),
        .terrain = terrain, .terrain_count = COUNT(terrain),
        .factions = factions, .faction_count = COUNT(factions),
        .techs = techs, .tech_count = COUNT(techs),
        .socio_models = models, .socio_model_count = COUNT(models)
    };
    smac_map map = make_map();
    CHECK(smac_world_init_from_map(w, &rules, &map, seed, 0) == 0);
    for (size_t i = 0; i < w->unit_count; ++i) {
        uint8_t f = w->units[i].faction_id;
        place(w, i, (int16_t)(4 + (f - 1) % 4 * 10), (int16_t)(4 + (f - 1) / 4 * 24));
    }
}

static void test_pbem_plain_roundtrip(void) {
    smac_world w = {0};
    setup(&w, 77);

    uint8_t *buf = NULL;
    size_t len = 0;
    CHECK(smac_pbem_export(&w, 2, "Deirdre", NULL, &buf, &len) == 0);
    CHECK(len > SMAC_PBEM_HEADER_BYTES);

    smac_pbem_header hdr = {0};
    CHECK(smac_pbem_peek(buf, len, &hdr) == 0);
    CHECK(hdr.version == SMAC_PBEM_VERSION);
    CHECK(hdr.turn == w.turn);
    CHECK(hdr.year == w.year);
    CHECK(hdr.from_faction == w.active_faction);
    CHECK(hdr.to_faction == 2);
    CHECK(strcmp(hdr.next_player_name, "Deirdre") == 0);
    CHECK((hdr.flags & SMAC_PBEM_FLAG_PASSPHRASE) == 0);
    CHECK(hdr.world_hash == smac_world_hash(&w));

    smac_world w2 = {0};
    smac_pbem_header hdr2 = {0};
    CHECK(smac_pbem_import(buf, len, NULL, &rules, &w2, &hdr2) == 0);
    CHECK(smac_world_hash(&w2) == smac_world_hash(&w));

    free(buf);
    smac_world_free(&w2);
    smac_world_free(&w);
}

static void test_pbem_passphrase_and_tamper(void) {
    smac_world w = {0};
    setup(&w, 77);

    uint8_t *buf = NULL;
    size_t len = 0;
    CHECK(smac_pbem_export(&w, 2, "Deirdre", "ChironPass1!", &buf, &len) == 0);
    CHECK(len > SMAC_PBEM_HEADER_BYTES);

    smac_pbem_header hdr = {0};
    CHECK(smac_pbem_peek(buf, len, &hdr) == 0);
    CHECK((hdr.flags & SMAC_PBEM_FLAG_PASSPHRASE) != 0);

    smac_world w2 = {0};
    CHECK(smac_pbem_import(buf, len, NULL, &rules, &w2, NULL) < 0);
    CHECK(smac_pbem_import(buf, len, "WrongPass", &rules, &w2, NULL) < 0);
    CHECK(smac_pbem_import(buf, len, "ChironPass1!", &rules, &w2, NULL) == 0 && smac_world_hash(&w2) == smac_world_hash(&w));
    smac_world_free(&w2);

    /* Flip 1 bit in payload */
    buf[SMAC_PBEM_HEADER_BYTES + 8] ^= 1;
    CHECK(smac_pbem_import(buf, len, "ChironPass1!", &rules, &w2, NULL) < 0);
    buf[SMAC_PBEM_HEADER_BYTES + 8] ^= 1;

    /* Flip byte 148 (world_hash field in header) */
    buf[148] ^= 1;
    CHECK(smac_pbem_import(buf, len, "ChironPass1!", &rules, &w2, NULL) < 0);
    buf[148] ^= 1;

    free(buf);
    smac_world_free(&w);
}

static void test_pbem_file_roundtrip(void) {
    smac_world w = {0};
    setup(&w, 77);

    uint8_t *buf = NULL;
    size_t len = 0;
    CHECK(smac_pbem_export(&w, 2, "Deirdre", NULL, &buf, &len) == 0);

    char path[640];
    snprintf(path, sizeof path, "%s/test_turn.smacpbem", SMAC_TEST_SCRATCH_DIR);

    CHECK(smac_pbem_save_file(path, buf, len) == 0);

    uint8_t *loaded_buf = NULL;
    size_t loaded_len = 0;
    CHECK(smac_pbem_load_file(path, &loaded_buf, &loaded_len) == 0);
    CHECK(loaded_len == len);
    CHECK(memcmp(buf, loaded_buf, len) == 0);

    smac_world w2 = {0};
    CHECK(smac_pbem_import(loaded_buf, loaded_len, NULL, &rules, &w2, NULL) == 0);
    CHECK(smac_world_hash(&w2) == smac_world_hash(&w));
    remove(path);

    free(buf);
    free(loaded_buf);
    smac_world_free(&w2);
    smac_world_free(&w);
}

static void test_pbem_guards_and_fallback(void) {
    smac_world w = {0};
    setup(&w, 77);

    uint8_t *dummy_buf = (uint8_t *)(uintptr_t)0x1234;
    size_t dummy_len = 999;

    /* NULL pointer guards for smac_pbem_export */
    CHECK(smac_pbem_export(NULL, 0, NULL, NULL, &dummy_buf, &dummy_len) != 0);
    CHECK(smac_pbem_export(&w, 0, NULL, NULL, NULL, &dummy_len) != 0);
    CHECK(smac_pbem_export(&w, 0, NULL, NULL, &dummy_buf, NULL) != 0);

    char missing_path[640];
    snprintf(missing_path, sizeof missing_path, "%s/no_such_file_12345.smacpbem", SMAC_TEST_SCRATCH_DIR);

    /* NULL pointer guards for smac_pbem_load_file */
    CHECK(smac_pbem_load_file(NULL, &dummy_buf, &dummy_len) != 0);
    CHECK(smac_pbem_load_file(missing_path, NULL, &dummy_len) != 0);
    CHECK(smac_pbem_load_file(missing_path, &dummy_buf, NULL) != 0);

    /* Verify smac_pbem_load_file sets *out_buf = NULL and *out_len = 0 on missing path */
    uint8_t *buf = (uint8_t *)(uintptr_t)0x1234;
    size_t len = 999;
    CHECK(smac_pbem_load_file(missing_path, &buf, &len) != 0);
    CHECK(buf == NULL);
    CHECK(len == 0);

    /* Verify smac_pbem_load_file sets *out_buf = NULL and *out_len = 0 on truncated/tiny temp file */
    char tiny_path[640];
    snprintf(tiny_path, sizeof tiny_path, "%s/test_tiny.smacpbem", SMAC_TEST_SCRATCH_DIR);
    FILE *f = fopen(tiny_path, "wb");
    CHECK(f != NULL);
    const char tiny_data[] = "tiny";
    CHECK(fwrite(tiny_data, 1, sizeof(tiny_data), f) == sizeof(tiny_data));
    fclose(f);

    buf = (uint8_t *)(uintptr_t)0x1234;
    len = 999;
    CHECK(smac_pbem_load_file(tiny_path, &buf, &len) != 0);
    CHECK(buf == NULL);
    CHECK(len == 0);
    unlink(tiny_path);

    /* Leader name empty fallback to "Commander" */
    w.factions[0].leader_name[0] = '\0';
    buf = NULL;
    len = 0;
    CHECK(smac_pbem_export(&w, 0, NULL, NULL, &buf, &len) == 0);
    smac_pbem_header hdr = {0};
    CHECK(smac_pbem_peek(buf, len, &hdr) == 0);
    CHECK(strcmp(hdr.next_player_name, "Commander") == 0);

    free(buf);
    smac_world_free(&w);
}

int main(void) {
    test_pbem_plain_roundtrip();
    test_pbem_passphrase_and_tamper();
    test_pbem_file_roundtrip();
    test_pbem_guards_and_fallback();
    printf("All PBEM tests passed successfully.\n");
    return 0;
}
