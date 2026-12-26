/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "core/replay.h"
#include "fmt/txt.h"

#include <stdlib.h>
#include <string.h>

enum {
    HEADER_BYTES = 105, CHECKSUM_BYTES = 8,
    FACTION_BYTES_V4 = 63 + SMAC_RULES_MAX_ID + 2 * SMAC_RULES_MAX_NAME,
    FACTION_BYTES_V5 = 140 + SMAC_RULES_MAX_ID + 2 * SMAC_RULES_MAX_NAME,
    FACTION_BYTES_V6 = 143 + SMAC_RULES_MAX_ID + 2 * SMAC_RULES_MAX_NAME,
    FACTION_BYTES_V8 = 144 + SMAC_RULES_MAX_ID + 2 * SMAC_RULES_MAX_NAME,
    FACTION_BYTES_V12 = FACTION_BYTES_V8 + 4,
    BASE_BYTES_V4 = 78, BASE_BYTES_V5 = 79, BASE_BYTES_V12 = BASE_BYTES_V5 + 1,
    PROTO_BYTES = 56, UNIT_BYTES = 32, DIPLO_TAIL_BYTES_V5 = 1345,
    DIPLO_TAIL_BYTES_V6 = 1362, DIPLO_TAIL_BYTES_V7 = 1364,
    DIPLO_TAIL_BYTES_V9 = 1365, DIPLO_TAIL_BYTES_V10 = 1366, DIPLO_TAIL_BYTES = 1368, SCENARIO_PAYLOAD_BYTES = 28,
    CUSTOM_FACTION_HEADER_BYTES = SMAC_RULES_MAX_ID + SMAC_RULES_MAX_ID + 4
};
static const uint8_t magic[SMAC_SIM_NATIVE_MAGIC_LEN] = "SMACSIM";

typedef struct {
    const uint8_t *in;
    uint8_t *out;
    size_t pos;
} codec;

static uint64_t scalar(codec *c, unsigned bytes, uint64_t value)
{
    if (c->in) value = 0;
    for (unsigned i = 0; i < bytes; ++i) {
        if (c->in) value |= (uint64_t)c->in[c->pos] << (8 * i);
        else c->out[c->pos] = (uint8_t)(value >> (8 * i));
        ++c->pos;
    }
    return value;
}

static int64_t signed_value(uint64_t raw, unsigned bytes)
{
    if (raw < (UINT64_C(1) << (8 * bytes - 1))) return (int64_t)raw;
    return (int64_t)raw - (INT64_C(1) << (8 * bytes));
}

static void copy_cstr(char *dst, size_t dst_size, const char *src, size_t src_size)
{
    size_t n = 0;
    while (n < src_size && n < dst_size && src[n]) ++n;
    memcpy(dst, src, n);
    memset(dst + n, 0, dst_size - n);
}

static void string_field(codec *c, char *s, size_t cap, size_t bytes)
{
    if (c->in) copy_cstr(s, cap, (const char *)c->in + c->pos,
                        bytes < cap ? bytes : cap - 1);
    else copy_cstr((char *)c->out + c->pos, bytes, s, cap);
    c->pos += bytes;
}

#define U(n, field) do { \
    uint64_t raw = scalar(c, (n), (uint64_t)(field)); \
    if (c->in) (field) = raw; \
} while (0)
#define S(n, field) do { \
    uint64_t raw = scalar(c, (n), (uint64_t)(field)); \
    if (c->in) (field) = signed_value(raw, (n)); \
} while (0)
#define STR(field) string_field(c, (field), sizeof(field), sizeof(field))

static void header(codec *c, smac_world *w)
{
    U(4, w->ruleset_is_expansion); U(8, w->rules_fingerprint);
    U(4, w->turn); U(4, w->year); U(1, w->active_faction); U(4, w->active_seat_player);
    for (unsigned i = 0; i < 4; ++i) U(8, w->rng.s[i]);
    U(4, w->axis_x); U(4, w->axis_y); U(4, w->landmark_count);
    U(4, w->tile_count); U(4, w->proto_count); U(4, w->unit_count); U(4, w->base_count);
    U(4, w->next_unit_id); U(4, w->next_base_id);
}

static void records(codec *c, smac_world *w, uint32_t version)
{
    for (size_t i = 0; i < w->landmark_count; ++i) {
        smac_map_landmark *l = &w->landmarks[i];
        S(4, l->x); S(4, l->y);
        string_field(c, l->name, sizeof(l->name), 32);
    }
    for (size_t i = 0; i < w->tile_count; ++i) {
        smac_sim_tile *t = &w->tiles[i];
        U(1, t->altitude_level); U(1, t->contour); U(1, t->region); U(1, t->rockiness);
        U(1, t->rainfall_raw); U(1, t->visibility_mask);
        uint8_t owner = (uint8_t)scalar(c, 1, (uint8_t)t->owner);
        if (c->in) t->owner = owner >= 128 ? (int8_t)((int)owner - 256) : (int8_t)owner;
        U(2, t->landmarks); U(4, t->items);
    }
    for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        smac_sim_faction *f = &w->factions[i];
        U(1, f->active); U(1, f->is_human); U(1, f->hotseat_seat);
        STR(f->file_stem); STR(f->formal_name); STR(f->leader_name);
        S(4, f->energy_credits); S(4, f->research_accum);
        U(4, f->bases_founded); U(4, f->tech_count);
        U(8, f->tech_mask[0]); U(8, f->tech_mask[1]); S(4, f->research_target);
        for (size_t j = 0; j < SMAC_RULES_SOCIO_CATEGORIES; ++j) U(1, f->socio[j]);
        U(1, f->alloc_econ); U(1, f->alloc_psych); U(1, f->alloc_labs); U(1, f->difficulty);
        U(4, f->tried_chassis_mask); U(8, f->tried_weapon_mask); U(4, f->tried_armor_mask);
        if (version >= 5) {
            for (size_t j = 0; j < SMAC_SIM_MAX_FACTIONS; ++j) U(2, f->diplo_flags[j]);
            for (size_t j = 0; j < SMAC_SIM_MAX_FACTIONS; ++j) U(1, f->truce_turns[j]);
            for (size_t j = 0; j < SMAC_SIM_MAX_FACTIONS; ++j) U(1, f->loan_turns[j]);
            for (size_t j = 0; j < SMAC_SIM_MAX_FACTIONS; ++j) S(4, f->loan_payment[j]);
            for (size_t j = 0; j < SMAC_SIM_MAX_FACTIONS; ++j) S(1, f->attitude[j]);
            U(1, f->integrity); U(1, f->minor_atrocities); U(1, f->major_atrocities);
            U(1, f->sanctions_turns); U(1, f->council_expelled);
            if (version >= 6) { U(2, f->transcendent_thoughts); U(1, f->eliminated); }
            if (version >= 8) U(1, f->captured_by);
        }
        if (version >= 12) {
            U(1, f->sat_hydro); U(1, f->sat_nessus); U(1, f->sat_power); U(1, f->sat_defense);
        }
    }
    for (size_t i = 0; i < w->proto_count; ++i) {
        smac_sim_proto *p = &w->protos[i];
        U(1, p->active); U(1, p->chassis_id); U(1, p->weapon_id); U(1, p->armor_id);
        U(1, p->reactor_id); U(1, p->triad); U(1, p->speed); U(1, p->carry_capacity);
        U(1, p->cost); U(1, p->plan); U(1, p->is_psi_weapon); U(1, p->is_psi_armor);
        S(2, p->offense); S(2, p->defense); S(2, p->preq_tech);
        U(4, p->ability_flags);
        string_field(c, p->name, sizeof(p->name), 32);
        U(1, p->flags); U(1, p->obsolete_mask);
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        smac_sim_unit *u = &w->units[i];
        U(4, u->id); U(1, u->alive); U(1, u->faction_id); U(1, u->morale); U(1, u->order);
        U(2, u->terraform_turns);
        U(2, u->proto_id); S(2, u->x); S(2, u->y); S(2, u->hp); S(2, u->max_hp);
        S(2, u->moves_thirds); S(2, u->max_moves_thirds); S(2, u->home_base_id);
        U(1, u->state_flags);
        U(4, u->transport_id); U(1, u->air_turns_out);
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        smac_sim_base *b = &w->bases[i];
        U(4, b->id); U(1, b->alive); U(1, b->faction_id); U(1, b->pop_size);
        U(1, b->prod_is_facility); U(2, b->prod_id); S(2, b->x); S(2, b->y);
        S(4, b->nutrients_stored); S(4, b->minerals_stored);
        U(4, b->worked_mask); U(8, b->facilities_mask[0]); U(8, b->facilities_mask[1]);
        S(4, b->nutrients_net); S(4, b->minerals_net); S(4, b->energy_net);
        S(4, b->economy_out); S(4, b->labs_out); S(4, b->psych_out); STR(b->name);
        U(1, b->specialist_count);
        for (size_t j = 0; j < SMAC_SIM_MAX_BASE_SPECS; ++j) U(1, b->specialist_types[j]);
        U(1, b->drones); U(1, b->talents);
        uint8_t state_flags = b->state_flags;
        if (!c->in && version < 12) state_flags &= (uint8_t)~SMAC_BASE_FLAG_NODE_LINKED;
        U(1, state_flags);
        if (c->in) b->state_flags = state_flags;
        S(4, b->energy_ineff); S(4, b->eco_damage);
        if (version >= 5) U(1, b->probe_riot_turns);
        if (version >= 12) U(1, b->nerve_staple_turns);
        else if (c->in && (b->state_flags & SMAC_BASE_FLAG_OBJECTIVE_LEGACY)) {
            b->state_flags &= (uint8_t)~SMAC_BASE_FLAG_OBJECTIVE_LEGACY;
            b->state_flags |= SMAC_BASE_FLAG_OBJECTIVE;
        }
    }
    if (version >= 5) {
        U(4, w->next_offer_id);
        for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i) {
            smac_diplo_offer *o = &w->offers[i];
            U(4, o->id);
            U(1, o->active); U(1, o->kind); U(1, o->from_faction); U(1, o->to_faction);
            U(1, o->give_maps); U(1, o->want_maps); U(1, o->give_commlink); U(1, o->want_commlink);
            S(2, o->give_tech); S(2, o->want_tech);
            S(4, o->give_energy); S(4, o->want_energy); S(4, o->give_loan_payment);
            U(1, o->give_loan_turns);
            U(4, o->give_base_id); U(4, o->want_base_id); U(4, o->created_turn);
        }
        smac_council_state *s = &w->council;
        U(1, s->governor_faction); U(1, s->global_trade_pact); U(1, s->charter_repealed);
        U(1, s->core_salvaged); U(1, s->solar_shade_level); U(1, s->polar_caps_melted);
        U(4, s->last_council_turn);
        U(1, s->session_active); U(1, s->caller_faction); U(1, s->proposal_idx);
        U(1, s->candidate_a); U(1, s->candidate_b); U(1, s->eligible_mask); U(1, s->voted_mask);
        for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) U(1, s->votes[i]);
        U(1, s->last_passed); U(1, s->last_proposal_idx);
        U(1, w->victory_type); U(1, w->victory_faction);
        if (version >= 6) {
            U(4, w->game_rules); U(4, w->victory_turn);
            U(1, w->victory_winners_mask); U(1, w->game_continued);
            U(1, w->corner_market_faction); U(4, w->corner_market_turn);
            U(1, w->council_defied_mask);
            U(1, w->council_supreme_leader);
            if (version >= 7) { U(1, w->sunspot_turns); S(1, w->native_life_bias); }
        }
    }
}
#undef STR
#undef S
#undef U

static size_t native_size_for(const smac_world *w, uint32_t version)
{
    if (w->landmark_count > SMAC_MAP_MAX_LANDMARKS || w->tile_count > UINT32_MAX ||
        w->proto_count > SMAC_SIM_MAX_PROTOS || w->unit_count > SMAC_SIM_MAX_UNITS ||
        w->base_count > SMAC_SIM_MAX_BASES) return 0;
    const unsigned faction_bytes = version == 4 ? FACTION_BYTES_V4 :
                                   version == 5 ? FACTION_BYTES_V5 :
                                   version <= 7 ? FACTION_BYTES_V6 :
                                   version <= 11 ? FACTION_BYTES_V8 : FACTION_BYTES_V12;
    const unsigned base_bytes = version == 4 ? BASE_BYTES_V4 :
                                version <= 11 ? BASE_BYTES_V5 : BASE_BYTES_V12;
    const unsigned tail_bytes = version == 4 ? 0 :
                                version == 5 ? DIPLO_TAIL_BYTES_V5 :
                                version == 6 ? DIPLO_TAIL_BYTES_V6 :
                                version <= 8 ? DIPLO_TAIL_BYTES_V7 :
                                version == 9 ? DIPLO_TAIL_BYTES_V9 : version == 10 ? DIPLO_TAIL_BYTES_V10 : DIPLO_TAIL_BYTES;
    uint64_t size = HEADER_BYTES + CHECKSUM_BYTES + SMAC_SIM_MAX_FACTIONS * faction_bytes
        + w->landmark_count * 40u + w->tile_count * UINT64_C(13) + w->proto_count * PROTO_BYTES
        + w->unit_count * UNIT_BYTES
        + w->base_count * (base_bytes + SMAC_SIM_MAX_BASE_SPECS + SMAC_SIM_NAME_BYTES)
        + tail_bytes;
    return size <= SMAC_SIM_MAX_NATIVE_BYTES && size <= SIZE_MAX ? (size_t)size : 0;
}

static uint64_t checksum(const uint8_t *buf, size_t size)
{
    struct smac_replay hash;
    smac_replay_init(&hash);
    smac_replay_mix_mem(&hash, buf, size);
    return smac_replay_digest(&hash);
}

static int valid_records(const smac_world *w);

static int live_base_yields_match(const smac_world *w)
{
    if (!w->base_count) return 1;
    smac_sim_base *bases = malloc(w->base_count * sizeof(*bases));
    if (!bases) return 0;
    memcpy(bases, w->bases, w->base_count * sizeof(*bases));
    smac_world probe = *w;
    probe.bases = bases;
    const unsigned mood_flags = SMAC_BASE_FLAG_RIOT | SMAC_BASE_FLAG_GOLDEN_AGE;
    for (size_t i = 0; i < probe.base_count; ++i) {
        const smac_sim_base *cached = &w->bases[i];
        const smac_sim_base *b = &bases[i];
        if (!b->alive) continue;
        smac_sim_recalc_base(&probe, i);
        if (b->nutrients_net != cached->nutrients_net ||
            b->minerals_net != cached->minerals_net ||
            b->energy_net != cached->energy_net ||
            b->economy_out != cached->economy_out ||
            b->labs_out != cached->labs_out ||
            b->psych_out != cached->psych_out ||
            b->drones != cached->drones ||
            b->talents != cached->talents ||
            b->energy_ineff != cached->energy_ineff ||
            b->eco_damage != cached->eco_damage ||
            (b->state_flags & mood_flags) != (cached->state_flags & mood_flags)) {
            free(bases);
            return 0;
        }
    }
    free(bases);
    return 1;
}

int smac_world_save_native(const smac_world *w, uint8_t **out_buf, size_t *out_len)
{
    if (!w || !smac_sim_valid_rules_ptrs(w->rules) ||
        !out_buf || !out_len || !w->tiles || !w->protos ||
        w->axis_x < 2 || w->axis_x > SMAC_MAP_MAX_AXIS || w->axis_x % 2 ||
        w->axis_y < 2 || w->axis_y > SMAC_MAP_MAX_AXIS ||
        !w->active_faction || w->active_faction >= SMAC_SIM_MAX_FACTIONS ||
        w->tile_count != (uint64_t)w->axis_x * w->axis_y / 2u) return -1;
    size_t fixed_len = native_size_for(w, SMAC_SIM_NATIVE_VERSION);
    if (!fixed_len || (w->unit_count && !w->units) || (w->base_count && !w->bases)) return -1;
    if (!valid_records(w) || !live_base_yields_match(w)) return -1;

    uint8_t custom_mask = 0;
    char *blobs[SMAC_SIM_MAX_FACTIONS] = {0};
    size_t blob_lens[SMAC_SIM_MAX_FACTIONS] = {0};
    size_t len = fixed_len;
    int rc = -1;
    for (size_t i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        if (!w->custom_factions[i]) continue;
        if (smac_faction_serialize(w->custom_factions[i], &blobs[i], &blob_lens[i]) ||
            !blob_lens[i] || blob_lens[i] > SMAC_TXT_MAX_FILE_BYTES ||
            blob_lens[i] > SIZE_MAX - CUSTOM_FACTION_HEADER_BYTES)
            goto cleanup;
        size_t extra = CUSTOM_FACTION_HEADER_BYTES + blob_lens[i];
        if (extra > SMAC_SIM_MAX_NATIVE_BYTES - len) goto cleanup;
        len += extra;
        custom_mask |= (uint8_t)(1u << i);
    }
    if (w->scenario.active) {
        if ((size_t)SCENARIO_PAYLOAD_BYTES > SMAC_SIM_MAX_NATIVE_BYTES - len) goto cleanup;
        len += SCENARIO_PAYLOAD_BYTES;
    }

    uint8_t *buf = malloc(len);
    if (!buf) goto cleanup;
    smac_world view = *w;
    memcpy(buf, magic, sizeof(magic));
    codec stream = {.out = buf, .pos = sizeof(magic)};
    scalar(&stream, 4, SMAC_SIM_NATIVE_VERSION);
    header(&stream, &view);
    records(&stream, &view, SMAC_SIM_NATIVE_VERSION);
    scalar(&stream, 1, custom_mask);
    for (size_t i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        if (!blobs[i]) continue;
        smac_faction *cf = view.custom_factions[i];
        string_field(&stream, cf->file_stem, sizeof cf->file_stem, SMAC_RULES_MAX_ID);
        string_field(&stream, cf->section_key, sizeof cf->section_key, SMAC_RULES_MAX_ID);
        scalar(&stream, 4, blob_lens[i]);
        memcpy(stream.out + stream.pos, blobs[i], blob_lens[i]);
        stream.pos += blob_lens[i];
    }
    scalar(&stream, 1, w->scenario.active);
    if (w->scenario.active) {
        scalar(&stream, 4, w->scenario.flags);
        scalar(&stream, 4, w->scenario.start_year);
        scalar(&stream, 4, w->scenario.end_year);
        scalar(&stream, 4, (uint32_t)w->scenario.objective_victory_count);
        scalar(&stream, 4, (uint32_t)w->scenario.objective_instant_count);
        scalar(&stream, 4, (uint32_t)w->scenario.param_a);
        scalar(&stream, 4, (uint32_t)w->scenario.param_b);
    }
    scalar(&stream, 1, w->smart_ai ? 1u : 0u);
    scalar(&stream, 1, w->bugfix_rules ? 1u : 0u);
    scalar(&stream, CHECKSUM_BYTES, checksum(buf, stream.pos));
    *out_buf = buf;
    *out_len = len;
    rc = 0;

cleanup:
    for (size_t i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i) free(blobs[i]);
    return rc;
}

static int valid_tile(const smac_world *w, int16_t x, int16_t y, size_t *idx)
{
    return x >= 0 && (uint32_t)x < w->axis_x && !smac_world_tile_index(w, x, y, idx);
}

static unsigned popcount_u64(uint64_t x)
{
    unsigned n = 0;
    while (x) {
        x &= x - 1;
        ++n;
    }
    return n;
}

static int active_faction(const smac_world *w, unsigned id)
{
    return id > 0 && id < SMAC_SIM_MAX_FACTIONS && w->factions[id].active;
}

static int valid_diplomacy(const smac_world *w)
{
    const unsigned stance_mask = SMAC_DIPLO_TRUCE | SMAC_DIPLO_TREATY |
                                 SMAC_DIPLO_PACT | SMAC_DIPLO_VENDETTA;
    const unsigned symmetric_mask = SMAC_DIPLO_COMMLINK | stance_mask;
    for (unsigned a = 0; a < SMAC_SIM_MAX_FACTIONS; ++a) {
        const smac_sim_faction *f = &w->factions[a];
        if (f->integrity > 4 || f->council_expelled > 1) return 0;
        for (unsigned b = 0; b < SMAC_SIM_MAX_FACTIONS; ++b) {
            unsigned flags = f->diplo_flags[b], truce = f->truce_turns[b];
            unsigned loan = f->loan_turns[b];
            int32_t payment = f->loan_payment[b];
            int attitude = f->attitude[b];
            if (a == b || !active_faction(w, a) || !active_faction(w, b)) {
                if (flags || truce || loan || payment || attitude) return 0;
                continue;
            }
            if ((flags & ~SMAC_DIPLO_VALID_MASK) ||
                (flags && !(flags & SMAC_DIPLO_COMMLINK)) ||
                attitude < -100 || attitude > 100 || loan > 50 || payment < 0 ||
                (loan == 0) != (payment == 0)) return 0;
            if (a < b) {
                const smac_sim_faction *other = &w->factions[b];
                unsigned reverse = other->diplo_flags[a];
                unsigned stance = flags & stance_mask;
                if (((flags ^ reverse) & symmetric_mask) || (stance & (stance - 1u)) ||
                    truce != other->truce_turns[a] ||
                    ((flags & SMAC_DIPLO_TRUCE) ? truce == 0 || truce > 20 : truce != 0))
                    return 0;
                if (((flags | reverse) & SMAC_DIPLO_SURRENDERED) &&
                    (!(flags & SMAC_DIPLO_PACT) ||
                     ((flags & reverse) & SMAC_DIPLO_SURRENDERED))) return 0;
            }
        }
    }

    for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i) {
        const smac_diplo_offer *o = &w->offers[i];
        if (!o->active) {
            if (o->id || o->kind || o->from_faction || o->to_faction ||
                o->give_maps || o->want_maps || o->give_commlink || o->want_commlink ||
                o->give_tech || o->want_tech || o->give_energy || o->want_energy ||
                o->give_loan_payment || o->give_loan_turns ||
                o->give_base_id || o->want_base_id || o->created_turn) return 0;
            continue;
        }
        if (o->active != 1 || !o->id || o->id >= w->next_offer_id ||
            !o->kind || o->kind >= SMAC_OFFER_COUNT ||
            !active_faction(w, o->from_faction) || !active_faction(w, o->to_faction) ||
            o->from_faction == o->to_faction ||
            !(w->factions[o->from_faction].diplo_flags[o->to_faction] & SMAC_DIPLO_COMMLINK) ||
            o->give_maps > 1 || o->want_maps > 1 ||
            o->give_energy < 0 || o->want_energy < 0 ||
            o->give_loan_payment < 0 || o->give_loan_turns > 50 ||
            (o->give_loan_turns == 0) != (o->give_loan_payment == 0) ||
            o->give_tech < -1 || o->give_tech >= 128 ||
            o->want_tech < -1 || o->want_tech >= 128 ||
            (o->give_commlink && !active_faction(w, o->give_commlink)) ||
            (o->want_commlink && !active_faction(w, o->want_commlink))) return 0;
        size_t base_idx;
        if ((o->give_base_id && (smac_sim_find_base_index(w, o->give_base_id, &base_idx) ||
                                 !w->bases[base_idx].alive)) ||
            (o->want_base_id && (smac_sim_find_base_index(w, o->want_base_id, &base_idx) ||
                                 !w->bases[base_idx].alive))) return 0;
        for (size_t j = 0; j < i; ++j) {
            if (w->offers[j].active && w->offers[j].id == o->id) return 0;
        }
    }
    return 1;
}

static int valid_council(const smac_world *w)
{
    const smac_council_state *s = &w->council;
    if ((s->governor_faction && !active_faction(w, s->governor_faction)) ||
        s->global_trade_pact > 1 || s->charter_repealed > 1 || s->core_salvaged > 1 ||
        s->polar_caps_melted > 1 || s->session_active > 1 || s->last_passed > 1 ||
        s->solar_shade_level > 3 || s->last_proposal_idx >= SMAC_PROPOSAL_COUNT) return 0;
    if (!s->session_active) return 1;
    if (!active_faction(w, s->caller_faction) || w->factions[s->caller_faction].council_expelled ||
        s->proposal_idx >= SMAC_PROPOSAL_COUNT || !s->eligible_mask || (s->eligible_mask & 1u) ||
        (s->voted_mask & ~s->eligible_mask) || s->voted_mask == s->eligible_mask) return 0;
    int election = s->proposal_idx <= SMAC_PROPOSAL_SUPREME_LEADER;
    if (election &&
        (s->candidate_a == s->candidate_b ||
         s->candidate_a >= SMAC_SIM_MAX_FACTIONS || s->candidate_b >= SMAC_SIM_MAX_FACTIONS ||
         !(s->eligible_mask & (1u << s->candidate_a)) ||
         !(s->eligible_mask & (1u << s->candidate_b)))) return 0;
    for (unsigned f = 0; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        unsigned bit = 1u << f;
        unsigned vote = s->votes[f];
        if ((s->eligible_mask & bit) &&
            (!active_faction(w, f) || w->factions[f].council_expelled)) return 0;
        if (!(s->voted_mask & bit)) {
            if (vote) return 0;
        } else if (election) {
            if (vote && vote != s->candidate_a && vote != s->candidate_b) return 0;
        } else if (vote > 2 && (vote != 3 || f != s->governor_faction)) {
            return 0;
        }
    }
    return 1;
}

static int is_winning_victory(uint8_t type)
{
    return (type >= SMAC_VICTORY_CONQUEST && type <= SMAC_VICTORY_TIME) ||
           type == SMAC_VICTORY_PROGENITOR || type == SMAC_VICTORY_SCENARIO;
}

static int valid_records(const smac_world *w)
{
    if (w->custom_factions[0] || w->factions[0].is_human || w->factions[0].hotseat_seat != 0 ||
        !w->next_unit_id || !w->next_base_id ||
        !w->factions[w->active_faction].active) return 0;
    for (size_t i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        const smac_faction *cf = w->custom_factions[i];
        const smac_sim_faction *f = &w->factions[i];
        if (cf && (!f->active || smac_faction_validate(w->rules, cf) ||
                   !memchr(f->file_stem, 0, sizeof f->file_stem) ||
                   !memchr(f->formal_name, 0, sizeof f->formal_name) ||
                   !memchr(f->leader_name, 0, sizeof f->leader_name) ||
                   strcmp(cf->file_stem, f->file_stem) ||
                   strcmp(cf->formal_name, f->formal_name) ||
                   strcmp(cf->leader_name, f->leader_name))) return 0;
    }
    if (!valid_diplomacy(w) || !valid_council(w) ||
        (w->game_rules & ~(uint32_t)SMAC_RULE_VALID_MASK) ||
        w->game_continued > 1 || w->victory_type >= SMAC_VICTORY_COUNT ||
        w->victory_turn > w->turn ||
        w->native_life_bias < -1 || w->native_life_bias > 1) return 0;
    if (w->scenario.active > 1u) return 0;
    if (!w->scenario.active) {
        if (w->victory_type == SMAC_VICTORY_SCENARIO || w->scenario.flags ||
            w->scenario.start_year || w->scenario.end_year ||
            w->scenario.objective_victory_count || w->scenario.objective_instant_count ||
            w->scenario.param_a || w->scenario.param_b) return 0;
    } else {
        if ((w->scenario.end_year && w->scenario.end_year < w->scenario.start_year) ||
            w->scenario.objective_victory_count < 0 ||
            w->scenario.objective_victory_count > SMAC_SCENARIO_OBJ_DISABLED ||
            w->scenario.objective_instant_count < 0 ||
            w->scenario.objective_instant_count > SMAC_SCENARIO_OBJ_DISABLED) return 0;
    }
    if (w->victory_type == SMAC_VICTORY_NONE || w->victory_type == SMAC_VICTORY_DEFEAT) {
        if (w->victory_faction || w->victory_winners_mask || w->game_continued ||
            (w->victory_type == SMAC_VICTORY_NONE && w->victory_turn)) return 0;
    } else {
        if (!active_faction(w, w->victory_faction)) return 0;
        unsigned primary = 1u << w->victory_faction;
        if (w->victory_type == SMAC_VICTORY_RETIREMENT) {
            if (w->victory_winners_mask || w->game_continued) return 0;
        } else if (!(w->victory_winners_mask & primary) ||
                   ((w->victory_type == SMAC_VICTORY_TIME ||
                     w->victory_type == SMAC_VICTORY_PROGENITOR) &&
                    w->victory_winners_mask != primary) ||
                   (w->victory_type == SMAC_VICTORY_PROGENITOR &&
                    !smac_sim_faction_is_alien(w, w->victory_faction))) return 0;
    }
    if (w->corner_market_faction) {
        if (!active_faction(w, w->corner_market_faction) ||
            w->factions[w->corner_market_faction].eliminated ||
            w->corner_market_turn <= w->turn) return 0;
    } else if (w->corner_market_turn) return 0;
    for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        const smac_sim_faction *f = &w->factions[i];
        unsigned bit = 1u << i;
        if (f->sat_hydro > 64 || f->sat_nessus > 64 || f->sat_power > 64 || f->sat_defense > 64 ||
            f->eliminated > 1 || (!f->active && (f->eliminated || f->transcendent_thoughts)) ||
            (f->captured_by && (!i || !f->active || !f->eliminated ||
                                f->captured_by == i || !active_faction(w, f->captured_by) ||
                                w->factions[f->captured_by].eliminated)) ||
            ((w->victory_winners_mask & bit) && (!i || !f->active)) ||
            ((w->council_defied_mask & bit) && (!i || !f->active || f->eliminated)) ||
            f->tech_count != popcount_u64(f->tech_mask[0]) +
                             popcount_u64(f->tech_mask[1])) return 0;
    }
    if (w->council_supreme_leader) {
        uint8_t leader = w->council_supreme_leader;
        if (!active_faction(w, leader) || w->factions[leader].eliminated ||
            !w->council_defied_mask || (w->council_defied_mask & (1u << leader)) ||
            w->victory_type || w->game_continued ||
            !(w->game_rules & SMAC_RULE_VICTORY_DIPLOMATIC)) return 0;
    } else if (w->council_defied_mask) {
        return 0;
    }
    uint8_t seat_mask = 0;
    for (size_t i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        const smac_sim_faction *f = &w->factions[i];
        if (f->active) {
            for (size_t c = 0; c < SMAC_RULES_SOCIO_CATEGORIES; ++c) {
                if (f->socio[c] >= SMAC_RULES_SOCIO_MODELS_PER_CAT) return 0;
            }
            int32_t cap = smac_sim_alloc_cap(w, (uint8_t)i);
            if (f->alloc_econ > cap || f->alloc_psych > cap || f->alloc_labs > cap) return 0;
            if (f->alloc_econ % 10 || f->alloc_psych % 10 || f->alloc_labs % 10 ||
                (unsigned)f->alloc_econ + f->alloc_psych + f->alloc_labs != 100u ||
                f->difficulty >= SMAC_RULES_DIFF_LEVELS) return 0;
        }
        unsigned seat = f->hotseat_seat;
        if (!f->is_human) {
            if (seat != 0) return 0;
            continue;
        }
        if (!f->active || seat < 1 || seat > SMAC_SIM_MAX_HUMANS) return 0;
        uint8_t bit = (uint8_t)(1u << (seat - 1));
        if (seat_mask & bit) return 0;
        seat_mask |= bit;
    }

    for (size_t i = 0; i < w->proto_count; ++i) {
        const smac_sim_proto *p = &w->protos[i];
        if (p->flags & ~SMAC_PROTO_FLAG_PROTOTYPED) return 0;
        if (p->active &&
            (p->triad > 2 || p->is_psi_weapon > 1 || p->is_psi_armor > 1 ||
             (p->is_psi_weapon && p->offense != 0) ||
             (p->is_psi_armor && p->defense != 0))) return 0;
    }

    /* native_size has already checked both record counts. */
    size_t count = w->unit_count > w->base_count ? w->unit_count : w->base_count;
    size_t cap = 1;
    while (cap < count * 2) cap <<= 1;
    uint32_t *seen = calloc(cap, sizeof(*seen));
    if (!seen) return 0;
    uint8_t *worked_by = NULL;
    size_t mask = cap - 1;
    size_t idx;
    uint8_t occupied[(SMAC_MAP_MAX_AXIS * SMAC_MAP_MAX_AXIS / 2 + 7) / 8] = {0};
    uint8_t unit_occ[(SMAC_MAP_MAX_AXIS * SMAC_MAP_MAX_AXIS / 2 + 7) / 8] = {0};
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive) continue;
        if (!valid_tile(w, u->x, u->y, &idx) ||
            u->faction_id >= SMAC_SIM_MAX_FACTIONS || u->proto_id >= w->proto_count ||
            (u->faction_id != 0 && !w->factions[u->faction_id].active) ||
            !u->id || u->id >= w->next_unit_id ||
            u->hp <= 0 || u->max_hp <= 0 || u->hp > u->max_hp ||
            u->moves_thirds < 0 || u->max_moves_thirds < 0 ||
            u->moves_thirds > u->max_moves_thirds ||
            (u->state_flags & ~(SMAC_UNIT_FLAG_MOVED | SMAC_UNIT_FLAG_MONOLITH |
                                SMAC_UNIT_FLAG_DROPPED)) != 0u ||
            u->morale > 6 ||
            !w->protos[u->proto_id].active || u->home_base_id < -1 ||
            (u->home_base_id >= 0 &&
             ((size_t)u->home_base_id >= w->base_count ||
              !w->bases[u->home_base_id].alive ||
              w->bases[u->home_base_id].faction_id != u->faction_id))) goto invalid;
        if (u->transport_id) {
            size_t ti;
            if (smac_sim_find_unit_index(w, u->transport_id, &ti)) goto invalid;
            const smac_sim_unit *trans = &w->units[ti];
            if (trans->x != u->x || trans->y != u->y ||
                !smac_sim_transport_can_carry(w, trans, u) ||
                smac_sim_transport_load_count(w, trans->id) >
                    smac_sim_transport_capacity(w, trans)) goto invalid;
        }
        if (u->air_turns_out) {
            const smac_sim_proto *p = &w->protos[u->proto_id];
            int32_t max_range = smac_sim_air_max_range(w, u);
            if (p->triad != 2 || max_range <= 0 ||
                u->air_turns_out >= (uint8_t)max_range) goto invalid;
        }
        if (u->order < SMAC_ORDER_TERRAFORM_BASE) {
            if (u->terraform_turns != 0 ||
                (u->order != SMAC_ORDER_NONE && u->order != SMAC_ORDER_HOLD &&
                 u->order != SMAC_ORDER_SENTRY && !smac_sim_is_convoy_order(u->order)))
                goto invalid;
        } else if (u->order > SMAC_ORDER_TERRAFORM_BASE + 18 || !u->terraform_turns ||
                   !smac_sim_terraform_tile_legal(w, u,
                       (uint8_t)(u->order - SMAC_ORDER_TERRAFORM_BASE))) goto invalid;
        unit_occ[idx / 8] |= (uint8_t)(1u << (idx % 8));
        size_t slot = u->id & mask;
        while (seen[slot] && seen[slot] != u->id) slot = (slot + 1) & mask;
        if (seen[slot]) goto invalid;
        seen[slot] = u->id;
    }
    if (w->unit_count && w->base_count) memset(seen, 0, cap * sizeof(*seen));
    uint64_t seen_projects[2] = {0, 0};
    size_t fcount = w->rules && w->rules->facilities ? w->rules->facility_count : 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive) continue;
        if (!valid_tile(w, b->x, b->y, &idx) || !b->faction_id ||
            b->faction_id >= SMAC_SIM_MAX_FACTIONS || !b->pop_size ||
            !w->factions[b->faction_id].active || !b->id || b->id >= w->next_base_id ||
            b->specialist_count > b->pop_size || b->nerve_staple_turns > 10 ||
            (b->state_flags & ~(SMAC_BASE_FLAG_RIOT | SMAC_BASE_FLAG_GOLDEN_AGE |
                                SMAC_BASE_FLAG_HURRIED | SMAC_BASE_FLAG_OBJECTIVE |
                                SMAC_BASE_FLAG_SOLD_FAC | SMAC_BASE_FLAG_NODE_LINKED |
                                SMAC_BASE_FLAG_GATED)) != 0u ||
            (b->worked_mask & 1u) == 0u ||
            (b->worked_mask & ~((UINT32_C(1) << SMAC_SIM_BASE_RADIUS_TILES) - 1u)) != 0u)
            goto invalid;
        for (uint8_t s = 0; s < b->specialist_count; ++s) {
            if (!smac_sim_specialist_legal(w, b->faction_id, b->specialist_types[s])) {
                goto invalid;
            }
        }
        for (uint16_t fid = 0; fid < 128; ++fid) {
            if (!smac_sim_base_has_facility(b, fid)) continue;
            if (fid >= fcount) goto invalid;
            if (w->rules->facilities[fid].is_project) {
                uint64_t facility_bit = UINT64_C(1) << (fid % 64);
                if (seen_projects[fid / 64] & facility_bit) goto invalid;
                seen_projects[fid / 64] |= facility_bit;
            }
        }
        unsigned bit = 1u << (idx % 8);
        if (occupied[idx / 8] & bit) goto invalid;
        occupied[idx / 8] |= bit;
        size_t slot = b->id & mask;
        while (seen[slot] && seen[slot] != b->id) slot = (slot + 1) & mask;
        if (seen[slot]) goto invalid;
        seen[slot] = b->id;
    }

    worked_by = calloc(w->tile_count, 1);
    if (!worked_by) goto invalid;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive) continue;
        if (!valid_tile(w, b->x, b->y, &idx)) goto invalid;
        unsigned workers = 0;
        for (uint8_t s = 1; s < SMAC_SIM_BASE_RADIUS_TILES; ++s) {
            if (!(b->worked_mask & (UINT32_C(1) << s))) continue;
            int32_t dx, dy;
            size_t worked_idx;
            if (smac_sim_base_radius_offset(s, &dx, &dy) ||
                smac_world_tile_index(w, b->x + dx, b->y + dy, &worked_idx) ||
                worked_idx == idx ||
                (occupied[worked_idx / 8] & (1u << (worked_idx % 8)))) goto invalid;
            if (w->tiles[worked_idx].owner > 0 &&
                w->tiles[worked_idx].owner != (int8_t)b->faction_id) goto invalid;
            if (worked_by[worked_idx]) goto invalid;
            worked_by[worked_idx] = 1;
            ++workers;
        }
        if (workers + b->specialist_count > b->pop_size) goto invalid;
    }
    for (size_t i = 0; i < w->tile_count; ++i) {
        int has_base = (occupied[i / 8] & (1u << (i % 8))) != 0;
        int has_unit = (unit_occ[i / 8] & (1u << (i % 8))) != 0;
        if (((w->tiles[i].items & SMAC_ITEM_BASE) != 0) != has_base ||
            ((w->tiles[i].items & SMAC_ITEM_UNIT) != 0) != has_unit) goto invalid;
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && smac_sim_is_convoy_order(u->order) &&
            !smac_sim_convoy_tile_legal(w, u, u->order, NULL)) goto invalid;
    }
    free(worked_by);
    free(seen);
    return 1;

invalid:
    free(worked_by);
    free(seen);
    return 0;
}

int smac_world_load_native(const uint8_t *buf, size_t len, const smac_rules *rules, smac_world *out)
{
    smac_world tmp = {0};
    if (!buf || !smac_sim_valid_rules_ptrs(rules) || !out || len < HEADER_BYTES + CHECKSUM_BYTES ||
        len > SMAC_SIM_MAX_NATIVE_BYTES || memcmp(buf, magic, sizeof(magic))) return -1;
    const size_t end = len - CHECKSUM_BYTES;
    codec trailer = {.in = buf, .pos = end}, stream = {.in = buf, .pos = sizeof(magic)};
    uint64_t version = scalar(&stream, 4, 0);
    if (version < 4 || version > SMAC_SIM_NATIVE_VERSION ||
        scalar(&trailer, CHECKSUM_BYTES, 0) != checksum(buf, end)) return -1;
    header(&stream, &tmp);
    size_t fixed_len = native_size_for(&tmp, (uint32_t)version);
    uint64_t expected_fp = version == 4 ? smac_sim_rules_fingerprint_v4(rules)
                                        : smac_rules_fingerprint(rules);
    if (tmp.ruleset_is_expansion != (rules->is_expansion ? 1u : 0u) ||
        tmp.rules_fingerprint != expected_fp ||
        tmp.axis_x < 2 || tmp.axis_x > SMAC_MAP_MAX_AXIS || tmp.axis_x % 2 ||
        tmp.axis_y < 2 || tmp.axis_y > SMAC_MAP_MAX_AXIS ||
        tmp.tile_count != (size_t)tmp.axis_x * tmp.axis_y / 2u ||
        !fixed_len || (version < 9 ? fixed_len != len : len < fixed_len) ||
        !tmp.active_faction || tmp.active_faction >= SMAC_SIM_MAX_FACTIONS ||
        !(tmp.rng.s[0] | tmp.rng.s[1] | tmp.rng.s[2] | tmp.rng.s[3])) return -1;

    tmp.tiles = calloc(tmp.tile_count, sizeof(*tmp.tiles));
    tmp.protos = calloc(tmp.proto_count ? tmp.proto_count : 1, sizeof(*tmp.protos));
    if (tmp.unit_count) tmp.units = calloc(tmp.unit_count, sizeof(*tmp.units));
    if (tmp.base_count) tmp.bases = calloc(tmp.base_count, sizeof(*tmp.bases));
    if (!tmp.tiles || !tmp.protos || (tmp.unit_count && !tmp.units) ||
        (tmp.base_count && !tmp.bases)) goto fail;
    tmp.unit_cap = tmp.unit_count;
    tmp.base_cap = tmp.base_count;
    records(&stream, &tmp, (uint32_t)version);
    tmp.rules = rules;
    if (version >= 9) {
        uint8_t custom_mask = (uint8_t)scalar(&stream, 1, 0);
        if (custom_mask & 1u) goto fail;
        for (size_t i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i) {
            if (!(custom_mask & (1u << i))) continue;
            if (!tmp.factions[i].active || end - stream.pos < CUSTOM_FACTION_HEADER_BYTES)
                goto fail;
            char stem[SMAC_RULES_MAX_ID] = {0}, key[SMAC_RULES_MAX_ID] = {0};
            string_field(&stream, stem, sizeof stem, sizeof stem);
            string_field(&stream, key, sizeof key, sizeof key);
            uint64_t text_len = scalar(&stream, 4, 0);
            if (!text_len || text_len > SMAC_TXT_MAX_FILE_BYTES ||
                end - stream.pos < (size_t)text_len) goto fail;
            smac_faction *cf = calloc(1, sizeof *cf);
            if (!cf) goto fail;
            if (smac_faction_parse_text(stem, key, stream.in + stream.pos, (size_t)text_len, cf) ||
                smac_faction_validate(rules, cf)) {
                smac_faction_free(cf);
                free(cf);
                goto fail;
            }
            tmp.custom_factions[i] = cf;
            stream.pos += (size_t)text_len;
        }
    }
    if (version >= 10) {
        if (end - stream.pos < 1u) goto fail;
        tmp.scenario.active = (uint8_t)scalar(&stream, 1, 0);
        if (tmp.scenario.active > 1u) goto fail;
        if (tmp.scenario.active == 1u) {
            if (end - stream.pos < SCENARIO_PAYLOAD_BYTES) goto fail;
            tmp.scenario.flags = (uint32_t)scalar(&stream, 4, 0);
            tmp.scenario.start_year = (uint32_t)scalar(&stream, 4, 0);
            tmp.scenario.end_year = (uint32_t)scalar(&stream, 4, 0);
            tmp.scenario.objective_victory_count = (int32_t)signed_value(scalar(&stream, 4, 0), 4);
            tmp.scenario.objective_instant_count = (int32_t)signed_value(scalar(&stream, 4, 0), 4);
            tmp.scenario.param_a = (int32_t)signed_value(scalar(&stream, 4, 0), 4);
            tmp.scenario.param_b = (int32_t)signed_value(scalar(&stream, 4, 0), 4);
        }
    }
    if (version >= 11) {
        if (end - stream.pos < 2u) goto fail;
        tmp.smart_ai = (uint8_t)scalar(&stream, 1, 0);
        tmp.bugfix_rules = (uint8_t)scalar(&stream, 1, 0);
        if (tmp.smart_ai > 1u || tmp.bugfix_rules > 1u) goto fail;
    }
    if (stream.pos != end) goto fail;
    if (version < 6) {
        tmp.game_rules = SMAC_RULE_DEFAULT_VICTORY;
        if (tmp.victory_type != SMAC_VICTORY_NONE) {
            tmp.victory_turn = tmp.turn;
            if (tmp.victory_type == SMAC_VICTORY_DEFEAT) tmp.victory_faction = 0;
            if (is_winning_victory(tmp.victory_type) &&
                active_faction(&tmp, tmp.victory_faction))
                tmp.victory_winners_mask = (uint8_t)(1u << tmp.victory_faction);
        }
    }
    if (version < 7) { tmp.sunspot_turns = 0; tmp.native_life_bias = 0; }
    if (version == 4) {
        tmp.rules_fingerprint = smac_rules_fingerprint(rules);
        tmp.next_offer_id = 1;
        for (size_t i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i) {
            if (tmp.factions[i].active) tmp.factions[i].integrity = 4;
        }
    }
    if (tmp.smart_ai > 1u || tmp.bugfix_rules > 1u) goto fail;
    if (!valid_records(&tmp)) goto fail;
    if (version == 4) smac_sim_update_contacts(&tmp);
    if (version < 12) {
        if (tmp.rules && tmp.rules->facilities) {
            for (size_t i = 0; i < tmp.base_count; ++i) {
                smac_sim_base *b = &tmp.bases[i];
                if (!b->alive || !b->faction_id || b->faction_id >= SMAC_SIM_MAX_FACTIONS) continue;
                smac_sim_faction *f = &tmp.factions[b->faction_id];
                for (uint16_t fid = 0; fid < 128 && fid < tmp.rules->facility_count; ++fid) {
                    if (!smac_sim_base_has_facility(b, fid)) continue;
                    const char *name = tmp.rules->facilities[fid].name;
                    uint8_t *counter = NULL;
                    if (!strcmp(name, "Sky Hydroponics Lab")) counter = &f->sat_hydro;
                    else if (!strcmp(name, "Nessus Mining Station")) counter = &f->sat_nessus;
                    else if (!strcmp(name, "Orbital Power Transmitter")) counter = &f->sat_power;
                    else if (!strcmp(name, "Orbital Defense Pod")) counter = &f->sat_defense;
                    if (counter) {
                        if (*counter < 64) ++*counter;
                        b->facilities_mask[fid / 64] &= ~(UINT64_C(1) << (fid % 64));
                    }
                }
            }
        }
        /* Legacy caches predate the new facility and project yield effects. */
        for (size_t i = 0; i < tmp.base_count; ++i)
            if (tmp.bases[i].alive) smac_sim_recalc_base(&tmp, i);
    } else if (!live_base_yields_match(&tmp)) goto fail;
    uint32_t seat = tmp.active_seat_player;
    smac_sim_sync_active_seat(&tmp);
    if (tmp.active_seat_player != seat) goto fail;
    smac_world_free(out);
    *out = tmp;
    return 0;

fail:
    smac_world_free(&tmp);
    return -1;
}
