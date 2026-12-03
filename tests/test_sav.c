/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/sav.h"
#include "vfs/vfs.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
    exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

static size_t map_bytes(uint32_t ax, uint32_t ay, uint32_t abs_x, uint32_t abs_y)
{
    return SMAC_MAP_EMBEDDED_HEADER_BYTES + ax * ay / 2 * SMAC_MAP_TILE_BYTES +
           (abs_x + 1) / 2 * abs_y;
}

static uint8_t *build_synthetic_sav(int is_smax, int obf, int has_sc_path, int has_hist,
                                   uint32_t ax, uint32_t ay, uint32_t abs_x, uint32_t abs_y,
                                   uint32_t replay_bytes, uint32_t nv, uint32_t nb,
                                   size_t *out_len)
{
    size_t moff = obf && is_smax ? SMAC_SAV_MAP_OFFSET_SMAX_MP :
                  is_smax ? SMAC_SAV_MAP_OFFSET_SMAX : SMAC_SAV_MAP_OFFSET_SMAC;
    size_t base_size = is_smax ? SMAC_SAV_BASE_BYTES_SMAX : SMAC_SAV_BASE_BYTES_SMAC;
    size_t replay = moff + map_bytes(ax, ay, abs_x, abs_y) + SMAC_SAV_POST_MAP_FIXED_BYTES;
    size_t cont = replay + 4 + (obf ? 0 : replay_bytes);
    size_t proto = cont + SMAC_SAV_CONTINENT_COUNT * SMAC_SAV_CONTINENT_BYTES;
    size_t veh = proto + SMAC_SAV_PROTOTYPE_BLOCK_BYTES;
    size_t base = veh + nv * SMAC_SAV_VEH_BYTES;
    size_t tail = base + nb * base_size;
    *out_len = tail + SMAC_SAV_TAIL_CORE_BYTES + SMAC_SAV_TAIL_FOOTER_BYTES +
               (has_hist ? SMAC_SAV_TAIL_HISTORY_BYTES : 0) +
               (has_sc_path ? SMAC_SAV_SCENARIO_PATH_BYTES : 0) +
               (is_smax ? SMAC_SAV_TAIL_SMAX_EXTRA_BYTES : 0);
    uint8_t *data = calloc(*out_len + 1, 1);
    CHECK(data != NULL);
    memcpy(data, "TERRAN\0\x1a", SMAC_SAV_MAGIC_LEN);
    put32(data + 8, 86);
    if (is_smax) {
        const char *path = obf ? "saves\\rel.sav" : "C:\\\xDC" "bung\\s.sav";
        uint8_t *p = data + SMAC_SAV_HEADER_PREFIX_BYTES;
        size_t path_bytes = strlen(path) + 1;
        for (size_t i = 0; i < path_bytes; ++i) {
            p[2 * i] = (uint8_t)path[i];
            p[2 * i + 1] = 0;
        }
    }
    uint8_t *h = data + (is_smax ? SMAC_SAV_SMAX_HEADER_SHIFT : 0);
    put32(h + 12, 0x12345678);
    put32(h + 16, 2u | (has_hist ? SMAC_SAV_RULES_HISTORY_FLAG : 0));
    put32(h + 20, 0x87654321);
    put32(h + 60, 1u | (obf ? SMAC_SAV_MP_OBFUSCATED_FLAG : 0) |
          (has_sc_path ? SMAC_SAV_SCENARIO_PATH_FLAG : 0));
    put32(h + 68, nv); put32(h + 72, nb);
    put32(h + 80, 17); put32(h + 84, 2123);
    uint8_t *m = data + moff;
    uint32_t tiles = ax * ay / 2, root = 1;
    while ((root + 1) * (root + 1) <= tiles) ++root;
    put32(m, ax); put32(m + 4, ay);
    put32(m + 8, 123);
    put32(m + 20, tiles); put32(m + 24, root);
    put32(m + 32, 1);
    put32(m + 36, 1); put32(m + 40, 1);
    memcpy(m + 44, "Mark0", sizeof("Mark0"));
    put32(m + 2596, abs_x); put32(m + 2600, abs_y);
    put32(m + 2604, (abs_x + 1) / 2 * abs_y);
    m[SMAC_MAP_EMBEDDED_HEADER_BYTES] = 0x60;
    m[map_bytes(ax, ay, abs_x, abs_y) - 1] = 0x5a;
    if (!obf) {
        uint8_t *f = m - SMAC_SAV_MFACTION_BEFORE_MAP;
        memcpy(f, "FAC_A", sizeof("FAC_A"));
        memcpy(f + 24, "Key0", sizeof("Key0"));
        memcpy(f + 48, "Leader0", sizeof("Leader0"));
        memcpy(f + 72, "Title0", sizeof("Title0"));
        memcpy(f + 896, "Group0", sizeof("Group0"));
        put32(data + replay, replay_bytes);
        data[cont] = 0x53;
        for (unsigned i = 0; i < SMAC_SAV_PROTOTYPE_COUNT; ++i) {
            uint8_t *p = data + proto + i * SMAC_SAV_PROTOTYPE_BYTES;
            snprintf((char *)p, 32, "Proto%u", i);
            put32(p + 32, 0x10203040);
            memcpy(p + 36, "\1\2\3\4\5\6\7", 7);
            p[50] = p[51] = 0xff;
        }
        for (uint32_t i = 0; i < nv; ++i) {
            uint8_t *v = data + veh + i * SMAC_SAV_VEH_BYTES;
            v[0] = (uint8_t)(i % 2);
            put32(v + 4, 0x12345678);
            v[8] = 0x34; v[9] = 0x12; v[10] = 7; v[14] = 1; v[17] = 3;
            v[46] = v[47] = i % 2 ? 0 : 0xff;
        }
        for (uint32_t i = 0; i < nb; ++i) {
            uint8_t *b = data + base + i * base_size;
            b[0] = b[2] = (uint8_t)(i % 2);
            b[4] = 1; b[5] = 2; b[6] = 3;
            snprintf((char *)b + 19, SMAC_SAV_BASE_NAME_BYTES, "Base%" PRIu32, i);
        }
        if (has_sc_path) memcpy(data + tail, "test/scn", sizeof("test/scn"));
    }
    put32(data + *out_len - 4, 0xdeadbeef);
    return data;
}

static void check_empty_records(const smac_sav *s)
{
    for (size_t i = 0; i < COUNT(s->factions); ++i) CHECK(!s->factions[i].active);
    CHECK(s->prototypes == NULL && s->prototype_count == 0);
    CHECK(s->vehicles == NULL && s->vehicle_count == 0);
    CHECK(s->bases == NULL && s->base_count == 0);
}

static void test_synthetic_round_trip(void)
{
    static const struct { int smax, obf, sc, hist; uint32_t ax, ay, bx, by; size_t tail; } cases[] = {
        {0, 0, 0, 1, 8, 8, 4, 4, 10800}, {0, 0, 1, 1, 10, 6, 5, 3, 11056},
        {0, 0, 1, 0, 8, 8, 4, 4, 912},   {1, 0, 0, 1, 8, 8, 4, 4, 10832},
        {1, 1, 0, 1, 8, 8, 4, 4, 0}
    };
    smac_sav s = {0};
    for (size_t i = 0; i < COUNT(cases); ++i) {
        int smax = cases[i].smax, obf = cases[i].obf, sc = cases[i].sc, hist = cases[i].hist;
        const smac_sav_variant variant = smax ? SMAC_SAV_VARIANT_SMAX : SMAC_SAV_VARIANT_SMAC;
        const smac_sav_variant rejected[] = {
            smax ? SMAC_SAV_VARIANT_SMAC : SMAC_SAV_VARIANT_SMAX, (smac_sav_variant)99
        };
        uint32_t ax = cases[i].ax, ay = cases[i].ay, bx = cases[i].bx, by = cases[i].by;
        size_t len;
        uint8_t *data = build_synthetic_sav(smax, obf, sc, hist, ax, ay, bx, by, 16, 2, 2, &len);
        const size_t moff = smax ? (obf ? SMAC_SAV_MAP_OFFSET_SMAX_MP : SMAC_SAV_MAP_OFFSET_SMAX) :
                                   SMAC_SAV_MAP_OFFSET_SMAC;
        smac_sav_header hdr = {0};
        CHECK(smac_sav_peek_header(data, len, variant, &hdr) == 0);
        CHECK(hdr.version == 86 && hdr.is_smax == smax && hdr.is_obfuscated_multiplayer == obf);
        CHECK(hdr.has_scenario_path == sc && hdr.has_history_block == hist);
        CHECK(hdr.turn_current == 17 && hdr.year_current == 2123);
        CHECK(hdr.declared_vehicles == 2 && hdr.declared_bases == 2);
        CHECK(hdr.map_axis_x == ax && hdr.map_axis_y == ay && hdr.map_landmark_count == 1);
        CHECK(hdr.map_end_offset == moff + map_bytes(ax, ay, bx, by));
        smac_sav_header prefix_hdr = {0};
        CHECK(smac_sav_peek_header(data, hdr.map_end_offset, variant, &prefix_hdr) == 0);
        CHECK(prefix_hdr.version == hdr.version && prefix_hdr.is_smax == hdr.is_smax &&
              prefix_hdr.is_obfuscated_multiplayer == hdr.is_obfuscated_multiplayer);
        CHECK(prefix_hdr.has_scenario_path == hdr.has_scenario_path &&
              prefix_hdr.has_history_block == hdr.has_history_block);
        CHECK(prefix_hdr.game_flags == hdr.game_flags && prefix_hdr.game_rules == hdr.game_rules &&
              prefix_hdr.game_more_rules == hdr.game_more_rules &&
              prefix_hdr.scenario_flags == hdr.scenario_flags);
        CHECK(prefix_hdr.declared_vehicles == hdr.declared_vehicles &&
              prefix_hdr.declared_bases == hdr.declared_bases);
        CHECK(prefix_hdr.turn_current == hdr.turn_current && prefix_hdr.year_current == hdr.year_current);
        CHECK(prefix_hdr.map_axis_x == hdr.map_axis_x && prefix_hdr.map_axis_y == hdr.map_axis_y &&
              prefix_hdr.map_landmark_count == hdr.map_landmark_count &&
              prefix_hdr.map_end_offset == hdr.map_end_offset);
        unsigned char saved_prefix_hdr[sizeof(prefix_hdr)];
        memcpy(saved_prefix_hdr, &prefix_hdr, sizeof(prefix_hdr));
        CHECK(smac_sav_peek_header(data, hdr.map_end_offset - 1, variant, &prefix_hdr) != 0);
        CHECK(memcmp(saved_prefix_hdr, &prefix_hdr, sizeof(prefix_hdr)) == 0);
        unsigned char saved_sav[sizeof(s)];
        memcpy(saved_sav, &s, sizeof(s));
        for (size_t j = 0; j < COUNT(rejected); ++j) {
            CHECK(smac_sav_peek_header(data, len, rejected[j], &prefix_hdr) != 0);
            CHECK(memcmp(saved_prefix_hdr, &prefix_hdr, sizeof(prefix_hdr)) == 0);
            CHECK(smac_sav_decode(data, len, rejected[j], &s) != 0);
            CHECK(memcmp(saved_sav, &s, sizeof(s)) == 0);
        }
        if (obf) {
            unsigned char saved[sizeof(s)];
            memcpy(saved, &s, sizeof(s));
            CHECK(smac_sav_decode(data, len, variant, &s) != 0);
            CHECK(memcmp(saved, &s, sizeof(s)) == 0);
            const size_t flag_offset = SMAC_SAV_SMAX_HEADER_SHIFT + 60;
            uint8_t saved_flags = data[flag_offset];
            data[flag_offset] ^= SMAC_SAV_SCENARIO_PATH_FLAG;
            CHECK(smac_sav_peek_header(data, len, variant, &hdr) == 0);
            CHECK(hdr.has_scenario_path == 1);
            data[flag_offset] = saved_flags;
            free(data);
            continue;
        }
        CHECK(smac_sav_decode(data, len, variant, &s) == 0);
        CHECK(s.version == 86 && s.is_smax == smax);
        CHECK(s.has_scenario_path == sc && s.has_history_block == hist);
        CHECK(s.game_flags == 0x12345678 && s.game_more_rules == 0x87654321);
        CHECK(s.game_rules == (hist ? 0x4002u : 2u));
        CHECK(s.scenario_flags == (1u | (sc ? 0x40u : 0)));
        CHECK(s.turn_current == 17 && s.year_current == 2123 && s.footer_tail_u32 == 0xdeadbeefu);
        CHECK(s.declared_vehicles == 2 && s.declared_bases == 2 && s.tail_len == cases[i].tail);
        CHECK(strcmp(s.scenario_path, sc ? "test/scn" : "") == 0);
        CHECK(s.map.version == 0 && s.map.seed == 123 && s.map.axis_x == ax && s.map.axis_y == ay);
        CHECK(s.map.area_tiles == ax * ay / 2 && s.map.tile_count == s.map.area_tiles);
        CHECK(s.map.abstract_x == bx && s.map.abstract_y == by && s.map.abstract_tiles == (bx + 1) / 2 * by);
        CHECK(s.map.abstract_len == s.map.abstract_tiles && s.map.abstract_area[s.map.abstract_len - 1] == 0x5a);
        CHECK(smac_map_tile_at(&s.map, 0, 0) == s.map.tiles && s.map.tiles[0].raw[0] == 0x60);
        CHECK(s.map.landmark_count == 1 && s.map.landmarks[0].x == 1 && s.map.landmarks[0].y == 1);
        CHECK(strcmp(s.map.landmarks[0].name, "Mark0") == 0);
        CHECK(s.replay_bytes == 16u && s.continents[0].raw[0] == 0x53);
        const smac_sav_faction_meta *f = &s.factions[0];
        CHECK(f->active == 1 && strcmp(f->filename, "FAC_A") == 0 && strcmp(f->search_key, "Key0") == 0);
        CHECK(strcmp(f->leader_name, "Leader0") == 0 && strcmp(f->leader_title, "Title0") == 0);
        CHECK(strcmp(f->formal_name, "Group0") == 0);
        for (size_t j = 1; j < COUNT(s.factions); ++j) CHECK(!s.factions[j].active);
        CHECK(s.prototype_count == 512 && s.vehicle_count == 2 && s.base_count == 2);
        for (unsigned j = 0; j < s.prototype_count; ++j) {
            char name[32];
            snprintf(name, sizeof(name), "Proto%u", j);
            const smac_sav_prototype *p = &s.prototypes[j];
            CHECK(strcmp(p->name, name) == 0 && p->ability_flags == 0x10203040 && p->preq_tech == -1);
            CHECK(p->chassis_id == 1 && p->weapon_id == 2 && p->armor_id == 3 && p->reactor_id == 4);
            CHECK(p->carry_capacity == 5 && p->cost == 6 && p->plan == 7 && p->raw[51] == 0xff);
        }
        for (int j = 0; j < 2; ++j) {
            const smac_sav_vehicle *v = &s.vehicles[j];
            const smac_sav_base *b = &s.bases[j];
            CHECK(v->x == j && v->y == 0 && v->home_base_id == j - 1 && v->unit_id == 7);
            CHECK(v->state == 0x12345678 && v->flags == 0x1234 && v->faction_id == 1 && v->order == 3);
            CHECK(b->x == j && b->y == j && smac_map_tile_at(&s.map, b->x, b->y) != NULL);
            CHECK(b->faction_id == 1 && b->faction_id_former == 2 && b->pop_size == 3);
            CHECK(strcmp(b->name, j ? "Base1" : "Base0") == 0 && b->raw_len == (smax ? 308u : 304u));
        }
        if (i == 0) {
            const size_t replay = SMAC_SAV_MAP_OFFSET_SMAC + map_bytes(ax, ay, bx, by) + SMAC_SAV_POST_MAP_FIXED_BYTES;
            const size_t veh = replay + 4 + 16 + SMAC_SAV_CONTINENT_COUNT * SMAC_SAV_CONTINENT_BYTES +
                               SMAC_SAV_PROTOTYPE_BLOCK_BYTES;
            const struct { size_t off; uint8_t byte; size_t len; } failures[] = {
                {0, 0, len}, {8, 85, len}, {0, data[0], len - 1}, {0, data[0], len + 1},
                {replay, 4, len}, {veh, (uint8_t)ax, len},
                {veh + 46, 0xfe, len}, {veh + SMAC_SAV_VEH_BYTES + 46, 2, len},
                {veh + 2 * SMAC_SAV_VEH_BYTES + 5, 8, len},
                {veh + 2 * SMAC_SAV_VEH_BYTES, 1, len}, {63, 0x10, len}
            };
            unsigned char saved[sizeof(s)];
            memcpy(saved, &s, sizeof(s));
            for (size_t j = 0; j < COUNT(failures); ++j) {
                size_t off = failures[j].off;
                uint8_t old = data[off];
                data[off] = failures[j].byte;
                CHECK(smac_sav_decode(data, failures[j].len, variant, &s) != 0);
                CHECK(memcmp(saved, &s, sizeof(s)) == 0);
                CHECK(s.map.tiles[0].raw[0] == 0x60 && s.map.abstract_area[s.map.abstract_len - 1] == 0x5a);
                CHECK(strcmp(s.prototypes[511].name, "Proto511") == 0);
                CHECK(s.vehicles[1].home_base_id == 0 && strcmp(s.bases[1].name, "Base1") == 0);
                data[off] = old;
            }
            const size_t base_off = veh + 2 * SMAC_SAV_VEH_BYTES;
            uint8_t *base1 = data + base_off + SMAC_SAV_BASE_BYTES_SMAC;
            uint8_t old_x = base1[0], old_y = base1[2];
            base1[0] = base1[2] = 0;
            CHECK(smac_sav_decode(data, len, variant, &s) != 0);
            CHECK(memcmp(saved, &s, sizeof(s)) == 0);
            base1[0] = old_x;
            base1[2] = old_y;
        }
        free(data);
    }
    smac_sav_free(&s);
    check_empty_records(&s);
    CHECK(s.map.tiles == NULL && s.map.abstract_area == NULL && s.version == 0);
}

struct expected {
    uint64_t hash;
    uint32_t turn, year, nv, nb, ax, ay, lm, rb, tail;
    int smax, obf;
};

static unsigned char lower(unsigned char c) { return c >= 'A' && c <= 'Z' ? (unsigned char)(c + 'a' - 'A') : c; }

static void check_files(const char *env, const char *suffix, int sc, const struct expected *rows, size_t count)
{
    const char *root = getenv(env);
    if (!root || !*root) return;
    unsigned seen[16] = {0};
    CHECK(count <= COUNT(seen));
    smac_vfs *vfs = smac_vfs_open(root, NULL);
    CHECK(vfs != NULL);
    smac_sav s = {0};
    for (size_t i = 0; i < smac_vfs_count(vfs); ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        size_t n = strlen(path), ext = strlen(suffix), j = 0;
        if (n < ext) continue;
        while (j < ext && lower((unsigned char)path[n - ext + j]) == (unsigned char)suffix[j]) ++j;
        if (j != ext) continue;
        uint64_t hash = UINT64_C(14695981039346656037);
        for (j = 0; j < n; ++j) hash = (hash ^ lower((unsigned char)path[j])) * UINT64_C(1099511628211);
        for (j = 0; j < count && rows[j].hash != hash; ++j) {}
        if (j == count) continue;
        CHECK(++seen[j] == 1);
        const struct expected *e = &rows[j];
        const smac_sav_variant variant = e->smax ? SMAC_SAV_VARIANT_SMAX : SMAC_SAV_VARIANT_SMAC;
        const smac_sav_variant opposite = e->smax ? SMAC_SAV_VARIANT_SMAC : SMAC_SAV_VARIANT_SMAX;
        uint8_t *data = NULL;
        size_t len = 0;
        CHECK(smac_vfs_read_file(vfs, path, SMAC_SAV_MAX_FILE_BYTES, &data, &len) == 0);
        smac_sav_header hdr = {0};
        CHECK(smac_sav_peek_header(data, len, opposite, &hdr) != 0);
        CHECK(smac_sav_decode(data, len, opposite, &s) != 0);
        CHECK(smac_sav_peek_header(data, len, variant, &hdr) == 0);
        CHECK(hdr.is_smax == e->smax && hdr.is_obfuscated_multiplayer == e->obf);
        CHECK(hdr.turn_current == e->turn && hdr.year_current == e->year);
        CHECK(hdr.declared_vehicles == e->nv && hdr.declared_bases == e->nb);
        CHECK(hdr.map_axis_x == e->ax && hdr.map_axis_y == e->ay && hdr.map_landmark_count == e->lm);
        if (e->obf) {
            CHECK(smac_sav_decode(data, len, variant, &s) != 0);
            CHECK(hdr.map_end_offset + e->tail == len);
            free(data);
            continue;
        }
        CHECK(smac_sav_decode(data, len, variant, &s) == 0);
        free(data);
        CHECK(s.is_smax == e->smax);
        CHECK(s.turn_current == e->turn && s.year_current == e->year && s.tail_len == e->tail);
        CHECK(s.declared_vehicles == e->nv && s.declared_bases == e->nb && s.replay_bytes == e->rb);
        CHECK(s.map.axis_x == e->ax && s.map.axis_y == e->ay && s.map.landmark_count == e->lm);
        CHECK(s.has_scenario_path == sc && s.vehicle_count == e->nv && s.base_count == e->nb);
        if (sc) CHECK(s.scenario_path[0] && s.prototype_count == 512 && s.prototypes[0].name[0]);
        else for (size_t k = 0; k < COUNT(s.factions); ++k) CHECK(s.factions[k].active == 1);
        for (size_t k = 0; k < s.base_count; ++k)
            CHECK(smac_map_tile_at(&s.map, s.bases[k].x, s.bases[k].y) != NULL);
    }
    for (size_t j = 0; j < count; ++j) CHECK(seen[j] == 1);
    smac_sav_free(&s);
    smac_vfs_close(vfs);
}
static void test_owner_scenarios(void)
{
    static const struct expected rows[] = {
        {UINT64_C(0x4daa696b64e98713),13,2113,7,4,48,48,0,88,11056,0,0}, {UINT64_C(0xc17d7d0808d0da2c),69,2113,9,6,48,48,0,104,11056,0,0},
        {UINT64_C(0xa157a7c377437ade),12,2113,4,2,48,48,0,72,11056,0,0}, {UINT64_C(0x0280c384d7e34d52),50,0,10,4,80,80,1,32,11056,0,0},
        {UINT64_C(0x25c64b23a1b880fe),1,0,64,21,64,64,2,168,11056,0,0}, {UINT64_C(0xf19e4b71a09d4358),1,2101,40,12,64,64,1,96,11056,0,0},
        {UINT64_C(0x29ac60eb4617ae38),0,2151,16,8,48,48,4,176,912,0,0}, {UINT64_C(0x13256dc00ac0c816),1,2151,16,8,48,48,4,176,11056,0,0},
        {UINT64_C(0x2f90ff7cf471a5b7),1,0,42,17,48,48,0,136,11056,0,0}, {UINT64_C(0x8fe03785baa4e3a5),1,0,41,17,48,48,0,136,912,0,0},
        {UINT64_C(0xbcad649dcefd9de4),1,2101,105,24,48,48,3,192,912,0,0}, {UINT64_C(0xde30ac56191d0464),1,2101,90,24,48,48,3,192,11056,0,0},
        {UINT64_C(0x7410f52659e155d2),1,2101,62,20,48,48,0,416,11056,0,0}, {UINT64_C(0x6760cce0aa65f4f0),1,2101,62,20,48,48,0,416,912,0,0},
        {UINT64_C(0x1aa20f945e9e7777),0,0,27,14,64,64,12,392,11056,0,0}, {UINT64_C(0xc60bcb7f83f9ac47),115,2109,30,11,48,48,6,184,11056,0,0}
    };
    check_files("SMAC_OWNER_DIR", ".sc", 1, rows, COUNT(rows));
}
static void test_fixture_saves(void)
{
    static const struct expected rows[] = {
        {UINT64_C(0x60062f525328191f),1,2101,7,7,48,48,4,56,10800,0,0}, {UINT64_C(0xb9368da074fbe003),2,2102,9,7,48,48,4,56,10800,0,0},
        {UINT64_C(0x9fbd887fe1cb8e20),1,2101,12,4,80,80,12,80,10832,1,0}, {UINT64_C(0x28790a1727b1b49e),2,2102,13,4,80,80,12,80,10832,1,0},
        {UINT64_C(0xe07e43f49dbd7f93),1,2101,19,7,48,48,3,0,74212,1,1}, {UINT64_C(0xd2426598186a9f48),1,2101,19,7,48,48,3,0,74212,1,1}
    };
    check_files("SMAC_FIXTURE_DIR", ".sav", 0, rows, COUNT(rows));
}

int main(void)
{
    test_synthetic_round_trip();
    test_owner_scenarios();
    test_fixture_saves();
    return EXIT_SUCCESS;
}
