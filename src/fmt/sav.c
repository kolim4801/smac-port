/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/sav.h"

#include <stdlib.h>
#include <string.h>

enum {
    SAV_SCENARIO_BLOCK_BYTES = 152,
    SAV_CONTINENT_CHUNK_BYTES = SMAC_SAV_CONTINENT_COUNT * SMAC_SAV_CONTINENT_BYTES,
    SAV_PROTOTYPE_CHUNK_BYTES = SMAC_SAV_PROTOTYPE_COUNT * SMAC_SAV_PROTOTYPE_BYTES
};

/* Every v86 obfuscated section is even-sized; probe_full and smac_sav_encode
 * enforce replay_bytes % 8u == 0u. */
static void sav_obf_decode(const uint8_t *src, size_t len, uint8_t *dst)
{
    uint8_t k0 = 0x80u, k1 = 0x80u;
    for (size_t p = 0; p < len / 2u; ++p) {
        k0 = (uint8_t)(k0 + 1u);
        k1 = (uint8_t)(k1 - 1u);
        uint8_t b = src[2u * p], a = src[2u * p + 1u];
        if (a && (a ^ k0)) {
            a ^= k0;
        }
        if (b && (b ^ k1)) {
            b ^= k1;
        }
        dst[2u * p] = a;
        dst[2u * p + 1u] = b;
    }
}

static void sav_obf_encode(const uint8_t *src, size_t len, uint8_t *dst)
{
    uint8_t k0 = 0x80u, k1 = 0x80u;
    for (size_t p = 0; p < len / 2u; ++p) {
        k0 = (uint8_t)(k0 + 1u);
        k1 = (uint8_t)(k1 - 1u);
        uint8_t a = src[2u * p], b = src[2u * p + 1u];
        if (a && (a ^ k0)) {
            a ^= k0;
        }
        if (b && (b ^ k1)) {
            b ^= k1;
        }
        dst[2u * p] = b;
        dst[2u * p + 1u] = a;
    }
}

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

static void write_u16le(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void write_i16le(uint8_t *p, int16_t value)
{
    write_u16le(p, (uint16_t)value);
}

static void write_u32le(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static void write_i32le(uint8_t *p, int32_t value)
{
    write_u32le(p, (uint32_t)value);
}

static uint8_t *dup_bytes(const uint8_t *src, size_t len)
{
    uint8_t *dst = malloc(len != 0u ? len : 1u);
    if (dst != NULL && len != 0u) {
        memcpy(dst, src, len);
    }
    return dst;
}

static uint8_t *dup_decoded_chunk(const uint8_t *src, size_t len)
{
    uint8_t *dst = malloc(len);
    if (dst != NULL) {
        sav_obf_decode(src, len, dst);
    }
    return dst;
}

static void patch_cstr(uint8_t *dst, const char *src, size_t cap)
{
    size_t old_len = 0u;
    size_t new_len = 0u;
    while (old_len < cap && dst[old_len] != 0u) {
        ++old_len;
    }
    while (new_len < cap && src[new_len] != '\0') {
        ++new_len;
    }
    if (old_len == new_len && memcmp(dst, src, new_len) == 0) {
        return;
    }
    memcpy(dst, src, new_len);
    memset(dst + new_len, 0, cap - new_len);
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
        free(sav->pre_map);
        free(sav->post_map_fixed);
        free(sav->replay_data);
        free(sav->proto_tail);
        free(sav->tail_raw);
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

static int validate_mp_tail(const uint8_t *tail, size_t tail_len, size_t base_tail)
{
    if (base_tail < 12u) {
        return -1;
    }
    size_t off = base_tail - 12u + SMAC_SAV_MP_TAIL_PRE_QUEUE_EXTRA;
    if (tail_len < off + SMAC_SAV_MP_TAIL_POST_QUEUE_BYTES) {
        return -1;
    }
    for (size_t q = 0; q < SMAC_SAV_MP_TAIL_QUEUE_COUNT; ++q) {
        if (tail_len - off < 4u) {
            return -1;
        }
        uint32_t count = read_u32le(tail + off);
        off += 4u;
        if (count > SMAC_SAV_MP_QUEUE_MAX_ITEMS) {
            return -1;
        }
        for (size_t i = 0; i < count; ++i) {
            if (tail_len - off < 8u) {
                return -1;
            }
            uint32_t slen = read_u32le(tail + off + 4u);
            off += 8u;
            if (slen > SMAC_SAV_MP_QUEUE_MAX_ITEM_BYTES || slen > tail_len - off) {
                return -1;
            }
            off += slen;
        }
    }
    return tail_len - off == SMAC_SAV_MP_TAIL_POST_QUEUE_BYTES ? 0 : -1;
}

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
    size_t moff = h.is_obfuscated_multiplayer
        ? (is_smax ? SMAC_SAV_MAP_OFFSET_SMAX_MP : SMAC_SAV_MAP_OFFSET_SMAC_MP)
        : (is_smax ? SMAC_SAV_MAP_OFFSET_SMAX : SMAC_SAV_MAP_OFFSET_SMAC);
    size_t ext_off = is_smax ? SMAC_SAV_MP_EXT_FLAG_OFFSET_SMAX : SMAC_SAV_MP_EXT_FLAG_OFFSET_SMAC;
    h.has_mp_tail = (uint8_t)(h.is_obfuscated_multiplayer && len > ext_off &&
                             (data[ext_off] & SMAC_SAV_MP_TAIL_FLAG) != 0u);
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

static int probe_full(const uint8_t *data, size_t len, int is_smax,
                      smac_sav_header *out_hdr, struct sav_layout *out_lay)
{
    smac_sav_header h;
    size_t moff;
    if (probe_prefix(data, len, is_smax, &h, &moff) != 0) {
        return -1;
    }

    struct sav_layout l = {.moff = moff, .map_end = h.map_end_offset};
    size_t replay_off;
    if (checked_add(l.map_end, SMAC_SAV_POST_MAP_FIXED_BYTES, &replay_off) != 0 ||
        checked_add(replay_off, 4u, &l.cont_off) != 0 || l.cont_off > len) {
        return -1;
    }
    uint8_t replay_plain[4];
    const uint8_t *replay = data + replay_off;
    if (h.is_obfuscated_multiplayer) {
        sav_obf_decode(replay, sizeof(replay_plain), replay_plain);
        replay = replay_plain;
    }
    l.replay_bytes = read_u32le(replay);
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

    size_t base_tail = SMAC_SAV_TAIL_CORE_BYTES + SMAC_SAV_TAIL_FOOTER_BYTES +
        (h.has_scenario_path ? SMAC_SAV_SCENARIO_PATH_BYTES : 0u) +
        (h.has_history_block ? SMAC_SAV_TAIL_HISTORY_BYTES : 0u) +
        (is_smax ? SMAC_SAV_TAIL_SMAX_EXTRA_BYTES : 0u);
    l.expected_tail = len - l.tail_off;
    if (h.has_mp_tail ? validate_mp_tail(data + l.tail_off, l.expected_tail, base_tail) != 0
                      : l.expected_tail != base_tail) {
        return -1;
    }

    uint8_t *veh_plain = NULL;
    uint8_t *base_plain = NULL;
    const uint8_t *veh = data + l.veh_off;
    if (h.is_obfuscated_multiplayer && vehicle_bytes != 0u) {
        veh_plain = dup_decoded_chunk(veh, vehicle_bytes);
        if (veh_plain == NULL) {
            goto fail;
        }
        veh = veh_plain;
    }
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
            goto fail;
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
    if (h.is_obfuscated_multiplayer && base_bytes != 0u) {
        base_plain = dup_decoded_chunk(base, base_bytes);
        if (base_plain == NULL) {
            goto fail;
        }
        base = base_plain;
    }
    for (size_t i = 0; i < h.declared_bases; ++i, base += l.base_sz) {
        int16_t bx = read_i16le(base);
        int16_t by = read_i16le(base + 2u);
        if (bx < 0 || bx >= (int32_t)h.map_axis_x ||
            by < 0 || by >= (int32_t)h.map_axis_y ||
            ((bx + by) & 1) != 0 || base[4] > SMAC_SAV_MAX_FACTIONS ||
            base[5] > SMAC_SAV_MAX_FACTIONS) {
            goto fail;
        }
        size_t tidx = (size_t)by * ((size_t)h.map_axis_x / 2u) + (size_t)(bx / 2);
        uint8_t bit = (uint8_t)(1u << (tidx & 7u));
        if ((occupied[tidx >> 3u] & bit) != 0u) {
            goto fail;
        }
        occupied[tidx >> 3u] |= bit;
    }

    free(base_plain);
    free(veh_plain);
    *out_hdr = h;
    *out_lay = l;
    return 0;

fail:
    free(base_plain);
    free(veh_plain);
    return -1;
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
    if (probe_full(data, len, variant == SMAC_SAV_VARIANT_SMAX, &hdr, &lay) != 0) {
        return -1;
    }

    smac_sav *tmp = calloc(1u, sizeof(*tmp));
    if (tmp == NULL) {
        return -1;
    }

    uint8_t *proto_plain = NULL;
    uint8_t *veh_plain = NULL;
    uint8_t *base_plain = NULL;
    int obf = hdr.is_obfuscated_multiplayer;
    tmp->version = hdr.version;
    tmp->is_smax = hdr.is_smax;
    tmp->has_mp_tail = hdr.has_mp_tail;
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
    tmp->pre_map_len = lay.moff;
    tmp->pre_map = dup_bytes(data, lay.moff);
    tmp->post_map_fixed = dup_bytes(data + lay.map_end, SMAC_SAV_POST_MAP_FIXED_BYTES);
    if (lay.replay_bytes != 0u) {
        tmp->replay_data = dup_bytes(data + lay.map_end +
            SMAC_SAV_POST_MAP_FIXED_BYTES + 4u, lay.replay_bytes);
        if (tmp->replay_data == NULL) {
            goto fail;
        }
    }
    tmp->proto_tail = dup_bytes(data + lay.proto_off + SAV_PROTOTYPE_CHUNK_BYTES,
        SMAC_SAV_PROTOTYPE_TAIL_BYTES);
    tmp->tail_raw = dup_bytes(data + lay.tail_off, lay.expected_tail);
    if (tmp->pre_map == NULL || tmp->post_map_fixed == NULL ||
        tmp->proto_tail == NULL || tmp->tail_raw == NULL) {
        goto fail;
    }

    if (obf) {
        uint8_t mf_plain[SMAC_SAV_MFACTION_CHUNK_BYTES];
        sav_obf_decode(data + lay.moff - SMAC_SAV_MFACTION_CHUNK_BEFORE_MAP,
                       sizeof(mf_plain), mf_plain);
        decode_factions(mf_plain + SMAC_SAV_MFACTION_FIRST_OFFSET, tmp);
        sav_obf_decode(tmp->post_map_fixed, SMAC_SAV_POST_MAP_FIXED_BYTES, tmp->post_map_fixed);
        if (lay.replay_bytes != 0u) {
            sav_obf_decode(tmp->replay_data, lay.replay_bytes, tmp->replay_data);
        }
        sav_obf_decode(tmp->proto_tail, SMAC_SAV_PROTOTYPE_TAIL_BYTES, tmp->proto_tail);
    } else {
        decode_factions(data + lay.moff - SMAC_SAV_MFACTION_BEFORE_MAP, tmp);
    }
    if (smac_map_decode_body(data + lay.moff, lay.map_end - lay.moff, NULL, &tmp->map) != 0) {
        goto fail;
    }
    uint8_t cont_plain[SAV_CONTINENT_CHUNK_BYTES];
    const uint8_t *cont = data + lay.cont_off;
    if (obf) {
        sav_obf_decode(cont, sizeof(cont_plain), cont_plain);
        cont = cont_plain;
    }
    for (size_t i = 0; i < SMAC_SAV_CONTINENT_COUNT; ++i, cont += SMAC_SAV_CONTINENT_BYTES) {
        memcpy(tmp->continents[i].raw, cont, SMAC_SAV_CONTINENT_BYTES);
    }
    const uint8_t *proto = data + lay.proto_off;
    const uint8_t *veh = data + lay.veh_off;
    const uint8_t *base = data + lay.base_off;
    if (obf) {
        proto_plain = dup_decoded_chunk(proto, SAV_PROTOTYPE_CHUNK_BYTES);
        if (proto_plain == NULL) {
            goto fail;
        }
        proto = proto_plain;
        if (hdr.declared_vehicles != 0u) {
            veh_plain = dup_decoded_chunk(veh, lay.base_off - lay.veh_off);
            if (veh_plain == NULL) {
                goto fail;
            }
            veh = veh_plain;
        }
        if (hdr.declared_bases != 0u) {
            base_plain = dup_decoded_chunk(base, lay.tail_off - lay.base_off);
            if (base_plain == NULL) {
                goto fail;
            }
            base = base_plain;
        }
    }
    if (decode_records(proto, veh, base, lay.base_sz, tmp) != 0) {
        goto fail;
    }
    const uint8_t *tail = data + lay.tail_off;
    size_t sblk_off = (hdr.has_scenario_path ? 2u : 1u) * SMAC_SAV_SCENARIO_PATH_BYTES;
    if (lay.expected_tail < sblk_off + SAV_SCENARIO_BLOCK_BYTES) {
        goto fail;
    }
    const uint8_t *subpath = tail + sblk_off - SMAC_SAV_SCENARIO_PATH_BYTES;
    const uint8_t *sblk = tail + sblk_off;
    uint8_t path_plain[SMAC_SAV_SCENARIO_PATH_BYTES];
    uint8_t sblk_plain[SAV_SCENARIO_BLOCK_BYTES];
    if (hdr.has_scenario_path) {
        const uint8_t *path = tail;
        if (obf) {
            sav_obf_decode(path, sizeof(path_plain), path_plain);
            path = path_plain;
        }
        copy_cstr(tmp->scenario_path, path, SMAC_SAV_SCENARIO_PATH_BYTES);
    }
    if (obf) {
        sav_obf_decode(subpath, sizeof(path_plain), path_plain);
        subpath = path_plain;
        sav_obf_decode(sblk, sizeof(sblk_plain), sblk_plain);
        sblk = sblk_plain;
    }
    if (obf || hdr.has_scenario_path) {
        copy_cstr(tmp->scenario_subpath, subpath, SMAC_SAV_SCENARIO_PATH_BYTES);
    }
    tmp->objective_victory_count = read_i32le(sblk + 0u);
    tmp->objective_instant_count = read_i32le(sblk + 4u);
    tmp->scenario_param_a = read_i32le(sblk + 8u);
    tmp->scenario_param_b = read_i32le(sblk + 12u);
    tmp->scenario_start_year = read_u32le(sblk + 16u);
    tmp->scenario_end_year = read_u32le(sblk + 20u);
    tmp->footer_tail_u32 = read_u32le(data + len - 4u);

    free(base_plain);
    free(veh_plain);
    free(proto_plain);
    smac_sav_free(out);
    *out = *tmp;
    free(tmp);
    return 0;

fail:
    free(base_plain);
    free(veh_plain);
    free(proto_plain);
    smac_sav_free(tmp);
    free(tmp);
    return -1;
}

static void *dup_array(const void *src, size_t count, size_t elem_size)
{
    size_t bytes;
    if (checked_mul(count, elem_size, &bytes) != 0) {
        return NULL;
    }
    return dup_bytes(src, bytes);
}

int smac_sav_clone(const smac_sav *src, smac_sav *out)
{
    if (src == NULL || out == NULL) {
        return -1;
    }
    smac_sav *tmp = calloc(1u, sizeof(*tmp));
    if (tmp == NULL) {
        return -1;
    }
    *tmp = *src;
    tmp->map.tiles = NULL;
    tmp->map.abstract_area = NULL;
    tmp->pre_map = NULL;
    tmp->post_map_fixed = NULL;
    tmp->replay_data = NULL;
    tmp->proto_tail = NULL;
    tmp->tail_raw = NULL;
    tmp->prototypes = NULL;
    tmp->vehicles = NULL;
    tmp->bases = NULL;

    if (src->map.tiles != NULL) {
        tmp->map.tiles = dup_array(src->map.tiles, src->map.tile_count,
                                   sizeof(*src->map.tiles));
        if (tmp->map.tiles == NULL) {
            goto fail;
        }
    }
    if (src->map.abstract_area != NULL) {
        tmp->map.abstract_area = dup_bytes(src->map.abstract_area, src->map.abstract_len);
        if (tmp->map.abstract_area == NULL) {
            goto fail;
        }
    }
    if (src->pre_map != NULL) {
        tmp->pre_map = dup_bytes(src->pre_map, src->pre_map_len);
        if (tmp->pre_map == NULL) {
            goto fail;
        }
    }
    if (src->post_map_fixed != NULL) {
        tmp->post_map_fixed = dup_bytes(src->post_map_fixed, SMAC_SAV_POST_MAP_FIXED_BYTES);
        if (tmp->post_map_fixed == NULL) {
            goto fail;
        }
    }
    if (src->replay_data != NULL) {
        tmp->replay_data = dup_bytes(src->replay_data, src->replay_bytes);
        if (tmp->replay_data == NULL) {
            goto fail;
        }
    }
    if (src->proto_tail != NULL) {
        tmp->proto_tail = dup_bytes(src->proto_tail, SMAC_SAV_PROTOTYPE_TAIL_BYTES);
        if (tmp->proto_tail == NULL) {
            goto fail;
        }
    }
    if (src->tail_raw != NULL) {
        tmp->tail_raw = dup_bytes(src->tail_raw, src->tail_len);
        if (tmp->tail_raw == NULL) {
            goto fail;
        }
    }
    if (src->prototypes != NULL) {
        tmp->prototypes = dup_array(src->prototypes, src->prototype_count,
                                    sizeof(*src->prototypes));
        if (tmp->prototypes == NULL) {
            goto fail;
        }
    }
    if (src->vehicles != NULL) {
        tmp->vehicles = dup_array(src->vehicles, src->vehicle_count, sizeof(*src->vehicles));
        if (tmp->vehicles == NULL) {
            goto fail;
        }
    }
    if (src->bases != NULL) {
        tmp->bases = dup_array(src->bases, src->base_count, sizeof(*src->bases));
        if (tmp->bases == NULL) {
            goto fail;
        }
    }
    smac_sav_free(out);
    *out = *tmp;
    free(tmp);
    return 0;

fail:
    smac_sav_free(tmp);
    free(tmp);
    return -1;
}

int smac_sav_encode(const smac_sav *sav, uint8_t **out_buf, size_t *out_len)
{
    if (sav == NULL || out_buf == NULL || out_len == NULL ||
        sav->version != SMAC_SAV_VERSION || sav->is_smax > 1u ||
        sav->has_scenario_path > 1u || sav->has_history_block > 1u ||
        sav->has_mp_tail > 1u ||
        ((sav->game_rules & SMAC_SAV_RULES_HISTORY_FLAG) != 0u) !=
            (sav->has_history_block != 0u) ||
        ((sav->scenario_flags & SMAC_SAV_SCENARIO_PATH_FLAG) != 0u) !=
            (sav->has_scenario_path != 0u)) {
        return -1;
    }
    int obf = (sav->scenario_flags & SMAC_SAV_MP_OBFUSCATED_FLAG) != 0u;
    if (!obf && sav->has_mp_tail) {
        return -1;
    }
    size_t hshift = sav->is_smax ? SMAC_SAV_SMAX_HEADER_SHIFT : 0u;
    size_t moff = obf ? (sav->is_smax ? SMAC_SAV_MAP_OFFSET_SMAX_MP : SMAC_SAV_MAP_OFFSET_SMAC_MP) :
        (sav->is_smax ? SMAC_SAV_MAP_OFFSET_SMAX : SMAC_SAV_MAP_OFFSET_SMAC);
    size_t ext_off = sav->is_smax ? SMAC_SAV_MP_EXT_FLAG_OFFSET_SMAX : SMAC_SAV_MP_EXT_FLAG_OFFSET_SMAC;
    size_t base_sz = sav->is_smax ? SMAC_SAV_BASE_BYTES_SMAX : SMAC_SAV_BASE_BYTES_SMAC;
    size_t base_tail = SMAC_SAV_TAIL_CORE_BYTES + SMAC_SAV_TAIL_FOOTER_BYTES +
        (sav->has_scenario_path ? SMAC_SAV_SCENARIO_PATH_BYTES : 0u) +
        (sav->has_history_block ? SMAC_SAV_TAIL_HISTORY_BYTES : 0u) +
        (sav->is_smax ? SMAC_SAV_TAIL_SMAX_EXTRA_BYTES : 0u);
    if (sav->pre_map == NULL || sav->pre_map_len != moff ||
        sav->post_map_fixed == NULL || sav->proto_tail == NULL || sav->tail_raw == NULL ||
        sav->replay_bytes > SMAC_SAV_MAX_REPLAY_BYTES || sav->replay_bytes % 8u != 0u ||
        (sav->replay_bytes != 0u && sav->replay_data == NULL) ||
        sav->prototype_count != SMAC_SAV_PROTOTYPE_COUNT || sav->prototypes == NULL ||
        sav->declared_vehicles != sav->vehicle_count ||
        sav->vehicle_count > SMAC_SAV_MAX_VEHICLES ||
        (sav->vehicle_count != 0u && sav->vehicles == NULL) ||
        sav->declared_bases != sav->base_count || sav->base_count > SMAC_SAV_MAX_BASES ||
        (sav->base_count != 0u && sav->bases == NULL) ||
        (obf && (ext_off >= moff ||
                 ((sav->pre_map[ext_off] & SMAC_SAV_MP_TAIL_FLAG) != 0u) !=
                     (sav->has_mp_tail != 0u))) ||
        (sav->has_mp_tail ? validate_mp_tail(sav->tail_raw, sav->tail_len, base_tail) != 0 :
                            sav->tail_len != base_tail) ||
        sav->tail_len < (sav->has_scenario_path ? 2u : 1u) *
            SMAC_SAV_SCENARIO_PATH_BYTES + SAV_SCENARIO_BLOCK_BYTES) {
        return -1;
    }

    uint8_t *map_buf = NULL;
    size_t map_len;
    if (smac_map_encode_body(&sav->map, 0, &map_buf, &map_len) != 0) {
        return -1;
    }
    for (size_t i = 0; i < sav->vehicle_count; ++i) {
        const smac_sav_vehicle *v = &sav->vehicles[i];
        if (v->x < -1 || v->x >= (int32_t)sav->map.axis_x ||
            v->y < -1 || v->y >= (int32_t)sav->map.axis_y ||
            v->unit_id < 0 || v->unit_id >= SMAC_SAV_PROTOTYPE_COUNT ||
            v->faction_id > SMAC_SAV_MAX_FACTIONS || v->home_base_id < -1 ||
            v->home_base_id >= (int32_t)sav->base_count) {
            goto fail;
        }
    }
    enum { MAX_TILE_BITS = (SMAC_MAP_MAX_AXIS * SMAC_MAP_MAX_AXIS / 2u + 7u) / 8u };
    uint8_t occupied[MAX_TILE_BITS] = {0};
    for (size_t i = 0; i < sav->base_count; ++i) {
        const smac_sav_base *b = &sav->bases[i];
        if (b->x < 0 || b->x >= (int32_t)sav->map.axis_x ||
            b->y < 0 || b->y >= (int32_t)sav->map.axis_y ||
            ((b->x + b->y) & 1) != 0 || b->faction_id > SMAC_SAV_MAX_FACTIONS ||
            b->faction_id_former > SMAC_SAV_MAX_FACTIONS || b->raw_len != base_sz) {
            goto fail;
        }
        size_t idx = (size_t)b->y * ((size_t)sav->map.axis_x / 2u) + (size_t)(b->x / 2);
        uint8_t bit = (uint8_t)(1u << (idx & 7u));
        if ((occupied[idx >> 3u] & bit) != 0u) {
            goto fail;
        }
        occupied[idx >> 3u] |= bit;
    }

    size_t total_len;
    size_t vehicle_bytes;
    size_t base_bytes;
    if (checked_mul(sav->vehicle_count, SMAC_SAV_VEH_BYTES, &vehicle_bytes) != 0 ||
        checked_mul(sav->base_count, base_sz, &base_bytes) != 0 ||
        checked_add(moff, map_len, &total_len) != 0 ||
        checked_add(total_len, SMAC_SAV_POST_MAP_FIXED_BYTES, &total_len) != 0 ||
        checked_add(total_len, 4u, &total_len) != 0 ||
        checked_add(total_len, sav->replay_bytes, &total_len) != 0 ||
        checked_add(total_len, SMAC_SAV_CONTINENT_COUNT * SMAC_SAV_CONTINENT_BYTES,
                    &total_len) != 0 ||
        checked_add(total_len, SMAC_SAV_PROTOTYPE_BLOCK_BYTES, &total_len) != 0 ||
        checked_add(total_len, vehicle_bytes, &total_len) != 0 ||
        checked_add(total_len, base_bytes, &total_len) != 0 ||
        checked_add(total_len, sav->tail_len, &total_len) != 0 ||
        total_len > SMAC_SAV_MAX_FILE_BYTES) {
        goto fail;
    }
    uint8_t *buf = malloc(total_len);
    if (buf == NULL) {
        goto fail;
    }
    memcpy(buf, sav->pre_map, moff);
    memcpy(buf, "TERRAN\0\x1A", SMAC_SAV_MAGIC_LEN);
    write_u32le(buf + 8u, SMAC_SAV_VERSION);
    uint8_t *header = buf + hshift;
    write_u32le(header + 12u, sav->game_flags);
    write_u32le(header + 16u, sav->game_rules);
    write_u32le(header + 20u, sav->game_more_rules);
    write_u32le(header + 60u, sav->scenario_flags);
    write_u32le(header + 68u, sav->declared_vehicles);
    write_u32le(header + 72u, sav->declared_bases);
    write_u32le(header + 80u, sav->turn_current);
    write_u32le(header + 84u, sav->year_current);
    header[100] = (uint8_t)((header[100] & 0x01u) | (sav->human_players_mask & 0xfeu));
    uint8_t *mf;
    if (obf) {
        size_t hdr_size = sav->is_smax ? SMAC_SAV_HEADER_BYTES_SMAX : SMAC_SAV_HEADER_BYTES_SMAC;
        uint8_t *dup_hdr = buf + hshift + 12u + hdr_size;
        sav_obf_decode(dup_hdr, hdr_size, dup_hdr);
        write_u32le(dup_hdr, sav->game_flags);
        write_u32le(dup_hdr + 4u, sav->game_rules);
        write_u32le(dup_hdr + 8u, sav->game_more_rules);
        write_u32le(dup_hdr + 48u, sav->scenario_flags);
        write_u32le(dup_hdr + 56u, sav->declared_vehicles);
        write_u32le(dup_hdr + 60u, sav->declared_bases);
        write_u32le(dup_hdr + 68u, sav->turn_current);
        write_u32le(dup_hdr + 72u, sav->year_current);
        dup_hdr[88] = (uint8_t)((dup_hdr[88] & 0x01u) | (sav->human_players_mask & 0xfeu));
        sav_obf_encode(dup_hdr, hdr_size, dup_hdr);
        mf = buf + moff - SMAC_SAV_MFACTION_CHUNK_BEFORE_MAP;
        sav_obf_decode(mf, SMAC_SAV_MFACTION_CHUNK_BYTES, mf);
        mf += SMAC_SAV_MFACTION_FIRST_OFFSET;
    } else {
        mf = buf + moff - SMAC_SAV_MFACTION_BEFORE_MAP;
    }
    for (size_t i = 0; i < SMAC_SAV_MAX_FACTIONS; ++i) {
        const smac_sav_faction_meta *f = &sav->factions[i];
        uint8_t *dst = mf + i * SMAC_SAV_MFACTION_STRIDE;
        patch_cstr(dst, f->filename, 24u);
        patch_cstr(dst + 24u, f->search_key, 24u);
        patch_cstr(dst + 48u, f->leader_name, 24u);
        patch_cstr(dst + 72u, f->leader_title, 24u);
        patch_cstr(dst + 896u, f->formal_name, 40u);
    }
    if (obf) {
        mf = buf + moff - SMAC_SAV_MFACTION_CHUNK_BEFORE_MAP;
        sav_obf_encode(mf, SMAC_SAV_MFACTION_CHUNK_BYTES, mf);
    }
    uint8_t *dst = buf + moff;
    memcpy(dst, map_buf, map_len);
    dst += map_len;
    memcpy(dst, sav->post_map_fixed, SMAC_SAV_POST_MAP_FIXED_BYTES);
    if (obf) sav_obf_encode(dst, SMAC_SAV_POST_MAP_FIXED_BYTES, dst);
    dst += SMAC_SAV_POST_MAP_FIXED_BYTES;
    write_u32le(dst, sav->replay_bytes);
    if (obf) sav_obf_encode(dst, 4u, dst);
    dst += 4u;
    if (sav->replay_bytes != 0u) {
        memcpy(dst, sav->replay_data, sav->replay_bytes);
        if (obf) sav_obf_encode(dst, sav->replay_bytes, dst);
        dst += sav->replay_bytes;
    }
    for (size_t i = 0; i < SMAC_SAV_CONTINENT_COUNT; ++i, dst += SMAC_SAV_CONTINENT_BYTES) {
        memcpy(dst, sav->continents[i].raw, SMAC_SAV_CONTINENT_BYTES);
    }
    if (obf) sav_obf_encode(dst - SMAC_SAV_CONTINENT_COUNT * SMAC_SAV_CONTINENT_BYTES,
                            SMAC_SAV_CONTINENT_COUNT * SMAC_SAV_CONTINENT_BYTES,
                            dst - SMAC_SAV_CONTINENT_COUNT * SMAC_SAV_CONTINENT_BYTES);
    for (size_t i = 0; i < sav->prototype_count; ++i, dst += SMAC_SAV_PROTOTYPE_BYTES) {
        const smac_sav_prototype *p = &sav->prototypes[i];
        memcpy(dst, p->raw, SMAC_SAV_PROTOTYPE_BYTES);
        patch_cstr(dst, p->name, 32u);
        write_u32le(dst + 32u, p->ability_flags);
        dst[36] = p->chassis_id;
        dst[37] = p->weapon_id;
        dst[38] = p->armor_id;
        dst[39] = p->reactor_id;
        dst[40] = p->carry_capacity;
        dst[41] = p->cost;
        dst[42] = p->plan;
        write_i16le(dst + 50u, p->preq_tech);
    }
    if (obf) sav_obf_encode(dst - SMAC_SAV_PROTOTYPE_COUNT * SMAC_SAV_PROTOTYPE_BYTES,
                            SMAC_SAV_PROTOTYPE_COUNT * SMAC_SAV_PROTOTYPE_BYTES,
                            dst - SMAC_SAV_PROTOTYPE_COUNT * SMAC_SAV_PROTOTYPE_BYTES);
    memcpy(dst, sav->proto_tail, SMAC_SAV_PROTOTYPE_TAIL_BYTES);
    if (obf) sav_obf_encode(dst, SMAC_SAV_PROTOTYPE_TAIL_BYTES, dst);
    dst += SMAC_SAV_PROTOTYPE_TAIL_BYTES;
    for (size_t i = 0; i < sav->vehicle_count; ++i, dst += SMAC_SAV_VEH_BYTES) {
        const smac_sav_vehicle *v = &sav->vehicles[i];
        memcpy(dst, v->raw, SMAC_SAV_VEH_BYTES);
        write_i16le(dst, v->x);
        write_i16le(dst + 2u, v->y);
        write_u32le(dst + 4u, v->state);
        write_u16le(dst + 8u, v->flags);
        write_i16le(dst + 10u, v->unit_id);
        dst[14] = v->faction_id;
        dst[17] = v->order;
        write_i16le(dst + 46u, v->home_base_id);
    }
    if (obf && vehicle_bytes != 0u) sav_obf_encode(dst - vehicle_bytes, vehicle_bytes, dst - vehicle_bytes);
    for (size_t i = 0; i < sav->base_count; ++i, dst += base_sz) {
        const smac_sav_base *b = &sav->bases[i];
        uint32_t events = b->event_flags & ~(uint32_t)SMAC_SAV_BASE_OBJECTIVE_FLAG;
        if (b->is_objective != 0u) {
            events |= SMAC_SAV_BASE_OBJECTIVE_FLAG;
        }
        memcpy(dst, b->raw, base_sz);
        write_i16le(dst, b->x);
        write_i16le(dst + 2u, b->y);
        dst[4] = b->faction_id;
        dst[5] = b->faction_id_former;
        dst[6] = b->pop_size;
        patch_cstr(dst + 19u, b->name, SMAC_SAV_BASE_NAME_BYTES);
        write_u32le(dst + 52u, events);
    }
    if (obf && base_bytes != 0u) sav_obf_encode(dst - base_bytes, base_bytes, dst - base_bytes);
    memcpy(dst, sav->tail_raw, sav->tail_len);
    size_t sblk_off = (sav->has_scenario_path ? 2u : 1u) * SMAC_SAV_SCENARIO_PATH_BYTES;
    if (obf) {
        if (sav->has_scenario_path) {
            sav_obf_decode(dst, SMAC_SAV_SCENARIO_PATH_BYTES, dst);
            patch_cstr(dst, sav->scenario_path, SMAC_SAV_SCENARIO_PATH_BYTES);
            sav_obf_encode(dst, SMAC_SAV_SCENARIO_PATH_BYTES, dst);
        }
        uint8_t *subpath = dst + sblk_off - SMAC_SAV_SCENARIO_PATH_BYTES;
        sav_obf_decode(subpath, SMAC_SAV_SCENARIO_PATH_BYTES, subpath);
        patch_cstr(subpath, sav->scenario_subpath, SMAC_SAV_SCENARIO_PATH_BYTES);
        sav_obf_encode(subpath, SMAC_SAV_SCENARIO_PATH_BYTES, subpath);
    } else if (sav->has_scenario_path) {
        patch_cstr(dst, sav->scenario_path, SMAC_SAV_SCENARIO_PATH_BYTES);
        patch_cstr(dst + 256u, sav->scenario_subpath, SMAC_SAV_SCENARIO_PATH_BYTES);
    }
    uint8_t *sblk = dst + sblk_off;
    if (obf) sav_obf_decode(sblk, SAV_SCENARIO_BLOCK_BYTES, sblk);
    write_i32le(sblk, sav->objective_victory_count);
    write_i32le(sblk + 4u, sav->objective_instant_count);
    write_i32le(sblk + 8u, sav->scenario_param_a);
    write_i32le(sblk + 12u, sav->scenario_param_b);
    write_u32le(sblk + 16u, sav->scenario_start_year);
    write_u32le(sblk + 20u, sav->scenario_end_year);
    if (obf) sav_obf_encode(sblk, SAV_SCENARIO_BLOCK_BYTES, sblk);
    write_u32le(buf + total_len - 4u, sav->footer_tail_u32);
    free(map_buf);
    *out_buf = buf;
    *out_len = total_len;
    return 0;

fail:
    free(map_buf);
    return -1;
}
