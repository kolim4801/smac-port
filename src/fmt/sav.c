/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/sav.h"

#include <stdlib.h>
#include <string.h>

static uint16_t read_u16le(const uint8_t *p)
{
    return (uint16_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8));
}

static int16_t read_i16le(const uint8_t *p)
{
    uint16_t bits = read_u16le(p);
    int16_t value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static uint32_t read_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t read_i32le(const uint8_t *p)
{
    uint32_t bits = read_u32le(p);
    int32_t value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static void copy_cstr(char *dst, const uint8_t *src, size_t max_bytes)
{
    size_t n = 0;
    while (n < max_bytes && src[n] != 0u) {
        ++n;
    }
    memcpy(dst, src, n);
    memset(dst + n, 0, max_bytes - n + 1u);
}

static int checked_add(size_t a, size_t b, size_t *out)
{
    if (b > SIZE_MAX - a) {
        return -1;
    }
    *out = a + b;
    return 0;
}

static int checked_mul(size_t a, size_t b, size_t *out)
{
    if (a != 0u && b > SIZE_MAX / a) {
        return -1;
    }
    *out = a * b;
    return 0;
}

void smac_sav_free(smac_sav *sav)
{
    if (sav != NULL) {
        smac_map_free(&sav->map);
        free(sav->prototypes);
        free(sav->vehicles);
        free(sav->bases);
        *sav = (smac_sav){0};
    }
}

static void decode_factions(const uint8_t *p, smac_sav *sav)
{
    for (size_t i = 0; i < SMAC_SAV_MAX_FACTIONS; ++i, p += SMAC_SAV_MFACTION_STRIDE) {
        smac_sav_faction_meta *f = &sav->factions[i];
        copy_cstr(f->filename, p, SMAC_SAV_FACTION_NAME_BYTES);
        copy_cstr(f->search_key, p + 24u, SMAC_SAV_FACTION_NAME_BYTES);
        copy_cstr(f->leader_name, p + 48u, SMAC_SAV_FACTION_NAME_BYTES);
        copy_cstr(f->leader_title, p + 72u, SMAC_SAV_FACTION_NAME_BYTES);
        copy_cstr(f->formal_name, p + 896u, SMAC_SAV_FACTION_FORMAL_BYTES);
        f->active = f->filename[0] != '\0' ? 1u : 0u;
    }
}

static int decode_records(const uint8_t *proto, const uint8_t *veh,
                          const uint8_t *base, size_t base_sz, smac_sav *sav)
{
    sav->prototypes = calloc(SMAC_SAV_PROTOTYPE_COUNT, sizeof(*sav->prototypes));
    if (sav->prototypes == NULL) {
        return -1;
    }
    sav->prototype_count = SMAC_SAV_PROTOTYPE_COUNT;
    for (size_t i = 0; i < sav->prototype_count; ++i, proto += SMAC_SAV_PROTOTYPE_BYTES) {
        smac_sav_prototype *p = &sav->prototypes[i];
        copy_cstr(p->name, proto, sizeof(p->name) - 1u);
        p->ability_flags = read_u32le(proto + 32u);
        p->chassis_id = proto[36];
        p->weapon_id = proto[37];
        p->armor_id = proto[38];
        p->reactor_id = proto[39];
        p->carry_capacity = proto[40];
        p->cost = proto[41];
        p->plan = proto[42];
        p->preq_tech = read_i16le(proto + 50u);
        memcpy(p->raw, proto, sizeof(p->raw));
    }

    sav->vehicle_count = sav->declared_vehicles;
    if (sav->vehicle_count != 0u) {
        sav->vehicles = calloc(sav->vehicle_count, sizeof(*sav->vehicles));
        if (sav->vehicles == NULL) {
            return -1;
        }
    }
    for (size_t i = 0; i < sav->vehicle_count; ++i, veh += SMAC_SAV_VEH_BYTES) {
        smac_sav_vehicle *v = &sav->vehicles[i];
        v->x = read_i16le(veh);
        v->y = read_i16le(veh + 2u);
        v->state = read_u32le(veh + 4u);
        v->flags = read_u16le(veh + 8u);
        v->unit_id = read_i16le(veh + 10u);
        v->faction_id = veh[14];
        v->order = veh[17];
        v->home_base_id = read_i16le(veh + 46u);
        memcpy(v->raw, veh, sizeof(v->raw));
    }

    sav->base_count = sav->declared_bases;
    if (sav->base_count != 0u) {
        sav->bases = calloc(sav->base_count, sizeof(*sav->bases));
        if (sav->bases == NULL) {
            return -1;
        }
    }
    for (size_t i = 0; i < sav->base_count; ++i, base += base_sz) {
        smac_sav_base *b = &sav->bases[i];
        b->x = read_i16le(base);
        b->y = read_i16le(base + 2u);
        b->faction_id = base[4];
        b->faction_id_former = base[5];
        b->pop_size = base[6];
        b->event_flags = read_u32le(base + 52u);
        b->is_objective = (uint8_t)((b->event_flags & (uint32_t)SMAC_SAV_BASE_OBJECTIVE_FLAG) != 0u);
        copy_cstr(b->name, base + 19u, SMAC_SAV_BASE_NAME_BYTES);
        memcpy(b->raw, base, base_sz);
        b->raw_len = base_sz;
    }
    return 0;
}

static int validate_embedded_map_bounds(const uint8_t *data, size_t len,
                                        uint32_t *out_ax, uint32_t *out_ay,
                                        uint32_t *out_lm, size_t *out_consumed)
{
    if (len < SMAC_MAP_EMBEDDED_HEADER_BYTES || len > SMAC_MAP_MAX_FILE_BYTES) {
        return -1;
    }

    uint32_t ax = read_u32le(data);
    uint32_t ay = read_u32le(data + 4u);
    uint32_t area = read_u32le(data + 20u);
    uint64_t root = read_u32le(data + 24u);
    uint32_t landmarks = read_u32le(data + 32u);
    if (ax < 2u || ax > SMAC_MAP_MAX_AXIS || ax % 2u != 0u ||
        ay < 2u || ay > SMAC_MAP_MAX_AXIS ||
        area < 2u || area != ((uint64_t)ax * ay) / 2u ||
        root > area || root * root > area ||
        (root + 1u) * (root + 1u) <= area ||
        landmarks > SMAC_MAP_MAX_LANDMARKS) {
        return -1;
    }

    for (size_t i = 0; i < landmarks; ++i) {
        const uint8_t *landmark = data + 36u + i * 40u;
        int32_t x = read_i32le(landmark);
        int32_t y = read_i32le(landmark + 4u);
        if (x < -1 || x >= (int32_t)ax || y < -1 || y >= (int32_t)ay) {
            return -1;
        }
    }

    uint32_t abstract_x = read_u32le(data + 2596u);
    uint32_t abstract_y = read_u32le(data + 2600u);
    uint32_t abstract_tiles = read_u32le(data + 2604u);
    size_t tile_bytes;
    size_t total;
    if (abstract_x < 1u || abstract_x > ax || abstract_y < 1u || abstract_y > ay ||
        abstract_tiles < 1u || abstract_tiles > area ||
        abstract_tiles != (((uint64_t)abstract_x + 1u) / 2u) * abstract_y ||
        area > (len - SMAC_MAP_EMBEDDED_HEADER_BYTES) / SMAC_MAP_TILE_BYTES ||
        checked_mul(area, SMAC_MAP_TILE_BYTES, &tile_bytes) != 0 ||
        checked_add(SMAC_MAP_EMBEDDED_HEADER_BYTES, tile_bytes, &total) != 0 ||
        checked_add(total, abstract_tiles, &total) != 0 || total > len) {
        return -1;
    }

    *out_ax = ax;
    *out_ay = ay;
    *out_lm = landmarks;
    *out_consumed = total;
    return 0;
}

struct sav_layout {
    size_t moff;
    size_t map_end;
    uint32_t replay_bytes;
    size_t cont_off;
    size_t proto_off;
    size_t veh_off;
    size_t base_off;
    size_t base_sz;
    size_t tail_off;
    size_t expected_tail;
};

static int probe_prefix(const uint8_t *data, size_t len, int is_smax,
                        smac_sav_header *out_hdr, size_t *out_moff)
{
    size_t hshift = is_smax ? SMAC_SAV_SMAX_HEADER_SHIFT : 0u;
    if (len < hshift + 88u) {
        return -1;
    }

    const uint8_t *header = data + hshift;
    smac_sav_header h = {
        .version = SMAC_SAV_VERSION,
        .is_smax = (uint8_t)is_smax,
        .game_flags = read_u32le(header + 12u),
        .game_rules = read_u32le(header + 16u),
        .game_more_rules = read_u32le(header + 20u),
        .scenario_flags = read_u32le(header + 60u),
        .declared_vehicles = read_u32le(header + 68u),
        .declared_bases = read_u32le(header + 72u),
        .turn_current = read_u32le(header + 80u),
        .year_current = read_u32le(header + 84u),
    };
    if (h.declared_vehicles > SMAC_SAV_MAX_VEHICLES ||
        h.declared_bases > SMAC_SAV_MAX_BASES) {
        return -1;
    }

    h.has_history_block = (h.game_rules & SMAC_SAV_RULES_HISTORY_FLAG) != 0u;
    h.human_players_mask = (len > hshift + 100u) ? (uint8_t)(header[100] & 0xfeu) : 0u;
    h.has_scenario_path = (uint8_t)((h.scenario_flags & (uint32_t)SMAC_SAV_SCENARIO_PATH_FLAG) != 0u);
    h.is_obfuscated_multiplayer = (h.scenario_flags & SMAC_SAV_MP_OBFUSCATED_FLAG) != 0u;
    if (h.is_obfuscated_multiplayer && !is_smax) {
        return -1;
    }

    size_t moff = is_smax ? SMAC_SAV_MAP_OFFSET_SMAX : SMAC_SAV_MAP_OFFSET_SMAC;
    if (h.is_obfuscated_multiplayer) {
        moff = SMAC_SAV_MAP_OFFSET_SMAX_MP;
    }
    size_t map_consumed;
    if (len < moff ||
        validate_embedded_map_bounds(data + moff, len - moff, &h.map_axis_x,
                                     &h.map_axis_y, &h.map_landmark_count,
                                     &map_consumed) != 0) {
        return -1;
    }
    h.map_end_offset = moff + map_consumed;
    *out_hdr = h;
    if (out_moff != NULL) {
        *out_moff = moff;
    }
    return 0;
}

static int probe_plaintext(const uint8_t *data, size_t len, int is_smax,
                           smac_sav_header *out_hdr, struct sav_layout *out_lay)
{
    smac_sav_header h;
    size_t moff;
    if (probe_prefix(data, len, is_smax, &h, &moff) != 0 ||
        h.is_obfuscated_multiplayer != 0u) {
        return -1;
    }

    struct sav_layout l = {.moff = moff, .map_end = h.map_end_offset};
    size_t replay_off;
    if (checked_add(l.map_end, SMAC_SAV_POST_MAP_FIXED_BYTES, &replay_off) != 0 ||
        checked_add(replay_off, 4u, &l.cont_off) != 0 || l.cont_off > len) {
        return -1;
    }
    l.replay_bytes = read_u32le(data + replay_off);
    l.base_sz = is_smax ? SMAC_SAV_BASE_BYTES_SMAX : SMAC_SAV_BASE_BYTES_SMAC;
    size_t continent_bytes;
    size_t vehicle_bytes;
    size_t base_bytes;
    if (l.replay_bytes > SMAC_SAV_MAX_REPLAY_BYTES || l.replay_bytes % 8u != 0u ||
        checked_mul(SMAC_SAV_CONTINENT_COUNT, SMAC_SAV_CONTINENT_BYTES,
                    &continent_bytes) != 0 ||
        checked_mul(h.declared_vehicles, SMAC_SAV_VEH_BYTES, &vehicle_bytes) != 0 ||
        checked_mul(h.declared_bases, l.base_sz, &base_bytes) != 0 ||
        checked_add(l.cont_off, l.replay_bytes, &l.cont_off) != 0 ||
        checked_add(l.cont_off, continent_bytes, &l.proto_off) != 0 ||
        checked_add(l.proto_off, SMAC_SAV_PROTOTYPE_BLOCK_BYTES, &l.veh_off) != 0 ||
        checked_add(l.veh_off, vehicle_bytes, &l.base_off) != 0 ||
        checked_add(l.base_off, base_bytes, &l.tail_off) != 0 || l.tail_off > len) {
        return -1;
    }

    l.expected_tail = SMAC_SAV_TAIL_CORE_BYTES + SMAC_SAV_TAIL_FOOTER_BYTES +
        (h.has_scenario_path ? SMAC_SAV_SCENARIO_PATH_BYTES : 0u) +
        (h.has_history_block ? SMAC_SAV_TAIL_HISTORY_BYTES : 0u) +
        (is_smax ? SMAC_SAV_TAIL_SMAX_EXTRA_BYTES : 0u);
    if (len - l.tail_off != l.expected_tail) {
        return -1;
    }

    const uint8_t *veh = data + l.veh_off;
    for (size_t i = 0; i < h.declared_vehicles; ++i, veh += SMAC_SAV_VEH_BYTES) {
        int16_t x = read_i16le(veh);
        int16_t y = read_i16le(veh + 2u);
        int16_t unit_id = read_i16le(veh + 10u);
        int16_t home_base_id = read_i16le(veh + 46u);
        if (x < -1 || x >= (int32_t)h.map_axis_x ||
            y < -1 || y >= (int32_t)h.map_axis_y ||
            unit_id < 0 || unit_id >= SMAC_SAV_PROTOTYPE_COUNT ||
            veh[14] > SMAC_SAV_MAX_FACTIONS ||
            home_base_id < -1 || home_base_id >= (int32_t)h.declared_bases) {
            return -1;
        }
    }

    enum { MAX_TILE_BITS = (SMAC_MAP_MAX_AXIS * SMAC_MAP_MAX_AXIS / 2u + 7u) / 8u };
    uint8_t occupied[MAX_TILE_BITS];
    if (h.declared_bases > 0u) {
        size_t area_tiles = ((size_t)h.map_axis_x * (size_t)h.map_axis_y) / 2u;
        size_t bit_bytes = (area_tiles + 7u) / 8u;
        memset(occupied, 0, bit_bytes);
    }

    const uint8_t *base = data + l.base_off;
    for (size_t i = 0; i < h.declared_bases; ++i, base += l.base_sz) {
        int16_t bx = read_i16le(base);
        int16_t by = read_i16le(base + 2u);
        if (bx < 0 || bx >= (int32_t)h.map_axis_x ||
            by < 0 || by >= (int32_t)h.map_axis_y ||
            ((bx + by) & 1) != 0 || base[4] > SMAC_SAV_MAX_FACTIONS ||
            base[5] > SMAC_SAV_MAX_FACTIONS) {
            return -1;
        }
        size_t tidx = (size_t)by * ((size_t)h.map_axis_x / 2u) + (size_t)(bx / 2);
        uint8_t bit = (uint8_t)(1u << (tidx & 7u));
        if ((occupied[tidx >> 3u] & bit) != 0u) {
            return -1;
        }
        occupied[tidx >> 3u] |= bit;
    }

    *out_hdr = h;
    *out_lay = l;
    return 0;
}

static int valid_prefix(const uint8_t *data, size_t len)
{
    return data != NULL && len >= SMAC_SAV_HEADER_PREFIX_BYTES &&
        len <= SMAC_SAV_MAX_FILE_BYTES &&
        memcmp(data, "TERRAN\0\x1A", SMAC_SAV_MAGIC_LEN) == 0 &&
        read_u32le(data + 8u) == SMAC_SAV_VERSION;
}

static int variant_is_valid(smac_sav_variant v)
{
    return v == SMAC_SAV_VARIANT_SMAC || v == SMAC_SAV_VARIANT_SMAX;
}

int smac_sav_peek_header(const uint8_t *data, size_t len, smac_sav_variant variant,
                         smac_sav_header *out)
{
    if (out == NULL || !variant_is_valid(variant) || !valid_prefix(data, len)) {
        return -1;
    }

    smac_sav_header hdr;
    if (probe_prefix(data, len, variant == SMAC_SAV_VARIANT_SMAX, &hdr, NULL) != 0) {
        return -1;
    }
    *out = hdr;
    return 0;
}

int smac_sav_decode(const uint8_t *data, size_t len, smac_sav_variant variant,
                    smac_sav *out)
{
    if (out == NULL || !variant_is_valid(variant) || !valid_prefix(data, len)) {
        return -1;
    }

    smac_sav_header hdr;
    struct sav_layout lay;
    if (probe_plaintext(data, len, variant == SMAC_SAV_VARIANT_SMAX, &hdr, &lay) != 0) {
        return -1;
    }

    smac_sav *tmp = calloc(1u, sizeof(*tmp));
    if (tmp == NULL) {
        return -1;
    }

    tmp->version = hdr.version;
    tmp->is_smax = hdr.is_smax;
    tmp->has_scenario_path = hdr.has_scenario_path;
    tmp->has_history_block = hdr.has_history_block;
    tmp->human_players_mask = hdr.human_players_mask;
    tmp->game_flags = hdr.game_flags;
    tmp->game_rules = hdr.game_rules;
    tmp->game_more_rules = hdr.game_more_rules;
    tmp->scenario_flags = hdr.scenario_flags;
    tmp->declared_vehicles = hdr.declared_vehicles;
    tmp->declared_bases = hdr.declared_bases;
    tmp->turn_current = hdr.turn_current;
    tmp->year_current = hdr.year_current;
    tmp->replay_bytes = lay.replay_bytes;
    tmp->tail_len = lay.expected_tail;

    decode_factions(data + lay.moff - SMAC_SAV_MFACTION_BEFORE_MAP, tmp);
    if (smac_map_decode_body(data + lay.moff, lay.map_end - lay.moff, NULL, &tmp->map) != 0) {
        goto fail;
    }
    for (size_t i = 0; i < SMAC_SAV_CONTINENT_COUNT; ++i) {
        memcpy(tmp->continents[i].raw, data + lay.cont_off + i * SMAC_SAV_CONTINENT_BYTES,
               SMAC_SAV_CONTINENT_BYTES);
    }
    if (decode_records(data + lay.proto_off, data + lay.veh_off, data + lay.base_off,
                       lay.base_sz, tmp) != 0) {
        goto fail;
    }
    const uint8_t *tail = data + lay.tail_off;
    const uint8_t *sblk;
    if (hdr.has_scenario_path) {
        copy_cstr(tmp->scenario_path, tail, SMAC_SAV_SCENARIO_PATH_BYTES);
        copy_cstr(tmp->scenario_subpath, tail + SMAC_SAV_SCENARIO_PATH_BYTES,
                  SMAC_SAV_SCENARIO_PATH_BYTES);
        sblk = tail + 2u * SMAC_SAV_SCENARIO_PATH_BYTES;
    } else {
        sblk = tail + SMAC_SAV_SCENARIO_PATH_BYTES;
    }
    tmp->objective_victory_count = read_i32le(sblk + 0u);
    tmp->objective_instant_count = read_i32le(sblk + 4u);
    tmp->scenario_param_a = read_i32le(sblk + 8u);
    tmp->scenario_param_b = read_i32le(sblk + 12u);
    tmp->scenario_start_year = read_u32le(sblk + 16u);
    tmp->scenario_end_year = read_u32le(sblk + 20u);
    tmp->footer_tail_u32 = read_u32le(data + len - 4u);

    smac_sav_free(out);
    *out = *tmp;
    free(tmp);
    return 0;

fail:
    smac_sav_free(tmp);
    free(tmp);
    return -1;
}
