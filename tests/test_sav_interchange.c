/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/replay.h"
#include "fmt/sav.h"
#include "fmt/map.h"
#include "rules/rules.h"
#include "sim/internal.h"
#include "vfs/vfs.h"

#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #e); \
    exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
static struct smac_replay replay;
static smac_chassis chassis[] = {{.name="Frame", .speed=1, .preq_idx=SMAC_PREQ_NONE}};
static smac_reactor reactors[] = {{.name="Core", .power=1, .preq_idx=SMAC_PREQ_NONE}};
static smac_weapon weapons[] = {
    {.name="Tool", .offense=1, .cost=1, .preq_idx=SMAC_PREQ_NONE},
    {.name="ToolC", .mode=8, .cost=1, .preq_idx=SMAC_PREQ_NONE},
    {.name="ToolF", .mode=9, .cost=1, .preq_idx=SMAC_PREQ_NONE}
};
static smac_defense defenses[] = {{.name="Shield", .defense=1, .cost=1, .preq_idx=SMAC_PREQ_NONE}};
static smac_unit_proto units[] = {
    {.name="Colony", .chassis_name="Frame", .weapon_name="ToolC", .defense_name="Shield", .plan=8, .preq_idx=SMAC_PREQ_NONE},
    {.name="Scout", .chassis_name="Frame", .weapon_name="Tool", .defense_name="Shield", .preq_idx=SMAC_PREQ_NONE},
    {.name="Former", .chassis_name="Frame", .weapon_name="ToolF", .defense_name="Shield", .plan=9, .preq_idx=SMAC_PREQ_NONE}
};
static smac_facility facilities[39] = {
    [0]={.name="HQ", .preq_idx=SMAC_PREQ_NONE},
    [1]={.name="Tanks", .preq_idx=SMAC_PREQ_NONE},
    [2]={.name="Rec", .preq_idx=SMAC_PREQ_NONE},
    [38]={.name="Project", .is_project=1, .preq_idx=SMAC_PREQ_NONE}
};
static smac_faction factions[2] = {{.file_stem="FAC1"}, {.file_stem="FAC2"}};
static smac_rules rules = {
    .chassis=chassis, .chassis_count=COUNT(chassis),
    .reactors=reactors, .reactor_count=COUNT(reactors),
    .weapons=weapons, .weapon_count=COUNT(weapons),
    .defenses=defenses, .defense_count=COUNT(defenses),
    .units=units, .unit_count=COUNT(units),
    .facilities=facilities, .facility_count=COUNT(facilities),
    .factions=factions, .faction_count=COUNT(factions)
};

static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

static smac_sav_variant variant(int smax)
{
    return smax ? SMAC_SAV_VARIANT_SMAX : SMAC_SAV_VARIANT_SMAC;
}

/* Numeric magic is format framing. All records and opaque bytes are synthetic. */
static uint8_t *build_sav(int smax, int sc, int hist, int non_zero_pad, size_t *len)
{
    const size_t moff = smax ? SMAC_SAV_MAP_OFFSET_SMAX : SMAC_SAV_MAP_OFFSET_SMAC;
    const size_t ml = SMAC_MAP_EMBEDDED_HEADER_BYTES + 32 * SMAC_MAP_TILE_BYTES + 8;
    const size_t rep = moff + ml + SMAC_SAV_POST_MAP_FIXED_BYTES;
    const size_t cont = rep + 4 + 16;
    const size_t proto = cont + SMAC_SAV_CONTINENT_COUNT * SMAC_SAV_CONTINENT_BYTES;
    const size_t veh = proto + SMAC_SAV_PROTOTYPE_BLOCK_BYTES;
    const size_t bs = smax ? SMAC_SAV_BASE_BYTES_SMAX : SMAC_SAV_BASE_BYTES_SMAC;
    const size_t base = veh + SMAC_SAV_VEH_BYTES, tail = base + 2 * bs;
    const uint8_t magic[] = {0x54,0x45,0x52,0x52,0x41,0x4e,0,0x1a};
    *len = tail + SMAC_SAV_TAIL_CORE_BYTES + SMAC_SAV_TAIL_FOOTER_BYTES +
        (sc ? SMAC_SAV_SCENARIO_PATH_BYTES : 0) +
        (hist ? SMAC_SAV_TAIL_HISTORY_BYTES : 0) +
        (smax ? SMAC_SAV_TAIL_SMAX_EXTRA_BYTES : 0);
    uint8_t *d = calloc(*len, 1);
    CHECK(d);
    memcpy(d, magic, sizeof magic); put32(d + 8, 86);
    uint8_t *h = d + (smax ? SMAC_SAV_SMAX_HEADER_SHIFT : 0);
    put32(h + 16, hist ? SMAC_SAV_RULES_HISTORY_FLAG : 0);
    put32(h + 60, sc ? SMAC_SAV_SCENARIO_PATH_FLAG : 0);
    put32(h + 68, 1); put32(h + 72, 2);
    put32(h + 80, 17); put32(h + 84, 2117); h[100] = 2;
    d[moff - 1] = 0x95;
    uint8_t *m = d + moff;
    put32(m, 8); put32(m + 4, 8); put32(m + 20, 32); put32(m + 24, 5);
    put32(m + 2596, 4); put32(m + 2600, 4); put32(m + 2604, 8);
    for (size_t i = 0; i < 32; ++i)
        m[SMAC_MAP_EMBEDDED_HEADER_BYTES + i * SMAC_MAP_TILE_BYTES] = 0x60;
    m[ml - 1] = 0x25;
    for (size_t i = 0; i < 2; ++i) {
        uint8_t *f = m - SMAC_SAV_MFACTION_BEFORE_MAP + i * SMAC_SAV_MFACTION_STRIDE;
        memcpy(f, factions[i].file_stem, 5); memcpy(f + 24, factions[i].file_stem, 5);
        memcpy(f + 48, "Leader", 7); memcpy(f + 896, "Group", 6);
        if (non_zero_pad) { f[12] = 0xa1; f[905] = 0xb2; }
    }
    d[rep - 1] = 0x34; put32(d + rep, 16);
    memset(d + rep + 4, 0x47, 16); d[cont] = 0x58;
    for (size_t i = 0; i < 3; ++i) {
        uint8_t *p = d + proto + i * SMAC_SAV_PROTOTYPE_BYTES;
        memcpy(p, units[i].name, strlen(units[i].name) + 1);
        p[37] = (uint8_t)(i == 0 ? 1 : i == 2 ? 2 : 0);
        p[39] = 1; p[41] = 2; p[42] = (uint8_t)units[i].plan;
        p[50] = p[51] = 0xff;
        if (non_zero_pad) p[28] = 0xa3;
    }
    d[veh - 1] = 0x69;
    uint8_t *v = d + veh;
    v[0] = 4; v[10] = 1; v[14] = 1; v[46] = v[47] = 0xff;
    memset(v + 48, 0xff, 4);
    for (size_t i = 0; i < 2; ++i) {
        uint8_t *b = d + base + i * bs;
        b[0] = (uint8_t)(2 * i); b[4] = (uint8_t)(i + 1); b[5] = b[4]; b[6] = 3;
        memcpy(b + 19, "Base", 5); put32(b + 68, 1); b[bs - 1] = 0x7a;
        if (non_zero_pad) b[40] = 0xb4;
    }
    if (sc) { memcpy(d + tail, "synthetic", 10); memcpy(d + tail + 256, "branch", 7); }
    size_t sb = tail + (sc ? 512 : 256);
    put32(d + sb + 16, 2100); put32(d + sb + 20, 2300);
    if (non_zero_pad) d[tail + 200] = 0xc5;
    d[*len - 8] = 0x8b; put32(d + *len - 4, 0xabcdef12);
    return d;
}

static void encode_rejected(const smac_sav *s)
{
    uint8_t sentinel = 0x5a, *out = &sentinel;
    size_t len = 123;
    CHECK(smac_sav_encode(s, &out, &len) == -1);
    CHECK(out == &sentinel && len == 123 && sentinel == 0x5a);
}

static void exact(const uint8_t *data, size_t len, smac_sav *s, int smax)
{
    uint8_t *out = NULL;
    size_t n = 0;
    CHECK(!smac_sav_decode(data, len, variant(smax), s));
    CHECK(!smac_sav_encode(s, &out, &n));
    CHECK(n == len && !memcmp(out, data, len));
    free(out);
}

static void check_clone_bytes(const smac_sav *s, smac_sav *c)
{
    CHECK(!memcmp(c->pre_map, s->pre_map, s->pre_map_len));
    CHECK(!memcmp(c->tail_raw, s->tail_raw, s->tail_len));
    CHECK(!memcmp(c->post_map_fixed, s->post_map_fixed, SMAC_SAV_POST_MAP_FIXED_BYTES));
    CHECK(!memcmp(c->replay_data, s->replay_data, s->replay_bytes));
    CHECK(!memcmp(c->proto_tail, s->proto_tail, SMAC_SAV_PROTOTYPE_TAIL_BYTES));
    CHECK(c->map.abstract_area != s->map.abstract_area);
    CHECK(!memcmp(c->map.abstract_area, s->map.abstract_area, s->map.abstract_len));
    c->map.tiles[0].raw[1] ^= 1;
    CHECK(c->map.tiles[0].raw[1] != s->map.tiles[0].raw[1]);
    c->prototypes[0].cost++;
    CHECK(c->prototypes[0].cost != s->prototypes[0].cost);
    c->vehicles[0].x = 6;
    CHECK(c->vehicles[0].x != s->vehicles[0].x);
    c->tail_raw[0] ^= 1;
    CHECK(c->tail_raw[0] != s->tail_raw[0]);
}

static void test_sav_binary_roundtrip_and_rejections(void)
{
    for (int sx = 0; sx < 2; ++sx) for (int sc = 0; sc < 2; ++sc)
    for (int hi = 0; hi < 2; ++hi) for (int pad = 0; pad < 2; ++pad) {
        size_t len, n = 0;
        uint8_t *data = build_sav(sx, sc, hi, pad, &len), *out = NULL;
        smac_sav s = {0}, c = {0}, t = {0};
        exact(data, len, &s, sx);
        smac_replay_mix_mem(&replay, data, len);
        CHECK(!smac_sav_clone(&s, &c));
        CHECK(c.pre_map != s.pre_map && c.tail_raw != s.tail_raw && c.map.tiles != s.map.tiles);
        CHECK(c.post_map_fixed != s.post_map_fixed && c.replay_data != s.replay_data);
        CHECK(c.proto_tail != s.proto_tail && c.prototypes != s.prototypes);
        CHECK(c.vehicles != s.vehicles && c.bases != s.bases);
        check_clone_bytes(&s, &c);
        c.pre_map[200] ^= 1; CHECK(c.pre_map[200] != s.pre_map[200]);
        c.bases[0].name[0] = 'X'; CHECK(s.bases[0].name[0] == 'B');
        CHECK(!smac_sav_clone(&s, &s));
        CHECK(!smac_sav_encode(&s, &out, &n));
        CHECK(n == len && !memcmp(out, data, len)); free(out); out = NULL;
        s.turn_current++; s.year_current++;
        strcpy(s.factions[0].formal_name, "Updated"); strcpy(s.bases[0].name, "Changed");
        s.bases[0].is_objective ^= 1; s.vehicles[0].x = 5; s.vehicles[0].y = 1;
        s.scenario_end_year = 2400;
        CHECK(!smac_sav_encode(&s, &out, &n));
        CHECK(!smac_sav_decode(out, n, variant(sx), &t));
        CHECK(t.turn_current == 18 && t.year_current == 2118);
        CHECK(!strcmp(t.factions[0].formal_name, "Updated") && !strcmp(t.bases[0].name, "Changed"));
        CHECK(t.bases[0].is_objective == 1 && t.vehicles[0].x == 5 && t.vehicles[0].y == 1);
        CHECK(t.scenario_end_year == 2400);
        smac_replay_mix_mem(&replay, out, n); free(out);
#define BAD(field, value) do { smac_sav bad = s; bad.field = (value); encode_rejected(&bad); } while (0)
        BAD(version, 85); BAD(scenario_flags, s.scenario_flags | SMAC_SAV_MP_OBFUSCATED_FLAG);
        BAD(has_history_block, !s.has_history_block); BAD(has_scenario_path, !s.has_scenario_path);
        BAD(pre_map, NULL); BAD(tail_raw, NULL); BAD(replay_bytes, 3);
        BAD(declared_bases, s.declared_bases + 1);
#undef BAD
        int16_t x = s.vehicles[0].x, id = s.vehicles[0].unit_id;
        s.vehicles[0].x = 100; encode_rejected(&s); s.vehicles[0].x = x;
        int16_t y = s.vehicles[0].y;
        s.vehicles[0].y = 100; encode_rejected(&s); s.vehicles[0].y = y;
        s.vehicles[0].unit_id = 512; encode_rejected(&s); s.vehicles[0].unit_id = id;
        s.bases[0].x = 1; encode_rejected(&s); s.bases[0].x = 0;
        s.bases[1].x = 0; encode_rejected(&s); s.bases[1].x = 2;
        smac_sav_free(&t); smac_sav_free(&c); smac_sav_free(&s); free(data);
    }
}

static void loss_rejected(const smac_world *w, const smac_sav *s, uint32_t bit)
{
    smac_sav out = {0};
    unsigned char before[sizeof out];
    uint32_t loss = 0;
    CHECK(!smac_sav_clone(s, &out));
    memcpy(before, &out, sizeof out);
    CHECK(smac_world_export_sav(w, s, &out, &loss) == -1);
    CHECK((loss & bit) == bit && !memcmp(before, &out, sizeof out));
    smac_sav_free(&out);
}

static void all_losses(smac_world *w, smac_sav *s)
{
#define LOSS(field, value, bit) do { \
    unsigned char saved[sizeof(w->field)]; memcpy(saved, &w->field, sizeof saved); \
    w->field = (value); loss_rejected(w, s, SMAC_SAV_LOSS_##bit); \
    memcpy(&w->field, saved, sizeof saved); \
} while (0)
    s->is_smax ^= 1; loss_rejected(w, s, SMAC_SAV_LOSS_VARIANT); s->is_smax ^= 1;
    LOSS(axis_x, w->axis_x + 2, MAP_DIMENSIONS);
    LOSS(custom_factions[1], &factions[0], CUSTOM_FACTIONS);
    LOSS(factions[1].active, !w->factions[1].active, FACTIONS);
    char leader[sizeof w->factions[1].leader_name];
    memcpy(leader, w->factions[1].leader_name, sizeof leader);
    memset(w->factions[1].leader_name, 'L', 25); w->factions[1].leader_name[25] = 0;
    loss_rejected(w, s, SMAC_SAV_LOSS_FACTIONS);
    memcpy(w->factions[1].leader_name, leader, sizeof leader);
    LOSS(factions[1].energy_credits, w->factions[1].energy_credits + 1, FACTIONS);
    LOSS(factions[1].research_accum, w->factions[1].research_accum + 1, FACTIONS);
    LOSS(factions[1].research_target, 0, FACTIONS);
    smac_sim_faction saved_faction = w->factions[1];
    w->factions[1].tech_mask[0] ^= UINT64_C(1);
    w->factions[1].tech_count = saved_faction.tech_count + 1;
    loss_rejected(w, s, SMAC_SAV_LOSS_FACTIONS);
    w->factions[1] = saved_faction;
    LOSS(factions[1].socio[0], w->factions[1].socio[0] + 1, FACTIONS);
    w->factions[1].alloc_econ = 40;
    w->factions[1].alloc_labs = 60;
    loss_rejected(w, s, SMAC_SAV_LOSS_FACTIONS);
    w->factions[1] = saved_faction;
    LOSS(factions[1].difficulty, w->factions[1].difficulty + 1, FACTIONS);
    uint16_t saved_reverse_flags = w->factions[2].diplo_flags[1];
    w->factions[1].diplo_flags[2] = SMAC_DIPLO_VENDETTA;
    w->factions[2].diplo_flags[1] = SMAC_DIPLO_VENDETTA;
    loss_rejected(w, s, SMAC_SAV_LOSS_DIPLO_OR_COUNCIL);
    w->factions[1] = saved_faction;
    w->factions[2].diplo_flags[1] = saved_reverse_flags;
    w->factions[1].diplo_flags[2] = SMAC_DIPLO_PACT;
    w->factions[2].diplo_flags[1] = SMAC_DIPLO_PACT;
    loss_rejected(w, s, SMAC_SAV_LOSS_DIPLO_OR_COUNCIL);
    w->factions[1] = saved_faction;
    w->factions[2].diplo_flags[1] = saved_reverse_flags;
    LOSS(factions[1].truce_turns[2], 1, DIPLO_OR_COUNCIL);
    w->factions[1].loan_turns[2] = 1;
    w->factions[1].loan_payment[2] = 1;
    loss_rejected(w, s, SMAC_SAV_LOSS_DIPLO_OR_COUNCIL);
    w->factions[1] = saved_faction;
    LOSS(factions[1].attitude[2], w->factions[1].attitude[2] + 1, DIPLO_OR_COUNCIL);
    LOSS(factions[1].integrity, w->factions[1].integrity + 1, DIPLO_OR_COUNCIL);
    LOSS(factions[1].minor_atrocities, 1, DIPLO_OR_COUNCIL);
    LOSS(factions[1].sanctions_turns, 1, DIPLO_OR_COUNCIL);
    LOSS(factions[1].council_expelled, 1, DIPLO_OR_COUNCIL);
    LOSS(protos[1].obsolete_mask, 1, PROTOTYPE);
    LOSS(bases[0].facilities_mask[0], UINT64_C(1) << 38, PROJECT_OR_ORBITAL);
    LOSS(bases[0].probe_riot_turns, 1, BASE_RECORDS);
    LOSS(bases[0].state_flags, w->bases[0].state_flags | SMAC_BASE_FLAG_HURRIED, BASE_RECORDS);
    LOSS(units[0].transport_id, 1, UNIT_STATE);
    LOSS(units[0].air_turns_out, 1, UNIT_STATE);
    LOSS(units[0].hp, w->units[0].max_hp - 1, UNIT_STATE);
    LOSS(units[0].order, SMAC_ORDER_TERRAFORM_BASE, UNIT_STATE);
    LOSS(units[0].order, 3, UNIT_STATE);
    LOSS(units[0].moves_thirds, 0, UNIT_STATE);
    LOSS(units[0].state_flags, w->units[0].state_flags | SMAC_UNIT_FLAG_MOVED, UNIT_STATE);
    LOSS(offers[0].active, 1, DIPLO_OR_COUNCIL);
    LOSS(council.governor_faction, 1, DIPLO_OR_COUNCIL);
    LOSS(sunspot_turns, 1, VICTORY_OR_EVENTS);
    LOSS(factions[1].eliminated, 1, VICTORY_OR_EVENTS);
    LOSS(scenario.active, w->scenario.active ^ 1, SCENARIO);
#undef LOSS
}

/* Return decoded export, keeping all allocation ownership local to callers. */
static void export_decode(const smac_world *w, const smac_sav *s, smac_sav *out)
{
    smac_sav exported = {0};
    uint8_t *bytes = NULL;
    size_t len = 0;
    uint32_t loss = UINT32_MAX;
    CHECK(!smac_world_export_sav(w, s, &exported, &loss) && loss == 0);
    CHECK(!smac_sav_encode(&exported, &bytes, &len));
    CHECK(!smac_sav_decode(bytes, len, variant(s->is_smax), out));
    free(bytes); smac_sav_free(&exported);
}

static void obfuscate(uint8_t *p, size_t len)
{
    uint8_t a = 0x80, b = 0x80;
    for (size_t i = 0; i + 1 < len; i += 2) {
        uint8_t x = p[i], y = p[i + 1];
        ++a; --b;
        if (x && (x ^ a)) x ^= a;
        if (y && (y ^ b)) y ^= b;
        p[i] = y; p[i + 1] = x;
    }
}

static void test_obfuscated_mp_interchange(void)
{
    for (int sx = 0; sx < 2; ++sx) {
        size_t old_len, n = 0;
        uint8_t *old = build_sav(sx, 1, 0, 0, &old_len), *out = NULL;
        size_t old_map = sx ? SMAC_SAV_MAP_OFFSET_SMAX : SMAC_SAV_MAP_OFFSET_SMAC;
        size_t map = sx ? SMAC_SAV_MAP_OFFSET_SMAX_MP : SMAC_SAV_MAP_OFFSET_SMAC_MP;
        size_t map_len = SMAC_MAP_EMBEDDED_HEADER_BYTES + 32 * SMAC_MAP_TILE_BYTES + 8;
        size_t post = map + map_len, rep = post + SMAC_SAV_POST_MAP_FIXED_BYTES;
        size_t cont = rep + 20, proto = cont + SMAC_SAV_CONTINENT_COUNT * SMAC_SAV_CONTINENT_BYTES;
        size_t veh = proto + SMAC_SAV_PROTOTYPE_BLOCK_BYTES;
        size_t base = veh + SMAC_SAV_VEH_BYTES;
        size_t tail = base + 2 * (sx ? SMAC_SAV_BASE_BYTES_SMAX : SMAC_SAV_BASE_BYTES_SMAC);
        size_t base_tail = SMAC_SAV_TAIL_CORE_BYTES + SMAC_SAV_TAIL_FOOTER_BYTES +
            SMAC_SAV_SCENARIO_PATH_BYTES + (sx ? SMAC_SAV_TAIL_SMAX_EXTRA_BYTES : 0);
        size_t len = tail + base_tail - 12 + SMAC_SAV_MP_TAIL_PRE_QUEUE_EXTRA +
            4 * SMAC_SAV_MP_TAIL_QUEUE_COUNT + SMAC_SAV_MP_TAIL_POST_QUEUE_BYTES;
        uint8_t *data = calloc(len, 1); CHECK(data);
        memcpy(data, old, old_map);
        memcpy(data + map, old + old_map, old_len - old_map);
        memcpy(data + map - SMAC_SAV_MFACTION_CHUNK_BEFORE_MAP,
               old + old_map - SMAC_SAV_MFACTION_CHUNK_BEFORE_MAP, SMAC_SAV_MFACTION_CHUNK_BYTES);
        uint8_t *h = data + (sx ? SMAC_SAV_SMAX_HEADER_SHIFT : 0);
        put32(h + 60, SMAC_SAV_SCENARIO_PATH_FLAG | SMAC_SAV_MP_OBFUSCATED_FLAG);
        size_t hs = sx ? SMAC_SAV_HEADER_BYTES_SMAX : SMAC_SAV_HEADER_BYTES_SMAC;
        uint8_t *dup = h + SMAC_SAV_HEADER_PREFIX_BYTES + hs;
        memcpy(dup, h + SMAC_SAV_HEADER_PREFIX_BYTES, hs); obfuscate(dup, hs);
        data[sx ? SMAC_SAV_MP_EXT_FLAG_OFFSET_SMAX : SMAC_SAV_MP_EXT_FLAG_OFFSET_SMAC] |= SMAC_SAV_MP_TAIL_FLAG;
        obfuscate(data + map - SMAC_SAV_MFACTION_CHUNK_BEFORE_MAP, SMAC_SAV_MFACTION_CHUNK_BYTES);
        obfuscate(data + post, SMAC_SAV_POST_MAP_FIXED_BYTES);
        obfuscate(data + rep, 4); obfuscate(data + rep + 4, 16);
        obfuscate(data + cont, proto - cont);
        obfuscate(data + proto, SMAC_SAV_PROTOTYPE_BLOCK_BYTES - SMAC_SAV_PROTOTYPE_TAIL_BYTES);
        obfuscate(data + veh - SMAC_SAV_PROTOTYPE_TAIL_BYTES, SMAC_SAV_PROTOTYPE_TAIL_BYTES);
        obfuscate(data + veh, base - veh); obfuscate(data + base, tail - base);
        obfuscate(data + tail, SMAC_SAV_SCENARIO_PATH_BYTES);
        obfuscate(data + tail + SMAC_SAV_SCENARIO_PATH_BYTES, SMAC_SAV_SCENARIO_PATH_BYTES);
        obfuscate(data + tail + 2 * SMAC_SAV_SCENARIO_PATH_BYTES, 152);
        smac_sav s = {0}, t = {0}, exported = {0}; smac_world w = {0};
        uint32_t loss = UINT32_MAX;
        CHECK(!smac_sav_decode(data, len, variant(sx), &s));
        s.turn_current = 18; strcpy(s.factions[0].formal_name, "Updated");
        strcpy(s.bases[0].name, "Changed"); s.vehicles[0].x = 6; s.vehicles[0].y = 4;
        CHECK(!smac_sav_encode(&s, &out, &n));
        CHECK(!smac_sav_decode(out, n, variant(sx), &t));
        CHECK(t.turn_current == 18 && !strcmp(t.factions[0].formal_name, "Updated"));
        CHECK(!strcmp(t.bases[0].name, "Changed") && t.vehicles[0].x == 6 && t.vehicles[0].y == 4);
        rules.is_expansion = sx;
        CHECK(!smac_world_init_from_sav(&w, &rules, &t, 123, 0));
        CHECK(!smac_world_export_sav(&w, &t, &exported, &loss) && loss == 0);
        CHECK(exported.scenario_flags & SMAC_SAV_MP_OBFUSCATED_FLAG);
        smac_world_free(&w); smac_sav_free(&exported); smac_sav_free(&t); smac_sav_free(&s);
        free(out); free(data); free(old);
    }
}

static void test_world_export_roundtrip_and_state_loss(void)
{
    for (int kind = 0; kind < 3; ++kind) {
        size_t len;
        int sx = kind == 1;
        uint8_t *data = build_sav(sx, kind == 2, 1, 1, &len);
        smac_sav s = {0}, t = {0}, u = {0};
        smac_world w = {0}, v = {0}, z = {0};
        rules.is_expansion = sx;
        CHECK(!smac_sav_decode(data, len, variant(sx), &s));
        CHECK(!smac_world_init_from_sav(&w, &rules, &s, 123, 0));
        all_losses(&w, &s);
        CHECK(!smac_editor_set_elevation(&w, 6, 6, 0, 4));
        CHECK(!smac_editor_paint_item(&w, 6, 6, 0, SMAC_ITEM_FARM, 1));
        strcpy(w.bases[0].name, "Edited"); w.bases[0].pop_size++;
        w.bases[0].state_flags ^= SMAC_BASE_FLAG_OBJECTIVE;
        CHECK(!smac_editor_set_base_facility(&w, w.bases[0].id, 1, 1));
        w.units[0].x = 6; w.units[0].y = 4;
        CHECK(!smac_editor_spawn_unit(&w, 1, 1, 6, 4, 0, NULL));
        export_decode(&w, &s, &t);
        CHECK(t.vehicle_count == 2);
        CHECK(t.vehicles[0].raw[48] == 255 && t.vehicles[0].raw[49] == 255);
        CHECK(t.vehicles[0].raw[50] == 1 && t.vehicles[0].raw[51] == 0);
        CHECK(t.vehicles[1].raw[48] == 0 && t.vehicles[1].raw[49] == 0);
        CHECK(t.vehicles[1].raw[50] == 255 && t.vehicles[1].raw[51] == 255);
        CHECK(!smac_world_init_from_sav(&v, &rules, &t, 123, 0));
        const smac_sim_tile *tile = smac_world_tile_at_const(&v, 6, 6);
        CHECK(tile && tile->altitude_level == 4 && (tile->items & SMAC_ITEM_FARM));
        CHECK(!strcmp(v.bases[0].name, "Edited") && v.bases[0].pop_size == 4);
        CHECK(v.bases[0].state_flags & SMAC_BASE_FLAG_OBJECTIVE);
        CHECK(smac_sim_base_has_facility(&v.bases[0], 1));
        CHECK(v.unit_count == 2 && v.units[0].x == 6 && v.units[0].y == 4);
        CHECK(v.units[1].x == 6 && v.units[1].y == 4);
        export_decode(&v, &t, &u);
        CHECK(!smac_world_init_from_sav(&z, &rules, &u, 123, 0));
        CHECK(smac_world_hash(&v) == smac_world_hash(&z));
        smac_replay_mix_u64(&replay, 1, smac_world_hash(&v));
        smac_replay_mix_u64(&replay, 2, smac_world_hash(&z));
        smac_world_free(&z); smac_world_free(&v); smac_world_free(&w);
        smac_sav_free(&u); smac_sav_free(&t); smac_sav_free(&s); free(data);
    }
}

static void test_unit_order_and_morale_roundtrip(void)
{
    for (int sx = 0; sx < 2; ++sx) {
        size_t len;
        uint8_t *data = build_sav(sx, 0, 1, 1, &len);
        smac_sav s = {0}, t = {0}, u = {0};
        smac_world w = {0}, v = {0}, z = {0};
        rules.is_expansion = sx;
        CHECK(!smac_sav_decode(data, len, variant(sx), &s));
        s.vehicles[0].order = 2;
        s.vehicles[0].raw[36] = 3;
        CHECK(!smac_world_init_from_sav(&w, &rules, &s, 123, 0));
        CHECK(w.units[0].order == SMAC_ORDER_HOLD && w.units[0].morale == 3);
        export_decode(&w, &s, &t);
        CHECK(t.vehicles[0].order == 2 && t.vehicles[0].raw[36] == 3);
        int16_t x = w.units[0].x, y = w.units[0].y;
        CHECK(!smac_world_set_unit_order(&w, w.units[0].id, SMAC_ORDER_NONE));
        w.units[0].morale = 4;
        CHECK(w.units[0].x == x && w.units[0].y == y);
        export_decode(&w, &s, &t);
        CHECK(t.vehicles[0].order == 0 && t.vehicles[0].raw[36] == 4);
        for (size_t i = 20; i < 36; ++i) CHECK(t.vehicles[0].raw[i] == 0xff);
        CHECK(!smac_world_init_from_sav(&v, &rules, &t, 123, 0));
        CHECK(v.units[0].order == SMAC_ORDER_NONE && v.units[0].morale == 4);
        CHECK(!smac_world_set_unit_order(&v, v.units[0].id, SMAC_ORDER_SENTRY));
        export_decode(&v, &t, &u);
        CHECK(u.vehicles[0].order == 1);
        CHECK(!smac_world_init_from_sav(&z, &rules, &u, 123, 0));
        CHECK(z.units[0].order == SMAC_ORDER_SENTRY && z.units[0].morale == 4);
        smac_replay_mix_u64(&replay, 3, smac_world_hash(&w));
        smac_replay_mix_u64(&replay, 4, smac_world_hash(&v));
        smac_replay_mix_u64(&replay, 5, smac_world_hash(&z));
        smac_world_free(&z); smac_world_free(&v); smac_world_free(&w);
        smac_sav_free(&u); smac_sav_free(&t); smac_sav_free(&s); free(data);
    }
}

static unsigned char lower_ascii(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + ('a' - 'A')) : c;
}

static int suffix(const char *p, const char *ext)
{
    size_t n = strlen(p), m = strlen(ext);
    if (n < m) return 0;
    for (size_t i = 0; i < m; ++i)
        if (lower_ascii((unsigned char)p[n - m + i]) != (unsigned char)ext[i]) return 0;
    return 1;
}

static uint64_t path_hash(const char *p)
{
    uint64_t h = UINT64_C(14695981039346656037);
    while (*p) { h ^= lower_ascii((unsigned char)*p++); h *= UINT64_C(1099511628211); }
    return h;
}

static const char *find_hash(const smac_vfs *vfs, uint64_t hash)
{
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *p = smac_vfs_entry_path(vfs, i);
        if (path_hash(p) == hash) return p;
    }
    CHECK(0); return NULL;
}

static int uses_base_rules(const smac_vfs *vfs, const char *scenario)
{
    const char *base = find_hash(vfs, UINT64_C(0xe1161c9015027a4d));
    const char *leaf = strrchr(base, '/'), *slash = strrchr(scenario, '/');
    leaf = leaf ? leaf + 1 : base;
    size_t prefix = slash ? (size_t)(slash - scenario + 1) : 0;
    char *local = malloc(prefix + strlen(leaf) + 1);
    CHECK(local);
    memcpy(local, scenario, prefix); strcpy(local + prefix, leaf);
    int result = !smac_vfs_exists(vfs, local) || !strcmp(local, base);
    free(local); return result;
}

static uint8_t *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    CHECK(f && !fseek(f, 0, SEEK_END));
    long n = ftell(f);
    CHECK(n >= 0 && (unsigned long)n <= SMAC_SAV_MAX_FILE_BYTES);
    CHECK(!fseek(f, 0, SEEK_SET));
    uint8_t *p = malloc(n ? (size_t)n : 1);
    CHECK(p && fread(p, 1, (size_t)n, f) == (size_t)n && !ferror(f));
    CHECK(!fclose(f)); *len = (size_t)n; return p;
}

/* Owner-derived state is deliberately isolated from the synthetic digest. */
static void real_sim_roundtrip(smac_sav *s, const smac_rules *r, int losses)
{
    smac_world w = {0}, v = {0};
    smac_sav t = {0};
    CHECK(!smac_world_init_from_sav(&w, r, s, 123, 0));
    CHECK(w.base_count > 0);
    strcpy(w.bases[0].name, "Edited");
    CHECK(w.bases[0].pop_size < 255); w.bases[0].pop_size++;
    uint8_t pop = w.bases[0].pop_size;
    export_decode(&w, s, &t);
    CHECK(!smac_world_init_from_sav(&v, r, &t, 123, 0));
    CHECK(!strcmp(v.bases[0].name, "Edited") && v.bases[0].pop_size == pop);
    if (r->is_expansion && r->facility_count > 39u && !r->facilities[39].is_project) {
        uint64_t saved = w.bases[0].facilities_mask[0];
        w.bases[0].facilities_mask[0] |= UINT64_C(1) << 39;
        export_decode(&w, s, &t);
        CHECK(!smac_world_init_from_sav(&v, r, &t, 123, 0));
        CHECK(v.bases[0].facilities_mask[0] & (UINT64_C(1) << 39));
        w.bases[0].facilities_mask[0] = saved;
    }
    if (losses) {
        uint64_t mask = w.bases[0].facilities_mask[0];
        size_t project = 0;
        while (project < r->facility_count && !r->facilities[project].is_project) ++project;
        CHECK(project < r->facility_count);
        if (project < 63) w.bases[0].facilities_mask[0] |= UINT64_C(1) << project;
        else w.bases[0].facilities_mask[1] |= 1;
        loss_rejected(&w, s, SMAC_SAV_LOSS_PROJECT_OR_ORBITAL);
        w.bases[0].facilities_mask[0] = mask; w.bases[0].facilities_mask[1] = 0;
        uint8_t sat_hydro = w.factions[1].sat_hydro;
        w.factions[1].sat_hydro = 1;
        loss_rejected(&w, s, SMAC_SAV_LOSS_PROJECT_OR_ORBITAL);
        w.factions[1].sat_hydro = sat_hydro;
        uint8_t staple = w.bases[0].nerve_staple_turns;
        w.bases[0].nerve_staple_turns = 3;
        loss_rejected(&w, s, SMAC_SAV_LOSS_BASE_RECORDS);
        w.bases[0].nerve_staple_turns = staple;
        const uint8_t flags[] = {SMAC_BASE_FLAG_SOLD_FAC, SMAC_BASE_FLAG_NODE_LINKED,
                                 SMAC_BASE_FLAG_GATED};
        for (size_t i = 0; i < sizeof flags / sizeof flags[0]; ++i) {
            w.bases[0].state_flags |= flags[i];
            loss_rejected(&w, s, SMAC_SAV_LOSS_BASE_RECORDS);
            w.bases[0].state_flags &= (uint8_t)~flags[i];
        }
        smac_faction *old = w.custom_factions[1];
        w.custom_factions[1] = &factions[0];
        loss_rejected(&w, s, SMAC_SAV_LOSS_CUSTOM_FACTIONS);
        w.custom_factions[1] = old;
    }
    smac_sav_free(&t); smac_world_free(&v); smac_world_free(&w);
}

static void test_owner_and_fixture_interchange(void)
{
    const char *owner = getenv("SMAC_OWNER_DIR"), *fixtures = getenv("SMAC_FIXTURE_DIR");
    smac_vfs *vfs = NULL;
    smac_rules loaded[2];
    memset(loaded, 0, sizeof loaded);
    if (owner && *owner) {
        vfs = smac_vfs_open(owner, NULL); CHECK(vfs);
        CHECK(!smac_rules_load(vfs, find_hash(vfs, UINT64_C(0xe1161c9015027a4d)), &loaded[0]));
        CHECK(!smac_rules_load(vfs, find_hash(vfs, UINT64_C(0x1685918632c7e40f)), &loaded[1]));
        size_t sc_count = 0;
        int simulated = 0;
        for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
            const char *p = smac_vfs_entry_path(vfs, i);
            if (!suffix(p, ".sc")) continue;
            uint8_t *data = NULL;
            size_t len = 0;
            smac_sav s = {0};
            CHECK(!smac_vfs_read_file(vfs, p, SMAC_SAV_MAX_FILE_BYTES, &data, &len));
            exact(data, len, &s, 0); ++sc_count;
            if (!simulated && s.base_count && uses_base_rules(vfs, p)) {
                real_sim_roundtrip(&s, &loaded[0], 0); simulated = 1;
            }
            smac_sav_free(&s); free(data);
        }
        CHECK(sc_count >= 16 && simulated);
    }
    if (fixtures && *fixtures) {
        DIR *dir = opendir(fixtures);
        CHECK(dir);
        size_t fixture_count = 0, simulated[2] = {0, 0};
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            if (!suffix(entry->d_name, ".sav")) continue;
            size_t cap = strlen(fixtures) + strlen(entry->d_name) + 2;
            char *path = malloc(cap); CHECK(path);
            CHECK(snprintf(path, cap, "%s/%s", fixtures, entry->d_name) > 0);
            size_t len;
            uint8_t *data = read_file(path, &len); free(path);
            smac_sav_header h = {0};
            int sx = 0;
            if (smac_sav_peek_header(data, len, variant(0), &h)) {
                sx = 1; CHECK(!smac_sav_peek_header(data, len, variant(1), &h));
            }
            smac_sav s = {0};
            exact(data, len, &s, sx); ++fixture_count;
            if (vfs) { real_sim_roundtrip(&s, &loaded[sx], 1); ++simulated[sx]; }
            smac_sav_free(&s);
            free(data);
        }
        CHECK(!closedir(dir) && fixture_count >= 6);
        if (vfs) CHECK(simulated[0] && simulated[1]);
    }
    if (vfs) {
        smac_rules_free(&loaded[1]); smac_rules_free(&loaded[0]); smac_vfs_close(vfs);
    }
}

int main(void)
{
    smac_replay_init(&replay);
    test_sav_binary_roundtrip_and_rejections();
    test_obfuscated_mp_interchange();
    test_world_export_roundtrip_and_state_loss();
    test_unit_order_and_morale_roundtrip();
    test_owner_and_fixture_interchange();
    printf("L4_INTERCHANGE_DIGEST=%016" PRIx64 "\n", smac_replay_digest(&replay));
    return 0;
}
