/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "core/rng.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t ax, ay;
    size_t count;
    uint8_t *alt, *rock, *rain, *region;
    uint32_t *items;
    uint16_t *lm;
} gen_grid;

static size_t tile_idx(uint32_t ax, int32_t x, int32_t y)
{
    return (size_t)y * (ax / 2u) + (uint32_t)x / 2u;
}

static int32_t wrap_x(uint32_t ax, int32_t x)
{
    x %= (int32_t)ax;
    return x < 0 ? x + (int32_t)ax : x;
}

static int grid_step(uint32_t ax, uint32_t ay, int32_t x, int32_t y,
                     unsigned dir, int32_t *ox, int32_t *oy)
{
    static const int8_t offsets[8][2] = {
        {0,-2}, {1,-1}, {2,0}, {1,1}, {0,2}, {-1,1}, {-2,0}, {-1,-1}
    };
    y += offsets[dir][1];
    if (y < 0 || (uint32_t)y >= ay) return -1;
    *ox = wrap_x(ax, x + offsets[dir][0]);
    *oy = y;
    return 0;
}

static int32_t grid_dist(uint32_t ax, int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
    int32_t dx = abs(wrap_x(ax, x1) - wrap_x(ax, x2));
    if (dx > (int32_t)ax / 2) dx = (int32_t)ax - dx;
    return (dx + abs(y1 - y2)) / 2;
}

static int resolve_dims(const smac_rules *r, const smac_world_gen_opts *o,
                        uint32_t *ax, uint32_t *ay)
{
    static const uint8_t sizes[][2] = {{24,48}, {32,64}, {40,80}, {44,90}, {64,128}};
    if (o && (o->ocean_level > 2 || o->erosion_level > 2 || o->cloud_cover > 2 ||
              o->native_life > 2 || o->difficulty >= SMAC_RULES_DIFF_LEVELS ||
              (o->game_rules & ~(uint32_t)SMAC_RULE_VALID_MASK))) return -1;
    if (o && (o->axis_x || o->axis_y)) {
        *ax = o->axis_x;
        *ay = o->axis_y;
    } else if (r && r->world_sizes && r->world_size_count) {
        size_t idx = o ? o->world_size_idx : (r->world_size_count > 2 ? 2u : 0u);
        if (idx >= r->world_size_count) return -1;
        int32_t w = r->world_sizes[idx].width, h = r->world_sizes[idx].height;
        if (w < 8 || w > SMAC_MAP_MAX_AXIS / 2 || h < 16 || h > SMAC_MAP_MAX_AXIS) return -1;
        *ax = (uint32_t)w * 2u;
        *ay = (uint32_t)h;
    } else {
        unsigned idx = o ? o->world_size_idx : 2u;
        if (idx >= sizeof(sizes) / sizeof(sizes[0])) return -1;
        *ax = sizes[idx][0] * 2u;
        *ay = sizes[idx][1];
    }
    return *ax >= 16 && *ax <= SMAC_MAP_MAX_AXIS && !(*ax % 2u) &&
           *ay >= 16 && *ay <= SMAC_MAP_MAX_AXIS ? 0 : -1;
}

static int gen_continents_and_relief(gen_grid *g, smac_rng *rng, const smac_rules *r,
                                     const smac_world_gen_opts *o)
{
    unsigned ocean = o ? o->ocean_level : 1, erosion = o ? o->erosion_level : 1;
    unsigned clouds = o ? o->cloud_cover : 1;
    size_t width = g->ax / 2u, land = g->count * (3u - ocean) / 5u;
    size_t min_land = g->count / 8 < 32 ? (g->count < 32 ? g->count : 32) : g->count / 8;
    if (land < min_land) land = min_land;
    size_t *queue = malloc(g->count * sizeof(*queue));
    if (!queue) return -1;

    unsigned size = o ? o->world_size_idx : 2u;
    int32_t ratio = r && r->has_worldbuilder && size < 5
                  ? r->worldbuilder.continent_ratios[size] : 0;
    int32_t spacing = (int32_t)(width / (ratio > 0 && ratio < 8 ? (unsigned)ratio + 2u : 6u));
    size_t tail = 0;
    memset(g->region, 0, g->count);
    for (unsigned attempt = 0; attempt < 96 && tail < 8 && tail < land; ++attempt) {
        size_t i = smac_rng_below(rng, (uint32_t)g->count);
        int32_t y = (int32_t)(i / width), x = (int32_t)(2 * (i % width)) + (y & 1);
        if (g->region[i]) continue;
        size_t j = 0;
        for (; j < tail; ++j) {
            int32_t sy = (int32_t)(queue[j] / width);
            int32_t sx = (int32_t)(2 * (queue[j] % width)) + (sy & 1);
            if (grid_dist(g->ax, x, y, sx, sy) < spacing) break;
        }
        if (j == tail) {
            queue[tail++] = i;
            g->region[i] = (uint8_t)tail;
        }
    }
    for (size_t head = 0; tail < land; ++head) {
        size_t i = queue[head];
        int32_t y = (int32_t)(i / width), x = (int32_t)(2 * (i % width)) + (y & 1);
        unsigned first = smac_rng_below(rng, 8);
        for (unsigned d = 0; d < 8 && tail < land; ++d) {
            int32_t nx, ny;
            if (grid_step(g->ax, g->ay, x, y, (first + d) % 8u, &nx, &ny)) continue;
            size_t j = tile_idx(g->ax, nx, ny);
            if (g->region[j]) continue;
            g->region[j] = g->region[i];
            queue[tail++] = j;
        }
    }

    /* Search inland from the sea to find outlets, including across level terrain. */
    tail = 0;
    memset(g->rock, 0xff, g->count);
    for (size_t i = 0; i < g->count; ++i) {
        g->alt[i] = g->region[i] ? 3 + smac_rng_below(rng, 4 - erosion)
                                : smac_rng_below(rng, 3);
        if (!g->region[i]) queue[tail++] = i;
    }
    for (size_t head = 0; head < tail; ++head) {
        size_t i = queue[head];
        int32_t y = (int32_t)(i / width), x = (int32_t)(2 * (i % width)) + (y & 1);
        for (unsigned d = 0; d < 8; ++d) {
            int32_t nx, ny;
            if (grid_step(g->ax, g->ay, x, y, d, &nx, &ny)) continue;
            size_t j = tile_idx(g->ax, nx, ny);
            if (!g->region[j] || g->alt[j] < g->alt[i] || g->rock[j] != 0xff) continue;
            g->rock[j] = (uint8_t)((d + 4) % 8);
            queue[tail++] = j;
        }
    }

    static const unsigned river_rates[] = {1, 3, 6};
    size_t rivers = river_rates[clouds] * (1 + g->count / 3200);
    size_t start = smac_rng_below(rng, (uint32_t)g->count);
    for (size_t n = 0; n < g->count && rivers; ++n) {
        size_t i = (start + n) % g->count;
        if (g->alt[i] < 5 - (erosion == 2) || g->rock[i] == 0xff ||
            (g->items[i] & SMAC_ITEM_RIVER)) continue;
        --rivers;
        g->items[i] |= SMAC_ITEM_RIVER_SRC;
        while (g->region[i] && !(g->items[i] & SMAC_ITEM_RIVER)) {
            int32_t y = (int32_t)(i / width), x = (int32_t)(2 * (i % width)) + (y & 1);
            int32_t nx, ny;
            g->items[i] |= SMAC_ITEM_RIVER;
            if (grid_step(g->ax, g->ay, x, y, g->rock[i], &nx, &ny)) break;
            i = tile_idx(g->ax, nx, ny);
        }
    }

    for (size_t i = 0; i < g->count; ++i) {
        int32_t y = (int32_t)(i / width), x = (int32_t)(2 * (i % width)) + (y & 1);
        unsigned relief = smac_rng_below(rng, 4) + (2 - erosion) + (g->alt[i] >= 5);
        g->rock[i] = relief >= 5 ? 2 : relief >= 2 ? 1 : 0;
        int32_t latitude = abs(2 * y - ((int32_t)g->ay - 1));
        int32_t wet = 3 - 3 * latitude / (int32_t)g->ay + (int32_t)clouds - 2;
        size_t west = tile_idx(g->ax, wrap_x(g->ax, x - 2), y);
        if (g->alt[west] >= 5 && g->alt[i] < g->alt[west]) --wet;
        g->rain[i] = wet >= 2 ? 0x80 : wet == 1 ? 0x40 : 0;
    }
    free(queue);
    return 0;
}

static void place_features_and_landmarks(gen_grid *g, smac_rng *rng, const smac_rules *r,
                                         const smac_world_gen_opts *o, smac_map *map)
{
    unsigned native = o ? o->native_life : 1;
    static const unsigned fungus_pct[] = {4, 10, 20};
    for (size_t i = 0; i < g->count; ++i)
        if (!(g->items[i] & SMAC_ITEM_RIVER) && smac_rng_below(rng, 100) < fungus_pct[native])
            g->items[i] |= SMAC_ITEM_FUNGUS;
    for (size_t i = 0; i < g->count; ++i)
        if (g->alt[i] > SMAC_MAP_SEA_LEVEL_MAX &&
            !(g->items[i] & (SMAC_ITEM_FUNGUS | SMAC_ITEM_RIVER)) &&
            g->rain[i] >= 0x40 && smac_rng_below(rng, 100) < 20)
            g->items[i] |= SMAC_ITEM_FOREST;
    for (size_t i = 0; i < g->count; ++i) {
        uint32_t *items = &g->items[i];
        int land = g->alt[i] > SMAC_MAP_SEA_LEVEL_MAX;
        if (land && !(*items & (SMAC_ITEM_FUNGUS | SMAC_ITEM_FOREST | SMAC_ITEM_RIVER)) &&
            smac_rng_below(rng, 64) == 0) *items |= SMAC_ITEM_MONOLITH;
        if (!(*items & (SMAC_ITEM_MONOLITH | SMAC_ITEM_FOREST)) &&
            smac_rng_below(rng, 36) == 0) *items |= SMAC_ITEM_SUPPLY_POD;
        if (!(*items & (SMAC_ITEM_MONOLITH | SMAC_ITEM_SUPPLY_POD)) &&
            !(land && (*items & SMAC_ITEM_FUNGUS)) && smac_rng_below(rng, 32) == 0)
            *items |= SMAC_ITEM_NUTRIENT_RES << smac_rng_below(rng, 3);
    }

    if (o && o->no_landmarks) return;
    size_t width = g->ax / 2u;
    int32_t min_dist = g->count >= 2000 ? 6 : 3;
    unsigned lm_limit = (r && r->is_expansion) ? 16u : 12u;
    for (unsigned k = 0; k < lm_limit; ++k) {
        uint16_t bit = (uint16_t)(UINT16_C(1) << k);
        int want_sea = k == 4 || k == 7 || k == 10 || k == 15;
        size_t start = smac_rng_below(rng, (uint32_t)g->count);
        for (size_t n = 0; n < g->count; ++n) {
            size_t i = (start + n) % g->count;
            if ((g->alt[i] <= SMAC_MAP_SEA_LEVEL_MAX) != want_sea || g->lm[i]) continue;
            int32_t y = (int32_t)(i / width), x = (int32_t)(2 * (i % width)) + (y & 1);
            uint32_t j = 0;
            for (; j < map->landmark_count; ++j)
                if (grid_dist(g->ax, x, y, map->landmarks[j].x, map->landmarks[j].y) < min_dist)
                    break;
            if (j != map->landmark_count) continue;

            g->lm[i] |= bit;
            for (unsigned d = 1; d < 8; d += 2) {
                int32_t nx, ny;
                if (grid_step(g->ax, g->ay, x, y, d, &nx, &ny)) continue;
                size_t ni = tile_idx(g->ax, nx, ny);
                if ((g->alt[ni] <= SMAC_MAP_SEA_LEVEL_MAX) == want_sea) g->lm[ni] |= bit;
            }
            if (k == 1) { g->alt[i] = 6; g->rock[i] = 2; }
            if (k == 2) g->rain[i] = 0x80;
            if (k == 4) g->items[i] |= SMAC_ITEM_FUNGUS;
            if (k == 5) {
                g->items[i] &= ~(SMAC_ITEM_FOREST | SMAC_ITEM_RIVER);
                g->items[i] |= SMAC_ITEM_MONOLITH;
            }
            if (k == 6) { g->rain[i] = 0; g->rock[i] = 0; }
            if (k == 8) { g->alt[i] = 5; g->rock[i] = 0; }
            if (k == 9 || k == 11) g->rock[i] = 2;
            if (k == 12) {
                uint32_t clear = SMAC_ITEM_FARM | SMAC_ITEM_ENRICHER | SMAC_ITEM_MINE |
                    SMAC_ITEM_SOLAR | SMAC_ITEM_FOREST | SMAC_ITEM_FUNGUS |
                    SMAC_ITEM_MONOLITH | SMAC_ITEM_CONDENSER | SMAC_ITEM_MIRROR |
                    SMAC_ITEM_SUPPLY_POD | SMAC_ITEM_BONUS_RES;
                g->items[i] = (g->items[i] & ~clear) | SMAC_ITEM_BOREHOLE;
                unsigned placed = 0;
                for (unsigned d = 1; d < 8 && placed < 2; d += 2) {
                    int32_t nx, ny;
                    if (grid_step(g->ax, g->ay, x, y, d, &nx, &ny)) continue;
                    size_t ni = tile_idx(g->ax, nx, ny);
                    if (g->alt[ni] > SMAC_MAP_SEA_LEVEL_MAX &&
                        !(g->items[ni] & (SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE))) {
                        g->items[ni] = (g->items[ni] & ~clear) | SMAC_ITEM_BOREHOLE;
                        ++placed;
                    }
                }
            }
            if (k == 13)
                g->items[i] &= ~(SMAC_ITEM_FUNGUS | SMAC_ITEM_FOREST |
                                 SMAC_ITEM_BOREHOLE | SMAC_ITEM_MONOLITH);
            if (k == 14) {
                g->items[i] &= ~(SMAC_ITEM_FOREST | SMAC_ITEM_MONOLITH |
                                 SMAC_ITEM_BOREHOLE | SMAC_ITEM_BONUS_RES);
                g->items[i] |= SMAC_ITEM_SUPPLY_POD;
                unsigned placed = 0;
                for (unsigned d = 1; d < 8 && placed < 2; d += 2) {
                    int32_t nx, ny;
                    if (grid_step(g->ax, g->ay, x, y, d, &nx, &ny)) continue;
                    size_t ni = tile_idx(g->ax, nx, ny);
                    if (g->alt[ni] > SMAC_MAP_SEA_LEVEL_MAX &&
                        !(g->items[ni] & (SMAC_ITEM_MONOLITH | SMAC_ITEM_BOREHOLE |
                                          SMAC_ITEM_BONUS_RES))) {
                        g->items[ni] &= ~SMAC_ITEM_FOREST;
                        g->items[ni] |= SMAC_ITEM_SUPPLY_POD;
                        ++placed;
                    }
                }
            }

            smac_map_landmark *lm = &map->landmarks[map->landmark_count++];
            lm->x = x;
            lm->y = y;
            if (r && r->natural_landmarks && k < r->natural_landmark_count &&
                r->natural_landmarks[k].name[0])
                snprintf(lm->name, sizeof(lm->name), "%.*s", (int)(sizeof(lm->name) - 1),
                         r->natural_landmarks[k].name);
            else
                snprintf(lm->name, sizeof(lm->name), "Landmark %u", k + 1u);
            break;
        }
    }
}

static uint8_t contour_sample(const gen_grid *g, size_t i, uint64_t seed)
{
    static const uint8_t low[] = {12, 26, 42, 62, 82, 102, 122, 142};
    static const uint8_t span[] = {1, 11, 16, 15, 15, 15, 15, 15};
    unsigned alt = g->alt[i];
    uint32_t h = (uint32_t)i ^ (uint32_t)seed ^ (uint32_t)(seed >> 32);
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    return (uint8_t)(low[alt] + h % span[alt]);
}

static uint8_t smooth_contour(const gen_grid *g, size_t i, uint64_t seed)
{
    unsigned alt = g->alt[i];
    unsigned sum = 2u * contour_sample(g, i, seed), weight = 2;
    int32_t y = (int32_t)(i / (g->ax / 2u));
    int32_t x = 2 * (int32_t)(i % (g->ax / 2u)) + (y & 1);
    /* Same-band cardinal samples preserve sea level and altitude boundaries. */
    for (unsigned dir = 0; dir < 8; dir += 2) {
        int32_t nx, ny;
        if (grid_step(g->ax, g->ay, x, y, dir, &nx, &ny)) continue;
        size_t n = tile_idx(g->ax, nx, ny);
        if (g->alt[n] != alt) continue;
        sum += contour_sample(g, n, seed);
        ++weight;
    }
    return (uint8_t)((sum + weight / 2u) / weight);
}

int smac_map_generate(const smac_rules *rules, const smac_world_gen_opts *opts,
                      uint64_t seed, smac_map *out_map)
{
    uint32_t ax, ay;
    if (!out_map || resolve_dims(rules, opts, &ax, &ay)) return -1;
    size_t count = (size_t)(ax / 2u) * ay;
    gen_grid g = { .ax = ax, .ay = ay, .count = count };
    smac_map tmp = { .version = SMAC_MAP_VERSION, .axis_x = ax, .axis_y = ay,
                     .seed = 0, .tile_count = count };
    g.alt = malloc(count);
    g.rock = malloc(count);
    g.rain = malloc(count);
    g.region = malloc(count);
    g.items = calloc(count, sizeof(*g.items));
    g.lm = calloc(count, sizeof(*g.lm));
    tmp.tiles = calloc(count, sizeof(*tmp.tiles));

    smac_rng rng;
    smac_rng_seed(&rng, seed ? seed : 1u);
    int rc = -1;
    if (!g.alt || !g.rock || !g.rain || !g.region || !g.items || !g.lm || !tmp.tiles ||
        gen_continents_and_relief(&g, &rng, rules, opts)) goto done;
    place_features_and_landmarks(&g, &rng, rules, opts, &tmp);
    for (size_t i = 0; i < count; ++i) {
        uint8_t *raw = tmp.tiles[i].raw;
        uint8_t rain_bits = g.rain[i] >= 0x80u ? 2u : g.rain[i] >= 0x40u ? 1u : 0u;
        raw[0] = (uint8_t)((g.alt[i] << 5) | (rain_bits << 3));
        raw[1] = smooth_contour(&g, i, seed);
        raw[3] = g.region[i];
        raw[5] = (uint8_t)((g.rock[i] & 3u) << 6);
        raw[6] = g.rain[i];
        raw[7] = 0xFFu;
        for (unsigned b = 0; b < 4; ++b) raw[8 + b] = (uint8_t)(g.items[i] >> (8u * b));
        raw[12] = (uint8_t)g.lm[i];
        raw[13] = (uint8_t)(g.lm[i] >> 8);
    }
    smac_map_free(out_map);
    *out_map = tmp;
    rc = 0;

done:
    free(g.alt);
    free(g.rock);
    free(g.rain);
    free(g.region);
    free(g.items);
    free(g.lm);
    if (rc) smac_map_free(&tmp);
    return rc;
}

int smac_world_init_generated(smac_world *w, const smac_rules *rules,
                              const smac_world_gen_opts *opts, uint64_t seed,
                              uint8_t human_faction_mask)
{
    if (!w || !rules) return -1;
    smac_map map = {0};
    if (smac_map_generate(rules, opts, seed, &map)) return -1;
    smac_world tmp = {0};
    int rc = smac_sim_init_from_map_roster(&tmp, rules, &map, seed, human_faction_mask,
                                           (opts && opts->has_faction_roster) ? opts->faction_roster : NULL);
    smac_map_free(&map);
    if (rc) {
        smac_world_free(&tmp);
        return -1;
    }
    tmp.native_life_bias = opts ? (int8_t)((int)opts->native_life - 1) : 0;
    uint8_t diff = opts ? opts->difficulty : 2;
    for (unsigned f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (tmp.factions[f].active) tmp.factions[f].difficulty = diff;
    tmp.game_rules = (opts && opts->game_rules) ? opts->game_rules : SMAC_RULE_DEFAULT_VICTORY;
    smac_world_free(w);
    *w = tmp;
    return 0;
}
