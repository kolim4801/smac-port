/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/world.h"
#include "sim/internal.h"
#include "core/replay.h"
#include "native_save_fixture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #e); exit(EXIT_FAILURE); \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REJECT(w, e) do { \
    unsigned char snapshot[sizeof(w)]; \
    memcpy(snapshot, &(w), sizeof(w)); \
    uint64_t before = smac_world_hash(&(w)); \
    CHECK((e) != 0); \
    CHECK(!memcmp(snapshot, &(w), sizeof(w)) && smac_world_hash(&(w)) == before); \
} while (0)

enum { SIDE = 48, TILES = SIDE * SIDE / 2, COLONY, SCOUT, ARTIFACT, CARRIER, BUSTER };
enum { SETTLER = 0, GUARD, RELIC, SHIP, MISSILE };
static const uint64_t seed = UINT64_C(0x123456789abcdef0);
static smac_rule_row rows[70] = {
    [0] = {1, {1}, {3}}, [5] = {1, {1}, {3}}, [6] = {1, {1}, {2}},
    [17] = {2, {1, 1}, {3, 2}}, [61] = {1, {1}, {1}}, [69] = {1, {1}, {1}}
};
static smac_resource_info resources[9] = {
    [0] = {"Water", 1, 0, 0, 0}, [1] = {"Center", 3, 2, 3, 0}
};
static smac_chassis chassis[] = {
    {.name = "Foot", .speed = 2}, {.name = "Hull", .speed = 2, .triad = 1},
    {.name = "Rocket", .speed = 8, .triad = 2, .missile = 1}
};
static smac_reactor reactors[] = {{.power = 1}};
static smac_weapon weapons[] = {
    {.name = "Tool"}, {.name = "Kinetic", .offense = 24}, {.name = "Payload", .offense = 99}
};
static smac_defense defenses[] = {{.name = "Bare"}, {.name = "Shell", .defense = 1}};
static smac_unit_proto units[] = {
    {.name = "Settler", .chassis_name = "Foot", .weapon_name = "Tool",
     .defense_name = "Bare", .plan = 8, .cost = 100, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Guard", .chassis_name = "Foot", .weapon_name = "Kinetic",
     .defense_name = "Shell", .cost = 100, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Relic", .chassis_name = "Foot", .weapon_name = "Tool",
     .defense_name = "Bare", .plan = 12, .cost = 100, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Carrier", .chassis_name = "Hull", .weapon_name = "Tool",
     .defense_name = "Shell", .plan = 7, .cost = 100, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Missile", .chassis_name = "Rocket", .weapon_name = "Payload",
     .defense_name = "Bare", .plan = 5, .cost = 100, .preq_idx = SMAC_PREQ_NONE}
};
static smac_facility facilities[] = {
    {.name = "Headquarters", .cost = 100, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Empath Guild", .is_project = 1, .cost = 100, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Planetary Datalinks", .is_project = 1, .cost = 100, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Clinical Immortality", .is_project = 1, .cost = 100, .preq_idx = SMAC_PREQ_NONE},
    {.name = "Pressure Dome", .cost = 100, .preq_idx = SMAC_PREQ_NONE}
};
static smac_faction factions[] = {
    {.file_stem = "FAC1", .favored = {.model = "Preferred"}, .aversion = {.model = "Disliked"},
     .mods = {{.kind = "COMMERCE", .value = "2"}}, .mod_count = 1},
    {.file_stem = "FAC2"}, {.file_stem = "FAC3"}, {.file_stem = "FAC4"},
    {.file_stem = "FAC5"}, {.file_stem = "FAC6"}, {.file_stem = "FAC7"}
};
static smac_socio_model models[SMAC_RULES_SOCIO_MODELS] = {
    [1] = {.name = "Preferred", .slot_idx = 1, .preq_idx = SMAC_PREQ_NONE,
           .deltas = {[SMAC_SOCIO_ECONOMY] = 3}},
    [2] = {.name = "Disliked", .slot_idx = 2, .preq_idx = SMAC_PREQ_NONE}
};
static smac_tech techs[] = {
    {.name = "Trade Theory", .flags = 0x04}, {.name = "Optics"}, {.name = "Shared Theory"}
};
static const smac_rules rules = {
    .rules = rows, .rule_count = COUNT(rows), .resources = resources, .resource_count = COUNT(resources),
    .chassis = chassis, .chassis_count = COUNT(chassis), .reactors = reactors, .reactor_count = COUNT(reactors),
    .weapons = weapons, .weapon_count = COUNT(weapons), .defenses = defenses, .defense_count = COUNT(defenses),
    .units = units, .unit_count = COUNT(units), .facilities = facilities, .facility_count = COUNT(facilities),
    .factions = factions, .faction_count = COUNT(factions), .techs = techs, .tech_count = COUNT(techs),
    .socio_models = models, .socio_model_count = COUNT(models)
};

static smac_map synthetic_map(smac_map_tile tiles[TILES])
{
    for (size_t i = 0; i < TILES; ++i)
        tiles[i] = (smac_map_tile){{4u << 5, 0, 0, 1, 0, 0, 0x80, 0xff}};
    return (smac_map){.axis_x = SIDE, .axis_y = SIDE, .tiles = tiles, .tile_count = TILES};
}

static void rewrite_native_checksum(uint8_t *buf, size_t len)
{
    struct smac_replay hash;
    smac_replay_init(&hash);
    CHECK(len >= 8);
    len -= 8;
    smac_replay_mix_mem(&hash, buf, len);
    uint64_t digest = smac_replay_digest(&hash);
    for (unsigned i = 0; i < 8; ++i) buf[len + i] = (uint8_t)(digest >> (8 * i));
}

static void check_round_trip(smac_world *w)
{
    uint8_t *buf, *again;
    size_t len, again_len;
    smac_world loaded = {0};
    CHECK(!smac_world_save_native(w, &buf, &len));
    CHECK(!smac_world_load_native(buf, len, w->rules, &loaded));
    CHECK(smac_world_hash(w) == smac_world_hash(&loaded));
    CHECK(!smac_world_save_native(&loaded, &again, &again_len));
    CHECK(len == again_len && !memcmp(buf, again, len));
    free(again);
    free(buf);
    smac_world_free(w);
    *w = loaded;
}

static void advance(smac_world *w, unsigned seats)
{
    while (seats--) CHECK(!smac_world_end_turn(w));
}

static void next_faction(smac_world *w, uint8_t faction)
{
    for (unsigned i = 0; w->active_faction != faction; ++i) {
        CHECK(i < SMAC_SIM_MAX_FACTIONS);
        advance(w, 1);
    }
}

static void place(smac_world *w, size_t index, int16_t x, int16_t y)
{
    smac_sim_unit *u = &w->units[index];
    int16_t old_x = u->x, old_y = u->y;
    u->x = x;
    u->y = y;
    smac_sim_refresh_unit_tile_flag(w, old_x, old_y);
    smac_sim_refresh_unit_tile_flag(w, x, y);
}

static size_t unit_of(const smac_world *w, uint8_t faction, uint8_t plan)
{
    for (size_t i = 0; i < w->unit_count; ++i)
        if (w->units[i].alive && w->units[i].faction_id == faction &&
            w->protos[w->units[i].proto_id].plan == plan) return i;
    CHECK(0);
    return 0;
}

static void setup(smac_world *w)
{
    smac_map_tile tiles[TILES];
    smac_map map = synthetic_map(tiles);
    for (size_t i = 0; i < COUNT(models); ++i) {
        models[i].category_idx = i / 4;
        models[i].slot_idx = i % 4;
        models[i].preq_idx = SMAC_PREQ_NONE;
    }
    CHECK(!smac_world_init_from_map(w, &rules, &map, seed, 0x06));
    for (size_t i = 0; i < w->unit_count; ++i) {
        uint8_t f = w->units[i].faction_id;
        place(w, i, (int16_t)(4 + (f - 1) % 4 * 10), (int16_t)(4 + (f - 1) / 4 * 24));
    }
}

static uint32_t found(smac_world *w, int16_t x, int16_t y)
{
    size_t i = unit_of(w, w->active_faction, 8);
    uint32_t id;
    place(w, i, x, y);
    CHECK(!smac_world_found_base(w, w->units[i].id, "Outpost", &id));
    return id;
}

static void stance(smac_world *w, uint8_t a, uint8_t b, uint16_t flags)
{
    w->factions[a].diplo_flags[b] = w->factions[b].diplo_flags[a] = SMAC_DIPLO_COMMLINK | flags;
    w->factions[a].truce_turns[b] = w->factions[b].truce_turns[a] = flags == SMAC_DIPLO_TRUCE ? 15 : 0;
    smac_sim_recalc_faction_bases(w, a);
    smac_sim_recalc_faction_bases(w, b);
}

static smac_diplo_offer offer(uint8_t kind, uint8_t to)
{
    return (smac_diplo_offer){.kind = kind, .from_faction = 1, .to_faction = to,
                             .give_tech = -1, .want_tech = -1};
}

static uint32_t submit(smac_world *w, smac_diplo_offer o)
{
    uint32_t id = 0;
    int accepted = -1;
    CHECK(!smac_world_propose_diplomacy(w, &o, &id, &accepted));
    CHECK(id > 0 && accepted == 0);
    return id;
}

static void accept(smac_world *w, smac_diplo_offer o)
{
    uint32_t id = submit(w, o);
    next_faction(w, o.to_faction);
    CHECK(!smac_world_respond_offer(w, id, 1));
}

static void test_diplomacy_contacts_offers_and_pacts(void)
{
    smac_world w = {0};
    setup(&w);
    CHECK(smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_COMMLINK);
    rows[61].values[0] = 0;
    factions[0].mods[1] = (smac_faction_mod){.kind = "COMMFREQ", .value = "1"};
    factions[0].mod_count = 2;
    setup(&w);
    unsigned links = 0;
    for (uint8_t f = 2; f < SMAC_SIM_MAX_FACTIONS; ++f)
        links += !!(smac_world_diplo_flags(&w, 1, f) & SMAC_DIPLO_COMMLINK);
    CHECK(links > 0);
    factions[0].mod_count = 1;
    setup(&w);
    memset(w.factions[1].diplo_flags, 0, sizeof(w.factions[1].diplo_flags));
    for (uint8_t f = 2; f < SMAC_SIM_MAX_FACTIONS; ++f) w.factions[f].diplo_flags[1] = 0;
    uint32_t home = found(&w, 4, 4);
    size_t own = unit_of(&w, 1, 0), other = unit_of(&w, 2, 0);
    place(&w, own, 4, 12);
    place(&w, other, 10, 4);
    smac_sim_update_contacts(&w);
    CHECK(!(smac_world_diplo_flags(&w, 2, 1) & SMAC_DIPLO_COMMLINK));
    place(&w, other, 8, 4);
    smac_sim_update_contacts(&w);
    CHECK(smac_world_diplo_flags(&w, 2, 1) & SMAC_DIPLO_COMMLINK);
    CHECK(!(smac_world_diplo_flags(&w, 1, 7) & SMAC_DIPLO_COMMLINK));
    w.bases[0].facilities_mask[0] = UINT64_C(1) << 1;
    smac_sim_update_contacts(&w);
    CHECK(smac_world_diplo_flags(&w, 7, 1) & SMAC_DIPLO_COMMLINK);
    CHECK(smac_world_has_infiltration(&w, 1, 7));
    rows[61].values[0] = 1;

    setup(&w);
    int baseline = smac_world_faction_attitude(&w, 1, 2);
    w.factions[2].socio[0] = 1;
    CHECK(smac_world_faction_attitude(&w, 1, 2) == baseline + 25);
    w.factions[2].socio[0] = 2;
    CHECK(smac_world_faction_attitude(&w, 1, 2) == baseline - 35);
    w.factions[2].socio[0] = 0;

    uint32_t id = submit(&w, offer(SMAC_OFFER_TRUCE, 2));
    REJECT(w, smac_world_respond_offer(&w, id, 1));
    check_round_trip(&w);
    next_faction(&w, 2);
    check_round_trip(&w);
    CHECK(!smac_world_respond_offer(&w, id, 1));
    CHECK(w.factions[1].truce_turns[2] == 15);
    uint32_t expiry = w.turn + 15;
    while (w.turn + 1 < expiry) advance(&w, 1);
    CHECK(w.factions[2].truce_turns[1] == 1);
    while (w.turn < expiry) advance(&w, 1);
    CHECK(w.factions[2].truce_turns[1] == 0);
    CHECK(smac_world_diplo_flags(&w, 1, 2) == SMAC_DIPLO_COMMLINK);

    next_faction(&w, 1);
    id = submit(&w, offer(SMAC_OFFER_TREATY, 2));
    next_faction(&w, 2);
    CHECK(!smac_world_respond_offer(&w, id, 0));
    CHECK(smac_world_diplo_flags(&w, 1, 2) == SMAC_DIPLO_COMMLINK);
    next_faction(&w, 1);
    id = submit(&w, offer(SMAC_OFFER_TREATY, 2));
    CHECK(!smac_world_cancel_offer(&w, id));
    REJECT(w, smac_world_cancel_offer(&w, id));
    stance(&w, 1, 3, 0);
    smac_diplo_offer ai = offer(SMAC_OFFER_GIFT, 3);
    int accepted = -1;
    REJECT(w, smac_world_propose_diplomacy(&w, &ai, &id, &accepted));
    w.factions[1].energy_credits = 50;
    ai.give_energy = 25;
    int att_before = w.factions[3].attitude[1];
    CHECK(!smac_world_propose_diplomacy(&w, &ai, &id, &accepted) && !id && accepted == 1);
    CHECK(w.factions[1].energy_credits == 25 && w.factions[3].attitude[1] == att_before + 15);
    ai.give_energy = 0;
    ai.kind = SMAC_OFFER_DEMAND;
    ai.want_energy = w.factions[3].energy_credits = 100;
    CHECK(!smac_world_propose_diplomacy(&w, &ai, &id, &accepted) && !id && accepted == 0);
    smac_diplo_offer loan = offer(SMAC_OFFER_TRADE, 3);
    loan.give_loan_payment = 1000;
    loan.give_loan_turns = 50;
    loan.want_energy = 100;
    CHECK(!smac_world_propose_diplomacy(&w, &loan, &id, &accepted) && !id && accepted == 0);

    w.factions[1].integrity = 4;
    stance(&w, 1, 2, SMAC_DIPLO_TRUCE);
    CHECK(!smac_world_declare_vendetta(&w, 2) && w.factions[1].integrity == 3);
    stance(&w, 1, 2, SMAC_DIPLO_PACT);
    CHECK(!smac_world_declare_vendetta(&w, 2) && w.factions[1].integrity == 1);

    setup(&w);
    own = unit_of(&w, 1, 0);
    other = unit_of(&w, 2, 0);
    place(&w, other, 6, 4);
    w.units[other].proto_id = RELIC;
    stance(&w, 1, 2, SMAC_DIPLO_TREATY);
    unsigned integrity = w.factions[1].integrity;
    int attitude = w.factions[2].attitude[1];
    CHECK(w.protos[w.units[other].proto_id].plan == 12);
    CHECK(!smac_world_move_unit(&w, w.units[own].id, SMAC_DIR_E, NULL));
    CHECK(w.units[other].faction_id == 1 && w.factions[1].integrity == integrity);
    CHECK(w.factions[2].attitude[1] == attitude &&
          (smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_TREATY));

    setup(&w);
    own = unit_of(&w, 1, 0);
    other = unit_of(&w, 2, 0);
    place(&w, other, 6, 4);
    stance(&w, 1, 2, SMAC_DIPLO_TREATY);
    stance(&w, 2, 3, SMAC_DIPLO_PACT);
    w.factions[1].integrity = 4;
    CHECK(!smac_world_attack_unit(&w, w.units[own].id, SMAC_DIR_E, 0, NULL));
    CHECK(w.factions[1].integrity == 2);
    CHECK(smac_world_diplo_flags(&w, 1, 3) & SMAC_DIPLO_VENDETTA);

    setup(&w);
    home = found(&w, 4, 4);
    next_faction(&w, 2);
    uint32_t ally = found(&w, 14, 4);
    next_faction(&w, 1);
    own = unit_of(&w, 1, 0);
    other = unit_of(&w, 2, 0);
    smac_sim_grant_tech(&w, 1, 0);
    w.factions[1].socio[0] = 1;
    smac_sim_recalc_base(&w, 0);
    int32_t economy = smac_world_faction_social(&w, 1, SMAC_SOCIO_ECONOMY);
    CHECK(economy >= 3);
    uint32_t tid = submit(&w, offer(SMAC_OFFER_TREATY, 2));
    next_faction(&w, 2);
    int32_t energy = w.bases[0].energy_net;
    int32_t trade = (w.bases[0].pop_size + w.bases[1].pop_size + 3) / 4
                    + 2 + 1 + (economy >= 5 ? 3 : economy - 2);
    CHECK(!smac_world_respond_offer(&w, tid, 1));
    CHECK(smac_world_base_commerce(&w, home) == trade && w.bases[0].energy_net == energy + trade);
    next_faction(&w, 1);
    place(&w, own, 12, 6);
    place(&w, other, 13, 5);
    REJECT(w, smac_world_move_unit(&w, w.units[own].id, SMAC_DIR_E, NULL));

    uint32_t pid = submit(&w, offer(SMAC_OFFER_PACT, 2));
    next_faction(&w, 2);
    int32_t energy_t = w.bases[0].energy_net;
    int32_t trade_t = smac_world_base_commerce(&w, home);
    CHECK(!smac_world_respond_offer(&w, pid, 1));
    CHECK(smac_world_base_commerce(&w, home) == 2 * trade_t &&
          w.bases[0].energy_net == energy_t + trade_t);
    next_faction(&w, 1);
    CHECK(!smac_world_move_unit(&w, w.units[own].id, SMAC_DIR_E, NULL));
    CHECK(w.units[own].x == 14 && w.units[own].y == 6);
    place(&w, other, 14, 4);
    place(&w, own, 12, 4);
    w.units[own].moves_thirds = w.units[own].max_moves_thirds;
    CHECK(!smac_world_move_unit(&w, w.units[own].id, SMAC_DIR_E, NULL));
    CHECK(w.units[own].x == w.units[other].x && w.units[own].y == w.units[other].y &&
          w.bases[1].id == ally);
    next_faction(&w, 2);
    next_faction(&w, 1);
    w.units[own].hp = 1;
    next_faction(&w, 2);
    CHECK(w.units[own].hp == 3);
    next_faction(&w, 1);

    size_t carrier = unit_of(&w, 1, 0);
    size_t passenger = unit_of(&w, 3, 0);
    w.units[passenger].faction_id = 1;
    w.units[carrier].proto_id = SHIP;
    w.protos[SHIP].carry_capacity = 2;
    smac_world_tile_at(&w, 5, 5)->altitude_level = 0;
    place(&w, passenger, 14, 4);
    w.units[passenger].transport_id = w.units[carrier].id;
    CHECK(!smac_world_cancel_pact(&w, 2));
    CHECK(smac_world_diplo_flags(&w, 1, 2) == (SMAC_DIPLO_COMMLINK | SMAC_DIPLO_TREATY));
    check_round_trip(&w);
    CHECK(w.units[carrier].x == 4 && w.units[carrier].y == 4);
    CHECK(w.units[passenger].transport_id == w.units[carrier].id &&
          w.units[passenger].x == 4 && w.units[passenger].y == 4);
    smac_world_free(&w);
}

static void test_diplomacy_trades_atrocities_and_v6(void)
{
    smac_world w = {0};
    setup(&w);

    w.factions[1].energy_credits = -10;
    accept(&w, offer(SMAC_OFFER_TRADE, 2));
    CHECK(w.factions[1].energy_credits < 0);

    next_faction(&w, 1);
    smac_diplo_offer trade = offer(SMAC_OFFER_TRADE, 2);
    trade.give_energy = 30;
    trade.want_energy = 10;
    w.factions[1].energy_credits = 100;
    w.factions[2].energy_credits = 50;
    uint32_t id = submit(&w, trade);
    next_faction(&w, 2);
    int32_t giver_energy = w.factions[1].energy_credits;
    int32_t receiver_energy = w.factions[2].energy_credits;
    CHECK(!smac_world_respond_offer(&w, id, 1));
    CHECK(w.factions[1].energy_credits == giver_energy - 20);
    CHECK(w.factions[2].energy_credits == receiver_energy + 20);

    next_faction(&w, 1);
    trade = offer(SMAC_OFFER_TRADE, 2);
    trade.give_loan_payment = 7;
    trade.give_loan_turns = 2;
    accept(&w, trade);
    CHECK(w.factions[1].loan_turns[2] == 2 && w.factions[1].loan_payment[2] == 7);
    next_faction(&w, 1);
    smac_diplo_offer dup = offer(SMAC_OFFER_TRADE, 2);
    dup.give_loan_turns = 1;
    dup.give_loan_payment = 1;
    int accepted = -1;
    REJECT(w, smac_world_propose_diplomacy(&w, &dup, &id, &accepted));
    CHECK(w.factions[1].loan_turns[2] == 2 && w.factions[1].loan_payment[2] == 7);
    w.factions[1].energy_credits = 20;
    receiver_energy = w.factions[2].energy_credits;
    w.factions[1].integrity = 4;
    w.factions[2].attitude[1] = 0;
    smac_sim_advance_diplomacy_turn(&w, 1);
    CHECK(w.factions[1].energy_credits == 13 && w.factions[2].energy_credits == receiver_energy + 7);
    CHECK(w.factions[1].loan_turns[2] == 1 && w.factions[1].loan_payment[2] == 7);
    CHECK(w.factions[1].integrity == 4 && w.factions[2].attitude[1] == 0);
    w.factions[1].energy_credits = 0;
    smac_sim_advance_diplomacy_turn(&w, 1);
    CHECK(w.factions[1].energy_credits == 0 && w.factions[2].energy_credits == receiver_energy + 7);
    CHECK(w.factions[1].loan_turns[2] == 0 && w.factions[1].loan_payment[2] == 0);
    CHECK(w.factions[1].integrity == 3 && w.factions[2].attitude[1] == -20);

    next_faction(&w, 1);
    found(&w, 4, 4);
    /* Supply a second synthetic colony while keeping faction 1's garrison. */
    w.units[unit_of(&w, 4, 8)].faction_id = 1;
    uint32_t outpost = found(&w, 10, 4);
    w.units[unit_of(&w, 5, 8)].faction_id = 2;
    next_faction(&w, 2);
    found(&w, 22, 16);
    CHECK(smac_world_tile_at(&w, 20, 16)->owner == 2);
    next_faction(&w, 1);
    size_t own = unit_of(&w, 1, 0);
    uint32_t bystander_id;
    CHECK(!smac_sim_add_unit(&w, 1, w.units[own].proto_id, 20, 16, -1, &bystander_id));
    place(&w, own, 10, 4);
    w.bases[0].facilities_mask[0] |= UINT64_C(1) << 2;
    smac_sim_grant_tech(&w, 2, 2);
    smac_sim_grant_tech(&w, 3, 2);
    CHECK(!smac_sim_faction_has_tech(&w, 1, 2));
    smac_sim_grant_tech(&w, 4, 2);
    CHECK(smac_sim_faction_has_tech(&w, 1, 2));

    smac_sim_grant_tech(&w, 1, 1);
    CHECK(!smac_sim_faction_has_tech(&w, 2, 1));
    size_t map_tile = w.tile_count - 1;
    w.tiles[map_tile].visibility_mask = 1u << 1;
    stance(&w, 1, 7, 0);
    w.factions[2].diplo_flags[7] = w.factions[7].diplo_flags[2] = 0;
    trade = offer(SMAC_OFFER_TRADE, 2);
    trade.give_tech = 1;
    trade.give_maps = 1;
    trade.give_commlink = 7;
    trade.give_base_id = outpost;
    id = submit(&w, trade);
    next_faction(&w, 2);
    CHECK(!(w.tiles[map_tile].visibility_mask & (1u << 2)));
    CHECK(!(smac_world_diplo_flags(&w, 2, 7) & SMAC_DIPLO_COMMLINK));
    CHECK(!smac_world_respond_offer(&w, id, 1));
    CHECK(smac_sim_faction_has_tech(&w, 2, 1));
    CHECK((w.tiles[map_tile].visibility_mask & 0x06u) == 0x06u);
    CHECK(smac_world_diplo_flags(&w, 2, 7) & SMAC_DIPLO_COMMLINK);
    CHECK(smac_world_diplo_flags(&w, 7, 2) & SMAC_DIPLO_COMMLINK);
    CHECK(w.bases[1].id == outpost && w.bases[1].faction_id == 2);
    CHECK(w.units[own].alive && w.units[own].faction_id == 1);
    CHECK(w.units[own].x == 4 && w.units[own].y == 4);
    size_t bystander;
    CHECK(!smac_sim_find_unit_index(&w, bystander_id, &bystander));
    CHECK(w.units[bystander].alive && w.units[bystander].x == 20 && w.units[bystander].y == 16);

    next_faction(&w, 1);
    stance(&w, 1, 2, SMAC_DIPLO_TREATY);
    w.factions[2].integrity = 4;
    size_t walker = unit_of(&w, 2, 0);
    place(&w, walker, 6, 2);
    CHECK(smac_world_tile_at(&w, 6, 2)->owner == 1);
    uint32_t wid = submit(&w, offer(SMAC_OFFER_DEMAND_WITHDRAW, 2));
    CHECK(w.offers[0].active && w.offers[0].id == wid);
    smac_diplo_offer stale = w.offers[0];
    next_faction(&w, 2);
    CHECK(!smac_world_move_unit(&w, w.units[walker].id, SMAC_DIR_E, NULL));
    CHECK(w.units[walker].x == 8 && w.units[walker].y == 2);
    CHECK(smac_world_tile_at(&w, 8, 2)->owner != 1);
    CHECK(w.offers[0].active);
    CHECK(!smac_world_respond_offer(&w, wid, 0));
    CHECK(smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_TREATY);
    CHECK(w.factions[2].integrity == 4);
    for (size_t i = 0; i < COUNT(w.offers); ++i) CHECK(w.offers[i].id != wid);
    w.offers[0] = stale;
    smac_sim_prune_stale_offers(&w);
    CHECK(!w.offers[0].active);

    next_faction(&w, 1);
    place(&w, walker, 4, 4);
    id = submit(&w, offer(SMAC_OFFER_DEMAND_WITHDRAW, 2));
    next_faction(&w, 2);
    CHECK(!smac_world_respond_offer(&w, id, 0));
    CHECK(smac_world_diplo_flags(&w, 1, 2) == (SMAC_DIPLO_COMMLINK | SMAC_DIPLO_VENDETTA));
    next_faction(&w, 1);
    accept(&w, offer(SMAC_OFFER_SURRENDER, 2));
    CHECK(smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_SURRENDERED);
    CHECK(smac_world_diplo_flags(&w, 2, 1) & SMAC_DIPLO_PACT);

    setup(&w);
    uint32_t home = found(&w, 4, 4);
    w.units[unit_of(&w, 4, 8)].faction_id = 1;
    outpost = found(&w, 4, 14);
    next_faction(&w, 2);
    uint32_t target = found(&w, 14, 4);
    place(&w, unit_of(&w, 2, 0), 24, 12);
    next_faction(&w, 1);
    stance(&w, 1, 2, SMAC_DIPLO_TREATY);
    CHECK(smac_world_base_commerce(&w, home) > 0);

    own = unit_of(&w, 1, 0);
    place(&w, own, 4, 4);
    place(&w, unit_of(&w, 3, 0), 6, 4);
    w.protos[w.units[own].proto_id].ability_flags |= SMAC_ABIL_NERVE_GAS;
    CHECK(!smac_world_attack_unit(&w, w.units[own].id, SMAC_DIR_E, 1, NULL));
    CHECK(w.factions[1].minor_atrocities == 1 && w.factions[1].sanctions_turns > 0);
    CHECK(smac_world_base_commerce(&w, home) == 0);
    CHECK(!smac_world_obliterate_base(&w, outpost));
    CHECK(w.factions[1].minor_atrocities == 2 && w.factions[1].sanctions_turns > 0);
    do {
        CHECK(smac_world_base_commerce(&w, home) == 0);
        smac_sim_advance_diplomacy_turn(&w, 1);
    } while (w.factions[1].sanctions_turns);
    CHECK(smac_world_base_commerce(&w, home) > 0);

    trade = offer(SMAC_OFFER_TRADE, 2);
    trade.want_base_id = target;
    id = submit(&w, trade);
    CHECK(w.offers[0].active && w.offers[0].id == id);
    /* Use faction 1's remaining colony as the synthetic missile. */
    w.units[own].proto_id = MISSILE;
    w.units[own].state_flags = 0;
    w.units[own].max_moves_thirds = w.units[own].moves_thirds = 24;
    place(&w, own, 10, 4);
    CHECK(!smac_world_launch_planet_buster(&w, w.units[own].id, 14, 4, NULL));
    CHECK(w.factions[1].major_atrocities == 1 && w.factions[1].council_expelled == 1);
    CHECK(!w.bases[2].alive && !w.offers[0].active);
    for (uint8_t f = 2; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (w.factions[f].active)
            CHECK(smac_world_diplo_flags(&w, 1, f) & SMAC_DIPLO_VENDETTA);
    check_round_trip(&w);

    setup(&w);
    CHECK(SMAC_SIM_NATIVE_VERSION == 12);
    stance(&w, 1, 2, SMAC_DIPLO_TRUCE);
    id = submit(&w, offer(SMAC_OFFER_TRADE, 2));
    w.council = (smac_council_state){
        .governor_faction = 2, .session_active = 1, .caller_faction = 2,
        .proposal_idx = SMAC_PROPOSAL_GLOBAL_TRADE_PACT,
        .eligible_mask = 0x06, .voted_mask = 0x02, .votes = {[1] = 1}
    };
    check_round_trip(&w);

    enum {
        HEADER_BYTES = 105, CHECKSUM_BYTES = 8, DIPLO_TAIL_BYTES = 1368,
        TRUCE_OFFSET = 16, INTEGRITY_OFFSET = 72,
        OFFER_ID_BYTES = 4, OFFER_KIND_OFFSET = 5, COUNCIL_BYTES = 29,
        COUNCIL_VOTES_OFFSET = 17
    };
    uint8_t *buf;
    size_t len;
    CHECK(!smac_world_save_native(&w, &buf, &len));
    CHECK(w.landmark_count == 0);
    size_t fac_tail = HEADER_BYTES + 13 * w.tile_count + 2 * NATIVE_FACTION_BYTES_V12 - 85;
    size_t diplo_tail = len - CHECKSUM_BYTES - DIPLO_TAIL_BYTES;
    size_t flags_12 = fac_tail + 2 * 2;
    size_t flags_21 = fac_tail + NATIVE_FACTION_BYTES_V12 + 2;
    size_t truce_12 = fac_tail + TRUCE_OFFSET + 2;
    size_t truce_21 = fac_tail + NATIVE_FACTION_BYTES_V12 + TRUCE_OFFSET + 1;
    size_t first_offer = diplo_tail + OFFER_ID_BYTES;
    size_t vote_1 = len - CHECKSUM_BYTES - 23 - COUNCIL_BYTES + COUNCIL_VOTES_OFFSET + 1;
    const struct {
        size_t first, second;
        uint8_t value;
    } corruptions[] = {
        {flags_12, 0, SMAC_DIPLO_COMMLINK | SMAC_DIPLO_TREATY},
        {flags_12, flags_21, SMAC_DIPLO_COMMLINK | SMAC_DIPLO_TREATY | SMAC_DIPLO_VENDETTA},
        {flags_12, flags_21, SMAC_DIPLO_TREATY},
        {truce_12, truce_21, 0},
        {truce_12, truce_21, 21},
        {fac_tail + INTEGRITY_OFFSET, 0, 5},
        {first_offer + OFFER_KIND_OFFSET, 0, SMAC_OFFER_COUNT},
        {vote_1, 0, 3}
    };
    /* Use an otherwise valid commlink pair to isolate stance validation. */
    buf[truce_12] = buf[truce_21] = 0;
    buf[flags_12] = buf[flags_21] = SMAC_DIPLO_COMMLINK;
    for (size_t i = 0; i < COUNT(corruptions); ++i) {
        size_t first = corruptions[i].first, second = corruptions[i].second;
        uint8_t old_first = buf[first], old_second = buf[second];
        if (first == truce_12) {
            buf[flags_12] = buf[flags_21] = SMAC_DIPLO_COMMLINK | SMAC_DIPLO_TRUCE;
        }
        buf[first] = corruptions[i].value;
        if (second) buf[second] = corruptions[i].value;
        rewrite_native_checksum(buf, len);
        REJECT(w, smac_world_load_native(buf, len, w.rules, &w));
        buf[first] = old_first;
        if (second) buf[second] = old_second;
        buf[flags_12] = buf[flags_21] = SMAC_DIPLO_COMMLINK;
    }
    size_t voted_mask_off = vote_1 - 2;
    size_t vote_2 = vote_1 + 1;
    buf[voted_mask_off] = 0x06;
    buf[vote_2] = 1;
    rewrite_native_checksum(buf, len);
    REJECT(w, smac_world_load_native(buf, len, w.rules, &w));
    buf[voted_mask_off] = 0x02;
    buf[vote_2] = 0;
    rewrite_native_checksum(buf, len);

    uint64_t fp5 = smac_rules_fingerprint(w.rules);
    uint64_t fp4 = smac_sim_rules_fingerprint_v4(w.rules);
    smac_rules mr = rules;
    smac_tech mtechs[COUNT(techs)];
    smac_faction mfactions[COUNT(factions)];
    memcpy(mtechs, techs, sizeof mtechs);
    memcpy(mfactions, factions, sizeof mfactions);
    mr.techs = mtechs;
    mr.factions = mfactions;

    mtechs[0].flags ^= 0x04u;
    CHECK(smac_sim_rules_fingerprint_v4(&mr) == fp4);
    CHECK(smac_rules_fingerprint(&mr) != fp5);
    REJECT(w, smac_world_load_native(buf, len, &mr, &w));
    mtechs[0].flags = techs[0].flags;

    snprintf(mfactions[0].favored.model, sizeof(mfactions[0].favored.model), "%s", "Other");
    CHECK(smac_sim_rules_fingerprint_v4(&mr) == fp4);
    CHECK(smac_rules_fingerprint(&mr) != fp5);
    REJECT(w, smac_world_load_native(buf, len, &mr, &w));
    free(buf);

    CHECK(!smac_world_cancel_offer(&w, id));
    CHECK(!smac_world_save_native(&w, &buf, &len));
    diplo_tail = len - CHECKSUM_BYTES - DIPLO_TAIL_BYTES;
    buf[diplo_tail + OFFER_ID_BYTES] = 1;
    rewrite_native_checksum(buf, len);
    REJECT(w, smac_world_load_native(buf, len, w.rules, &w));
    free(buf);

    setup(&w);
    next_faction(&w, 2);
    found(&w, 10, 4);
    next_faction(&w, 1);
    stance(&w, 1, 2, SMAC_DIPLO_TREATY);
    own = unit_of(&w, 1, 0);
    w.units[own].proto_id = GUARD;
    place(&w, own, 8, 4);
    REJECT(w, smac_world_attack_unit(&w, w.units[own].id, SMAC_DIR_E, 1, NULL));
    w.protos[GUARD].ability_flags |= SMAC_ABIL_NERVE_GAS;
    REJECT(w, smac_world_attack_unit(&w, w.units[own].id, SMAC_DIR_E, 1, NULL));

    size_t defender = unit_of(&w, 3, 0);
    w.units[defender].proto_id = GUARD;
    w.units[defender].hp = 1;
    place(&w, defender, 10, 4);
    w.bases[0].pop_size = 4;
    smac_sim_adjust_workers(&w, 0);
    smac_sim_recalc_base(&w, 0);
    CHECK(!smac_world_attack_unit(&w, w.units[own].id, SMAC_DIR_E, 1, NULL));
    CHECK(w.bases[0].alive && w.bases[0].faction_id == 1 && w.bases[0].pop_size == 2);
    CHECK(w.factions[1].minor_atrocities == 1);
    CHECK((smac_world_diplo_flags(&w, 1, 3) & (SMAC_DIPLO_VENDETTA | SMAC_DIPLO_ATROCITY_VICTIM)) ==
          (SMAC_DIPLO_VENDETTA | SMAC_DIPLO_ATROCITY_VICTIM));
    CHECK((smac_world_diplo_flags(&w, 1, 2) & (SMAC_DIPLO_VENDETTA | SMAC_DIPLO_ATROCITY_VICTIM)) ==
          (SMAC_DIPLO_VENDETTA | SMAC_DIPLO_ATROCITY_VICTIM));
    CHECK(w.factions[2].attitude[1] == -100);
    check_round_trip(&w);

    setup(&w);
    next_faction(&w, 2);
    found(&w, 14, 4);
    next_faction(&w, 1);
    stance(&w, 1, 2, SMAC_DIPLO_PACT);
    w.council.charter_repealed = 1;
    own = unit_of(&w, 1, 0);
    w.units[own].proto_id = MISSILE;
    w.units[own].state_flags = 0;
    w.units[own].max_moves_thirds = w.units[own].moves_thirds = 24;
    place(&w, own, 10, 4);
    int32_t third_att = smac_world_faction_attitude(&w, 3, 1);
    CHECK(!smac_world_launch_planet_buster(&w, w.units[own].id, 14, 4, NULL));
    CHECK(w.factions[1].major_atrocities == 0 && w.factions[1].minor_atrocities == 0);
    CHECK(w.factions[1].integrity == 2 && w.factions[3].attitude[1] == 0);
    CHECK(smac_world_faction_attitude(&w, 3, 1) == third_att - 20);
    CHECK(!w.bases[0].alive);
    CHECK(smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_VENDETTA);

    setup(&w);
    found(&w, 4, 4);
    CHECK(!smac_world_save_native(&w, &buf, &len));
    CHECK(w.landmark_count == 0 && w.base_count == 1);
    len = strip_v12_native_fields(buf, len, &w);
    enum { FACTION_POST_V4_BYTES = 81 };
    size_t v4_len = len - SMAC_SIM_MAX_FACTIONS * FACTION_POST_V4_BYTES -
                   w.base_count - DIPLO_TAIL_BYTES;
    uint8_t *v4 = malloc(v4_len);
    CHECK(v4);
    size_t faction_start = HEADER_BYTES + 13 * w.tile_count;
    memcpy(v4, buf, faction_start);
    size_t src = faction_start, dst = faction_start;
    for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        memcpy(v4 + dst, buf + src, NATIVE_FACTION_BYTES_V11 - FACTION_POST_V4_BYTES);
        src += NATIVE_FACTION_BYTES_V11;
        dst += NATIVE_FACTION_BYTES_V11 - FACTION_POST_V4_BYTES;
    }
    /* The only base's riot byte immediately precedes the diplomacy tail. */
    memcpy(v4 + dst, buf + src, v4_len - CHECKSUM_BYTES - dst);
    v4[8] = 4;
    uint64_t fp_v4 = smac_sim_rules_fingerprint_v4(w.rules);
    for (unsigned i = 0; i < 8; ++i) v4[16 + i] = (uint8_t)(fp_v4 >> (8 * i));
    rewrite_native_checksum(v4, v4_len);
    smac_world v4w = {0};
    CHECK(!smac_world_load_native(v4, v4_len, w.rules, &v4w));
    CHECK(v4w.next_offer_id == 1);
    CHECK(v4w.factions[1].integrity == 4);
    CHECK(v4w.rules_fingerprint == smac_rules_fingerprint(w.rules));
    CHECK(smac_world_diplo_flags(&v4w, 1, 2) & SMAC_DIPLO_COMMLINK);
    check_round_trip(&v4w);

    size_t v4_base_fac = v4_len - CHECKSUM_BYTES - (78 + SMAC_SIM_MAX_BASE_SPECS + SMAC_SIM_NAME_BYTES) + 5;
    CHECK(v4[v4_base_fac] == 1);
    v4[v4_base_fac] = SMAC_SIM_MAX_FACTIONS + 1;
    rewrite_native_checksum(v4, v4_len);
    REJECT(v4w, smac_world_load_native(v4, v4_len, w.rules, &v4w));
    v4[v4_base_fac] = 1;

    v4[8] = 3;
    rewrite_native_checksum(v4, v4_len);
    REJECT(v4w, smac_world_load_native(v4, v4_len, w.rules, &v4w));
    buf[8] = SMAC_SIM_NATIVE_VERSION + 1;
    rewrite_native_checksum(buf, len);
    REJECT(v4w, smac_world_load_native(buf, len, w.rules, &v4w));
    free(v4);
    free(buf);
    smac_world_free(&v4w);
    smac_world_free(&w);

    setup(&w);
    uint32_t dl_home = found(&w, 4, 4);
    smac_sim_grant_tech(&w, 2, 2);
    smac_sim_grant_tech(&w, 3, 2);
    smac_sim_grant_tech(&w, 4, 2);
    CHECK(!smac_sim_faction_has_tech(&w, 1, 2));
    CHECK(!smac_world_set_base_prod(&w, dl_home, 1, 2));
    w.bases[0].minerals_stored = 500;
    advance(&w, 1);
    CHECK(smac_sim_base_has_facility(&w.bases[0], 2) && smac_sim_faction_has_tech(&w, 1, 2));
    smac_world_free(&w);
}

static void council_setup(smac_world *w, const smac_rules *cr, uint8_t humans)
{
    smac_map_tile tiles[TILES];
    smac_map map = synthetic_map(tiles);
    CHECK(!smac_world_init_from_map(w, cr, &map, seed, humans));
    for (size_t i = 0; i < w->unit_count; ++i) {
        uint8_t f = w->units[i].faction_id;
        place(w, i, (int16_t)(4 + (f - 1) % 4 * 10), (int16_t)(4 + (f - 1) / 4 * 24));
    }
}

static void set_base_pop(smac_world *w, size_t bi, uint8_t pop)
{
    w->bases[bi].pop_size = pop;
    w->bases[bi].nutrients_stored = 200;
    smac_sim_adjust_workers(w, bi);
    smac_sim_recalc_base(w, bi);
}

static void test_council_election_veto_and_commerce(void)
{
    smac_rules cr = rules;
    smac_rule_row c_rows[COUNT(rows) > 46 ? COUNT(rows) : 46] = {0};
    smac_proposal proposals[SMAC_PROPOSAL_COUNT];
    smac_faction c_factions[COUNT(factions)];
    memcpy(c_rows, rows, sizeof rows);
    c_rows[5] = (smac_rule_row){1, {1}, {100}, {{0}}};
    c_rows[45] = (smac_rule_row){1, {1}, {20}, {{0}}};
    memcpy(c_factions, factions, sizeof c_factions);
    c_factions[1].mods[0] = (smac_faction){.mods = {{.kind = "VOTES", .value = "2"}}}.mods[0];
    c_factions[1].mod_count = 1;
    c_factions[6].mods[0] = (smac_faction){.mods = {{.kind = "ALIEN", .value = "0"}}}.mods[0];
    c_factions[6].mod_count = 1;
    for (size_t i = 0; i < COUNT(proposals); ++i)
        proposals[i] = (smac_proposal){.name = "Council motion", .desc = "Vote on this motion.",
                                       .preq_idx = SMAC_PREQ_NONE};
    proposals[SMAC_PROPOSAL_SALVAGE_CORE].preq_idx = 1;
    cr.rules = c_rows;
    cr.rule_count = COUNT(c_rows);
    cr.proposals = proposals;
    cr.proposal_count = COUNT(proposals);
    cr.factions = c_factions;

    smac_world w = {0};
    council_setup(&w, &cr, 0x06);
    uint32_t base = found(&w, 4, 4);
    set_base_pop(&w, 0, 12);
    next_faction(&w, 2);
    found(&w, 14, 4);
    set_base_pop(&w, 1, 4);
    next_faction(&w, 1);
    CHECK(!smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_ELECT_GOVERNOR));
    for (uint8_t a = 1; a <= COUNT(factions); ++a)
        for (uint8_t b = a + 1; b <= COUNT(factions); ++b)
            stance(&w, a, b, 0);
    stance(&w, 1, 2, SMAC_DIPLO_TREATY);
    CHECK(smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_ELECT_GOVERNOR));
    CHECK(!smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_SALVAGE_CORE));
    CHECK(!smac_world_can_convene_council(&w, 7, SMAC_PROPOSAL_ELECT_GOVERNOR));
    w.bases[1].faction_id = 7;
    CHECK(smac_world_council_votes(&w, 7) == 0);
    w.bases[1].faction_id = 2;
    w.factions[1].council_expelled = 1;
    CHECK(!smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_ELECT_GOVERNOR));
    CHECK(smac_world_council_votes(&w, 1) == 0);
    w.factions[1].council_expelled = 0;
    uint32_t turn = w.turn;
    w.council.last_council_turn = turn;
    w.turn = turn + 19;
    CHECK(!smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_ELECT_GOVERNOR));
    w.turn = turn + 20;
    CHECK(smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_ELECT_GOVERNOR));
    w.turn = turn;
    w.council.last_council_turn = 0;

    CHECK(smac_world_council_votes(&w, 2) == 4 * 2);
    w.bases[1].facilities_mask[0] = UINT64_C(1) << 1;
    CHECK(smac_world_council_votes(&w, 2) == 4 * 2 * 3 / 2);
    w.bases[1].facilities_mask[0] |= UINT64_C(1) << 3;
    CHECK(smac_world_council_votes(&w, 2) == 4 * 2 * 3 / 2 * 2);
    w.bases[1].facilities_mask[0] = 0;
    smac_sim_grant_tech(&w, 1, 0);

    CHECK(!smac_world_convene_council(&w, SMAC_PROPOSAL_ELECT_GOVERNOR));
    CHECK(w.council.session_active == 1);
    uint8_t ai_voted = w.council.voted_mask;
    uint8_t votes[SMAC_SIM_MAX_FACTIONS];
    CHECK((ai_voted & 0x78) != 0);
    memcpy(votes, w.council.votes, sizeof votes);
    check_round_trip(&w);
    CHECK(w.council.session_active == 1 && w.council.voted_mask == ai_voted);
    CHECK(!memcmp(votes, w.council.votes, sizeof votes));
    CHECK(!smac_world_cast_council_vote(&w, 1));
    CHECK(w.council.session_active == 1);
    next_faction(&w, 2);
    int32_t commerce = smac_world_base_commerce(&w, base);
    CHECK(!smac_world_cast_council_vote(&w, 1));
    CHECK(w.council.session_active == 0 && w.council.governor_faction == 1);
    CHECK(smac_world_base_commerce(&w, base) == commerce + 1);
    for (uint8_t f = 2; f <= COUNT(factions); ++f)
        CHECK(smac_world_has_infiltration(&w, 1, f));
    CHECK(!(smac_world_diplo_flags(&w, 1, 2) & SMAC_DIPLO_INFILTRATED));

    next_faction(&w, 1);
    w.council.last_council_turn = 0;
    CHECK(!smac_world_convene_council(&w, SMAC_PROPOSAL_GLOBAL_TRADE_PACT));
    CHECK(w.council.session_active == 1);
    smac_sim_record_atrocity(&w, w.active_faction, 2, 1);
    CHECK(w.council.session_active == 0);
    CHECK(w.council.governor_faction == 0 && !smac_world_has_infiltration(&w, 1, 2));
    check_round_trip(&w);
    CHECK(w.council.session_active == 0);
    smac_world_free(&w);

    w = (smac_world){0};
    council_setup(&w, &cr, 0x0e);
    base = found(&w, 4, 4);
    set_base_pop(&w, 0, 8);
    next_faction(&w, 2);
    found(&w, 14, 4);
    set_base_pop(&w, 1, 8);
    smac_sim_grant_tech(&w, 1, 0);
    for (uint8_t a = 1; a <= COUNT(factions); ++a)
        for (uint8_t b = a + 1; b <= COUNT(factions); ++b)
            stance(&w, a, b, 0);
    stance(&w, 1, 2, SMAC_DIPLO_TREATY);
    for (uint8_t f = 4; f <= 6; ++f)
        w.factions[f].council_expelled = 1;
    w.council.governor_faction = 1;
    smac_sim_recalc_faction_bases(&w, 1);

    for (uint8_t unanimous = 0; unanimous <= 1; ++unanimous) {
        next_faction(&w, 2);
        w.council.last_council_turn = 0;
        CHECK(!smac_world_convene_council(&w, SMAC_PROPOSAL_GLOBAL_TRADE_PACT));
        REJECT(w, smac_world_cast_council_vote(&w, 3));
        CHECK(!smac_world_cast_council_vote(&w, 1));
        next_faction(&w, 3);
        CHECK(!smac_world_cast_council_vote(&w, unanimous ? 1 : 2));
        next_faction(&w, 1);
        commerce = smac_world_base_commerce(&w, base);
        CHECK(commerce > 0);
        CHECK(!smac_world_cast_council_vote(&w, 3));
        CHECK(w.council.session_active == 0 && w.council.last_passed == unanimous);
        CHECK(smac_world_base_commerce(&w, base) == (unanimous ? 2 * (commerce - 1) + 1 : commerce));
    }

    w.council.last_council_turn = 0;
    CHECK(!smac_world_convene_council(&w, SMAC_PROPOSAL_REPEAL_TRADE_PACT));
    CHECK(!smac_world_cast_council_vote(&w, 1));
    next_faction(&w, 2);
    CHECK(!smac_world_cast_council_vote(&w, 1));
    next_faction(&w, 3);
    int32_t pact_commerce = smac_world_base_commerce(&w, base);
    CHECK(!smac_world_cast_council_vote(&w, 1));
    CHECK(w.council.last_passed == 1 && w.council.global_trade_pact == 0);
    CHECK(2 * (smac_world_base_commerce(&w, base) - 1) + 1 == pact_commerce);

    next_faction(&w, 1);
    smac_sim_grant_tech(&w, 1, 1);
    w.council.last_council_turn = 0;
    CHECK(!smac_world_convene_council(&w, SMAC_PROPOSAL_SALVAGE_CORE));
    CHECK(!smac_world_cast_council_vote(&w, 1));
    next_faction(&w, 2);
    CHECK(!smac_world_cast_council_vote(&w, 1));
    next_faction(&w, 3);
    int32_t credits = w.factions[1].energy_credits;
    CHECK(!smac_world_cast_council_vote(&w, 1));
    CHECK(w.factions[1].energy_credits == credits + 500 && w.council.core_salvaged == 1);
    next_faction(&w, 1);
    w.council.last_council_turn = 0;
    CHECK(!smac_world_can_convene_council(&w, 1, SMAC_PROPOSAL_SALVAGE_CORE));
    REJECT(w, smac_world_convene_council(&w, SMAC_PROPOSAL_SALVAGE_CORE));
    smac_world_free(&w);
}

static void pass_council_policy(smac_world *w, uint8_t proposal)
{
    uint8_t caller = w->active_faction;
    w->council.last_council_turn = 0;
    CHECK(!smac_world_convene_council(w, proposal));
    uint8_t eligible = w->council.eligible_mask;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!(eligible & (1u << f))) continue;
        w->active_faction = f;
        CHECK(!smac_world_cast_council_vote(w, 1));
    }
    w->active_faction = caller;
    CHECK(!w->council.session_active && w->council.last_passed == 1);
    CHECK(w->council.last_proposal_idx == proposal);
}

static void test_council_climate_charter_and_supreme_leader(void)
{
    smac_rules cr = rules;
    smac_rule_row c_rows[COUNT(rows) > 46 ? COUNT(rows) : 46] = {0};
    smac_facility c_facilities[5] = {[4] = {.name = "Pressure Dome"}};
    smac_faction c_factions[COUNT(factions)];
    smac_proposal proposals[SMAC_PROPOSAL_COUNT];
    memcpy(c_rows, rows, sizeof rows);
    c_rows[5] = (smac_rule_row){1, {1}, {100}, {{0}}};
    memcpy(c_factions, factions, sizeof c_factions);
    c_factions[0].mods[0] = (smac_faction){.mods = {{.kind = "VOTES", .value = "3"}}}.mods[0];
    c_factions[0].mod_count = 1;
    c_factions[6].mods[0] = (smac_faction){.mods = {{.kind = "ALIEN", .value = "0"}}}.mods[0];
    c_factions[6].mod_count = 1;
    for (size_t i = 0; i < COUNT(proposals); ++i)
        proposals[i] = (smac_proposal){.name = "Council motion", .preq_idx = SMAC_PREQ_NONE};
    cr.rules = c_rows;
    cr.rule_count = COUNT(c_rows);
    cr.facilities = c_facilities;
    cr.facility_count = COUNT(c_facilities);
    cr.factions = c_factions;
    cr.proposals = proposals;
    cr.proposal_count = COUNT(proposals);

    smac_world w = {0};
    council_setup(&w, &cr, 0x7e);
    for (size_t i = 0; i < w.tile_count; ++i) w.tiles[i].altitude_level = 4;
    const uint8_t winner = 1, runner_up = 2;
    uint16_t land_proto = w.units[0].proto_id;
    CHECK(w.protos[land_proto].triad == 0);
    found(&w, 4, 4);
    set_base_pop(&w, 0, 8);
    next_faction(&w, runner_up);
    found(&w, 14, 4);
    set_base_pop(&w, 1, 8);
    w.bases[1].facilities_mask[0] |= UINT64_C(1) << 4;
    next_faction(&w, 3);
    uint32_t exposed_base = found(&w, 24, 4);
    set_base_pop(&w, 2, 1);
    next_faction(&w, winner);
    for (uint8_t f = 2; f <= COUNT(factions); ++f)
        stance(&w, winner, f, SMAC_DIPLO_TREATY);

    uint16_t sea_proto = SMAC_SIM_MAX_PROTOS - 1;
    CHECK(sea_proto < w.proto_count && !w.protos[sea_proto].active);
    w.protos[sea_proto] = w.protos[land_proto];
    w.protos[sea_proto].triad = 1;
    uint32_t land_id, ship_id;
    CHECK(!smac_sim_add_unit(&w, winner, land_proto, 10, 4, -1, &land_id));
    CHECK(!smac_sim_add_unit(&w, winner, sea_proto, 8, 4, -1, &ship_id));
    size_t land, ship;
    CHECK(!smac_sim_find_unit_index(&w, land_id, &land));
    CHECK(!smac_sim_find_unit_index(&w, ship_id, &ship));
    smac_world_tile_at(&w, 4, 4)->altitude_level = 2;
    smac_world_tile_at(&w, 10, 4)->altitude_level = 3;
    smac_world_tile_at(&w, 8, 4)->altitude_level = 2;
    smac_world_tile_at(&w, 8, 6)->altitude_level = 0;

    pass_council_policy(&w, SMAC_PROPOSAL_LAUNCH_SOLAR_SHADE);
    CHECK(w.council.solar_shade_level == 1);
    CHECK(smac_world_tile_at(&w, 10, 4)->altitude_level == 4 && w.units[land].alive);
    CHECK(smac_world_tile_at(&w, 8, 4)->altitude_level == 3);
    CHECK(!(smac_world_tile_at(&w, 8, 4)->items & SMAC_ITEM_UNIT));
    CHECK(w.units[ship].alive && w.units[ship].x == 8 && w.units[ship].y == 6);
    CHECK(smac_world_tile_at(&w, 8, 6)->items & SMAC_ITEM_UNIT);
    CHECK(w.bases[0].alive && smac_world_tile_at(&w, 4, 4)->altitude_level == 2);

    pass_council_policy(&w, SMAC_PROPOSAL_INCREASE_SOLAR_SHADE);
    CHECK(w.council.solar_shade_level == 2);
    CHECK(smac_world_tile_at(&w, 10, 4)->altitude_level == 5);
    CHECK(smac_world_tile_at(&w, 8, 4)->altitude_level == 4);
    CHECK(smac_world_tile_at(&w, 8, 6)->altitude_level == 2 && w.units[ship].alive);
    CHECK(w.bases[0].alive && smac_world_tile_at(&w, 4, 4)->altitude_level == 2);
    check_round_trip(&w);

    smac_sim_tile *exposed = smac_world_tile_at(&w, 24, 4);
    smac_sim_tile *shielded = smac_world_tile_at(&w, 14, 4);
    smac_sim_tile *flooded = smac_world_tile_at(&w, 10, 4);
    const uint8_t farm_slot = SMAC_DIR_E + 1;
    int32_t dx, dy;
    CHECK(!smac_world_base_radius_offset(farm_slot, &dx, &dy));
    smac_sim_tile *farm = smac_world_tile_at(&w, 24 + dx, 4 + dy);
    exposed->altitude_level = shielded->altitude_level = flooded->altitude_level = 3;
    farm->altitude_level = 3;
    farm->items |= SMAC_ITEM_FARM;
    CHECK(exposed->owner == 3 && farm->owner == 3);
    CHECK(farm->items & SMAC_ITEM_BASE_RADIUS);
    w.bases[2].specialist_count = 0;
    w.bases[2].worked_mask = 1u | (UINT32_C(1) << farm_slot);
    CHECK(w.units[land].alive && !w.units[land].transport_id && !(flooded->items & SMAC_ITEM_BASE));

    pass_council_policy(&w, SMAC_PROPOSAL_MELT_POLAR_CAPS);
    CHECK(w.council.polar_caps_melted == 1);
    CHECK(farm->altitude_level == 2 && !(farm->items & SMAC_ITEM_FARM));
    CHECK(flooded->altitude_level == 2 && !w.units[land].alive);
    CHECK(!(flooded->items & SMAC_ITEM_UNIT));
    CHECK(shielded->altitude_level == 2 && w.bases[1].alive && (shielded->items & SMAC_ITEM_BASE));
    CHECK(exposed->altitude_level == 2 && !w.bases[2].alive);
    CHECK(!(exposed->items & (SMAC_ITEM_BASE | SMAC_ITEM_BASE_RADIUS)));
    CHECK(exposed->owner == -1 && farm->owner == -1);
    CHECK(!(farm->items & SMAC_ITEM_BASE_RADIUS));
    size_t dead_idx;
    CHECK(smac_sim_find_base_index(&w, exposed_base, &dead_idx) != 0);
    check_round_trip(&w);

    w.factions[runner_up].sanctions_turns = 5;
    w.factions[runner_up].council_expelled = 1;
    pass_council_policy(&w, SMAC_PROPOSAL_REPEAL_CHARTER);
    CHECK(w.council.charter_repealed == 1);
    CHECK(w.factions[runner_up].sanctions_turns == 0 && w.factions[runner_up].council_expelled == 0);
    pass_council_policy(&w, SMAC_PROPOSAL_REINSTATE_CHARTER);
    CHECK(w.council.charter_repealed == 0);

    int64_t total_votes = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        total_votes += smac_world_council_votes(&w, f);
    int64_t winner_votes = smac_world_council_votes(&w, winner);
    CHECK(winner_votes == 24 && total_votes == 32);
    CHECK(4 * winner_votes >= 3 * total_votes);
    w.council.last_council_turn = 0;
    CHECK(!smac_world_can_convene_council(&w, winner, SMAC_PROPOSAL_SUPREME_LEADER));
    REJECT(w, smac_world_convene_council(&w, SMAC_PROPOSAL_SUPREME_LEADER));
    for (size_t i = 0; i < w.unit_count; ++i) {
        if (w.units[i].alive && w.units[i].faction_id == 7)
            smac_sim_kill_unit(&w, &w.units[i]);
    }
    smac_sim_check_eliminations(&w);
    CHECK(w.factions[7].eliminated == 1);
    CHECK(!smac_world_convene_council(&w, SMAC_PROPOSAL_SUPREME_LEADER));
    CHECK(w.council.candidate_a == winner && w.council.candidate_b == runner_up);
    uint8_t eligible = w.council.eligible_mask;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!(eligible & (1u << f))) continue;
        w.active_faction = f;
        CHECK(!smac_world_cast_council_vote(&w, f == winner || f == runner_up ? f : 0));
    }
    w.active_faction = winner;
    CHECK(!w.council.session_active && w.council.last_passed == 1);
    CHECK(w.victory_type == SMAC_VICTORY_DIPLOMATIC && w.victory_faction == winner);
    check_round_trip(&w);
    smac_world_free(&w);

    w = (smac_world){0};
    council_setup(&w, &cr, 0x7e);
    for (size_t i = 0; i < w.tile_count; ++i) w.tiles[i].altitude_level = 4;
    found(&w, 4, 4);
    next_faction(&w, 2);
    found(&w, 8, 6);
    place(&w, unit_of(&w, 2, 0), 14, 4);
    next_faction(&w, 1);
    for (uint8_t f = 2; f <= COUNT(factions); ++f)
        stance(&w, 1, f, SMAC_DIPLO_TREATY);

    sea_proto = SMAC_SIM_MAX_PROTOS - 1;
    w.protos[sea_proto] = w.protos[w.units[0].proto_id];
    w.protos[sea_proto].triad = 1;
    CHECK(!smac_sim_add_unit(&w, 1, sea_proto, 8, 4, -1, &ship_id));
    smac_world_tile_at(&w, 8, 4)->altitude_level = 2;
    smac_world_tile_at(&w, 8, 6)->altitude_level = 0;
    smac_world_tile_at(&w, 8, 8)->altitude_level = 0;

    pass_council_policy(&w, SMAC_PROPOSAL_LAUNCH_SOLAR_SHADE);
    CHECK(!smac_sim_find_unit_index(&w, ship_id, &ship));
    CHECK(w.units[ship].alive && w.units[ship].x == 8 && w.units[ship].y == 8);
    CHECK(!(smac_world_tile_at(&w, 8, 6)->items & SMAC_ITEM_UNIT));
    smac_world_free(&w);
}

int main(void)
{
    test_diplomacy_contacts_offers_and_pacts();
    test_diplomacy_trades_atrocities_and_v6();
    test_council_election_veto_and_commerce();
    test_council_climate_charter_and_supreme_leader();
    return EXIT_SUCCESS;
}
