/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_SIM_WORLD_H
#define SMAC_SIM_WORLD_H

#include <stddef.h>
#include <stdint.h>

#include "core/rng.h"
#include "fmt/map.h"
#include "fmt/sav.h"
#include "rules/rules.h"

enum {
    SMAC_SIM_MAX_FACTIONS = 8, /* Slot 0 is native/neutral, slots 1 through 7 are factions. */
    SMAC_SIM_MAX_HUMANS = 7, /* Owner-approved v0.4.0 full 7-faction human support. */
    SMAC_SIM_MAX_PROTOS = 512,
    SMAC_SIM_MAX_UNITS = 4096,
    SMAC_SIM_MAX_BASES = 1024,
    SMAC_SIM_MAX_BASE_SPECS = 255,
    SMAC_SIM_BASE_RADIUS_TILES = 21,
    SMAC_SIM_NAME_BYTES = 32,
    SMAC_SIM_NATIVE_MAGIC_LEN = 8,
    SMAC_SIM_NATIVE_VERSION = 12,
    SMAC_SIM_MAX_OFFERS = 32,
    SMAC_SIM_MAX_NATIVE_BYTES = 16 * 1024 * 1024
};

#define SMAC_ITEM_BASE        0x00000001u
#define SMAC_ITEM_UNIT        0x00000002u
#define SMAC_ITEM_FARM        0x00000004u
#define SMAC_ITEM_ENRICHER    0x00000008u
#define SMAC_ITEM_MINE        0x00000010u
#define SMAC_ITEM_FUNGUS      0x00000020u
#define SMAC_ITEM_SOLAR       0x00000040u
#define SMAC_ITEM_RIVER       0x00000080u
#define SMAC_ITEM_RIVER_SRC   0x00000100u
#define SMAC_ITEM_MONOLITH    0x00000800u
#define SMAC_ITEM_BASE_RADIUS 0x00001000u
#define SMAC_ITEM_BUNKER      0x00002000u
#define SMAC_ITEM_AIRBASE     0x00004000u
#define SMAC_ITEM_ROAD        0x00008000u
#define SMAC_ITEM_FOREST      0x00020000u
#define SMAC_ITEM_SENSOR      0x00040000u
#define SMAC_ITEM_MAGTUBE     0x00080000u
#define SMAC_ITEM_SUPPLY_POD  0x00100000u
#define SMAC_ITEM_BOREHOLE    0x00200000u
#define SMAC_ITEM_MIRROR      0x00400000u
#define SMAC_ITEM_CONDENSER   0x01000000u
#define SMAC_ITEM_NUTRIENT_RES 0x10000000u
#define SMAC_ITEM_MINERAL_RES  0x20000000u
#define SMAC_ITEM_ENERGY_RES   0x40000000u
#define SMAC_ITEM_BONUS_RES    (SMAC_ITEM_NUTRIENT_RES | SMAC_ITEM_MINERAL_RES | SMAC_ITEM_ENERGY_RES)

#define SMAC_LM_CRATER     UINT16_C(0x0001)
#define SMAC_LM_VOLCANO    UINT16_C(0x0002)
#define SMAC_LM_JUNGLE     UINT16_C(0x0004)
#define SMAC_LM_URANIUM    UINT16_C(0x0008)
#define SMAC_LM_SARGASSO   UINT16_C(0x0010)
#define SMAC_LM_RUINS      UINT16_C(0x0020)
#define SMAC_LM_DUNES      UINT16_C(0x0040)
#define SMAC_LM_FRESH      UINT16_C(0x0080)
#define SMAC_LM_MESA       UINT16_C(0x0100)
#define SMAC_LM_CANYON     UINT16_C(0x0200)
#define SMAC_LM_GEOTHERMAL UINT16_C(0x0400)
#define SMAC_LM_RIDGE      UINT16_C(0x0800)
#define SMAC_LM_BOREHOLE   UINT16_C(0x1000)
#define SMAC_LM_NEXUS      UINT16_C(0x2000)
#define SMAC_LM_UNITY      UINT16_C(0x4000)
#define SMAC_LM_FOSSIL     UINT16_C(0x8000)
#define SMAC_LM_BASE_MASK  UINT16_C(0x0FFF)
#define SMAC_LM_EXPANSION_MASK UINT16_C(0xFFFF)

#define SMAC_BASE_FLAG_RIOT       0x01u
#define SMAC_BASE_FLAG_GOLDEN_AGE 0x02u
#define SMAC_BASE_FLAG_HURRIED    0x04u
#define SMAC_BASE_FLAG_SOLD_FAC   0x08u
#define SMAC_BASE_FLAG_OBJECTIVE  0x10u
#define SMAC_BASE_FLAG_NODE_LINKED 0x20u
#define SMAC_BASE_FLAG_GATED 0x40u
#define SMAC_UNIT_FLAG_MOVED      0x01u
#define SMAC_UNIT_FLAG_MONOLITH   0x02u
#define SMAC_UNIT_FLAG_DROPPED     0x04u
#define SMAC_PROTO_FLAG_PROTOTYPED 0x01u

#define SMAC_ABIL_SUPER_FORMER      (UINT32_C(1) << 0)
#define SMAC_ABIL_DEEP_RADAR        (UINT32_C(1) << 1)
#define SMAC_ABIL_CLOAKING          (UINT32_C(1) << 2)
#define SMAC_ABIL_AMPHIBIOUS        (UINT32_C(1) << 3)
#define SMAC_ABIL_DROP_PODS         (UINT32_C(1) << 4)
#define SMAC_ABIL_AIR_SUPERIORITY   (UINT32_C(1) << 5)
#define SMAC_ABIL_SUBMARINE         (UINT32_C(1) << 6)
#define SMAC_ABIL_CARRIER_DECK      (UINT32_C(1) << 7)
#define SMAC_ABIL_AAA               (UINT32_C(1) << 8)
#define SMAC_ABIL_COMM_JAMMER       (UINT32_C(1) << 9)
#define SMAC_ABIL_ANTIGRAV          (UINT32_C(1) << 10)
#define SMAC_ABIL_EMPATH            (UINT32_C(1) << 11)
#define SMAC_ABIL_POLYMORPHIC       (UINT32_C(1) << 12)
#define SMAC_ABIL_FUNGICIDE_TANKS   (UINT32_C(1) << 13)
#define SMAC_ABIL_HIGH_MORALE       (UINT32_C(1) << 14)
#define SMAC_ABIL_HEAVY_ARTILLERY   (UINT32_C(1) << 15)
#define SMAC_ABIL_CLEAN_REACTOR     (UINT32_C(1) << 16)
#define SMAC_ABIL_BLINK             (UINT32_C(1) << 17)
#define SMAC_ABIL_TRANCE            (UINT32_C(1) << 18)
#define SMAC_ABIL_HEAVY_TRANSPORT   (UINT32_C(1) << 19)
#define SMAC_ABIL_NERVE_GAS         (UINT32_C(1) << 20)
#define SMAC_ABIL_REPAIR_BAY        (UINT32_C(1) << 21)
#define SMAC_ABIL_NON_LETHAL        (UINT32_C(1) << 22)
#define SMAC_ABIL_SLOW_UNIT         (UINT32_C(1) << 23)
#define SMAC_ABIL_SOPORIFIC         (UINT32_C(1) << 24)
#define SMAC_ABIL_DISSOCIATIVE      (UINT32_C(1) << 25)
#define SMAC_ABIL_MARINE            (UINT32_C(1) << 26)
#define SMAC_ABIL_FUEL_NANOCELLS    (UINT32_C(1) << 27)
#define SMAC_ABIL_ALGORITHMIC       (UINT32_C(1) << 28)

typedef enum smac_dir {
    SMAC_DIR_N = 0,
    SMAC_DIR_NE,
    SMAC_DIR_E,
    SMAC_DIR_SE,
    SMAC_DIR_S,
    SMAC_DIR_SW,
    SMAC_DIR_W,
    SMAC_DIR_NW,
    SMAC_DIR_COUNT
} smac_dir;

typedef enum smac_unit_order {
    SMAC_ORDER_NONE = 0,
    SMAC_ORDER_HOLD = 1,
    SMAC_ORDER_SENTRY = 2,
    SMAC_ORDER_CONVOY_NUTRIENTS = 3,
    SMAC_ORDER_CONVOY_MINERALS = 4,
    SMAC_ORDER_CONVOY_ENERGY = 5,
    SMAC_ORDER_TERRAFORM_BASE = 16
} smac_unit_order;

typedef enum smac_pod_outcome {
    SMAC_POD_NONE = 0,
    SMAC_POD_ENERGY,
    SMAC_POD_MINERALS,
    SMAC_POD_TECH,
    SMAC_POD_RESOURCE,
    SMAC_POD_UNIT,
    SMAC_POD_WORMS,
    SMAC_POD_ARTIFACT,
    SMAC_POD_OGRE,
    SMAC_POD_TOWER
} smac_pod_outcome;

typedef struct smac_sim_tile {
    uint8_t altitude_level;
    uint8_t contour;
    uint8_t region;
    uint8_t rockiness;
    uint8_t rainfall_raw;
    uint8_t sav_climate; /* 0: use rainfall_raw; 1: Arid, 2: Moist, 3: Rainy. */
    uint8_t visibility_mask;
    int8_t owner;
    uint16_t landmarks;
    uint32_t items;
} smac_sim_tile;

typedef struct smac_tile_yield {
    int32_t nutrients;
    int32_t minerals;
    int32_t energy;
} smac_tile_yield;

typedef enum smac_socio_stat {
    SMAC_SOCIO_ECONOMY = 0,
    SMAC_SOCIO_EFFIC,
    SMAC_SOCIO_SUPPORT,
    SMAC_SOCIO_TALENT,
    SMAC_SOCIO_MORALE,
    SMAC_SOCIO_POLICE,
    SMAC_SOCIO_GROWTH,
    SMAC_SOCIO_PLANET,
    SMAC_SOCIO_PROBE,
    SMAC_SOCIO_INDUSTRY,
    SMAC_SOCIO_RESEARCH,
    SMAC_SOCIO_COUNT
} smac_socio_stat;

enum {
    SMAC_DIPLO_COMMLINK = 0x0001u,
    SMAC_DIPLO_TRUCE = 0x0002u,
    SMAC_DIPLO_TREATY = 0x0004u,
    SMAC_DIPLO_PACT = 0x0008u,
    SMAC_DIPLO_VENDETTA = 0x0010u,
    SMAC_DIPLO_INFILTRATED = 0x0020u,
    SMAC_DIPLO_ATROCITY_VICTIM = 0x0040u,
    SMAC_DIPLO_SURRENDERED = 0x0080u,
    SMAC_DIPLO_DEMAND_WITHDRAW = 0x0100u,
    SMAC_DIPLO_VALID_MASK = 0x01FFu
};

typedef enum smac_offer_kind {
    SMAC_OFFER_NONE = 0,
    SMAC_OFFER_TRUCE,
    SMAC_OFFER_TREATY,
    SMAC_OFFER_PACT,
    SMAC_OFFER_TRADE,
    SMAC_OFFER_GIFT,
    SMAC_OFFER_DEMAND,
    SMAC_OFFER_DEMAND_WITHDRAW,
    SMAC_OFFER_SURRENDER,
    SMAC_OFFER_COUNT
} smac_offer_kind;

typedef struct smac_diplo_offer {
    uint32_t id;
    uint8_t active, kind, from_faction, to_faction;
    uint8_t give_maps, want_maps, give_commlink, want_commlink;
    int16_t give_tech, want_tech;
    int32_t give_energy, want_energy, give_loan_payment;
    uint8_t give_loan_turns;
    uint32_t give_base_id, want_base_id, created_turn;
} smac_diplo_offer;

typedef enum smac_council_proposal_kind {
    SMAC_PROPOSAL_ELECT_GOVERNOR = 0,
    SMAC_PROPOSAL_SUPREME_LEADER = 1,
    SMAC_PROPOSAL_SALVAGE_CORE = 2,
    SMAC_PROPOSAL_GLOBAL_TRADE_PACT = 3,
    SMAC_PROPOSAL_REPEAL_TRADE_PACT = 4,
    SMAC_PROPOSAL_LAUNCH_SOLAR_SHADE = 5,
    SMAC_PROPOSAL_INCREASE_SOLAR_SHADE = 6,
    SMAC_PROPOSAL_MELT_POLAR_CAPS = 7,
    SMAC_PROPOSAL_REPEAL_CHARTER = 8,
    SMAC_PROPOSAL_REINSTATE_CHARTER = 9,
    SMAC_PROPOSAL_COUNT = 10
} smac_council_proposal_kind;

typedef enum smac_victory_type {
    SMAC_VICTORY_NONE = 0,
    SMAC_VICTORY_CONQUEST,
    SMAC_VICTORY_DIPLOMATIC,
    SMAC_VICTORY_ECONOMIC,
    SMAC_VICTORY_TRANSCENDENCE,
    SMAC_VICTORY_COOPERATIVE,
    SMAC_VICTORY_TIME,
    SMAC_VICTORY_RETIREMENT,
    SMAC_VICTORY_DEFEAT,
    SMAC_VICTORY_PROGENITOR,
    SMAC_VICTORY_SCENARIO,
    SMAC_VICTORY_COUNT
} smac_victory_type;

enum {
    SMAC_RULE_VICTORY_CONQUEST      = 0x0001u,
    SMAC_RULE_VICTORY_ECONOMIC      = 0x0002u,
    SMAC_RULE_VICTORY_DIPLOMATIC    = 0x0004u,
    SMAC_RULE_VICTORY_TRANSCENDENCE = 0x0008u,
    SMAC_RULE_VICTORY_COOPERATIVE   = 0x0010u,
    SMAC_RULE_IRON_MAN              = 0x0020u,
    SMAC_RULE_RANDOM_EVENTS         = 0x0040u,
    SMAC_RULE_DEFAULT_VICTORY       = 0x001Fu,
    SMAC_RULE_VALID_MASK            = 0x007Fu
};

typedef struct smac_council_state {
    uint8_t governor_faction, global_trade_pact, charter_repealed, core_salvaged;
    uint8_t solar_shade_level, polar_caps_melted;
    uint32_t last_council_turn;
    uint8_t session_active, caller_faction, proposal_idx, candidate_a, candidate_b;
    uint8_t eligible_mask, voted_mask, votes[SMAC_SIM_MAX_FACTIONS];
    uint8_t last_passed, last_proposal_idx;
} smac_council_state;

typedef struct smac_sim_faction {
    uint8_t active;
    uint8_t is_human;
    uint8_t hotseat_seat; /* 0 through SMAC_SIM_MAX_HUMANS. */
    char file_stem[SMAC_RULES_MAX_ID];
    char formal_name[SMAC_RULES_MAX_NAME];
    char leader_name[SMAC_RULES_MAX_NAME];
    int32_t energy_credits;
    int32_t research_accum;
    uint32_t bases_founded;
    uint32_t tech_count;
    uint64_t tech_mask[2];
    int32_t research_target;
    uint8_t socio[SMAC_RULES_SOCIO_CATEGORIES];
    uint8_t alloc_econ;
    uint8_t alloc_psych;
    uint8_t alloc_labs;
    uint8_t difficulty;
    uint32_t tried_chassis_mask;
    uint64_t tried_weapon_mask;
    uint32_t tried_armor_mask;
    uint16_t diplo_flags[SMAC_SIM_MAX_FACTIONS];
    uint8_t truce_turns[SMAC_SIM_MAX_FACTIONS];
    uint8_t loan_turns[SMAC_SIM_MAX_FACTIONS];
    int32_t loan_payment[SMAC_SIM_MAX_FACTIONS];
    int8_t attitude[SMAC_SIM_MAX_FACTIONS];
    uint8_t integrity;
    uint8_t minor_atrocities;
    uint8_t major_atrocities;
    uint8_t sanctions_turns;
    uint8_t council_expelled;
    uint16_t transcendent_thoughts;
    uint8_t eliminated;
    uint8_t captured_by;
    uint8_t sat_hydro, sat_nessus, sat_power, sat_defense;
} smac_sim_faction;

typedef struct smac_sim_proto {
    uint8_t active;
    uint8_t chassis_id;
    uint8_t weapon_id;
    uint8_t armor_id;
    uint8_t reactor_id;
    uint8_t triad;
    uint8_t speed;
    uint8_t carry_capacity;
    uint8_t cost;
    uint8_t plan;
    uint8_t is_psi_weapon;
    uint8_t is_psi_armor;
    int16_t offense;
    int16_t defense;
    int16_t preq_tech;
    uint32_t ability_flags;
    char name[33];
    uint8_t flags;
    uint8_t obsolete_mask;
} smac_sim_proto;

typedef struct smac_proto_spec {
    uint8_t chassis_id;
    uint8_t weapon_id;
    uint8_t armor_id;
    uint8_t reactor_id;
    uint32_t ability_flags;
    char name[33];
} smac_proto_spec;

typedef struct smac_sim_unit {
    uint32_t id;
    uint8_t alive;
    uint8_t faction_id;
    uint8_t morale;
    uint8_t order;
    uint8_t state_flags;
    uint16_t terraform_turns;
    uint16_t proto_id;
    int16_t x;
    int16_t y;
    int16_t hp;
    int16_t max_hp;
    int16_t moves_thirds;
    int16_t max_moves_thirds;
    int16_t home_base_id;
    uint32_t transport_id;
    uint8_t air_turns_out;
} smac_sim_unit;

typedef struct smac_sim_base {
    uint32_t id;
    uint8_t alive;
    uint8_t faction_id;
    uint8_t pop_size;
    uint8_t prod_is_facility;
    uint16_t prod_id;
    int16_t x;
    int16_t y;
    int32_t nutrients_stored;
    int32_t minerals_stored;
    uint32_t worked_mask;
    uint64_t facilities_mask[2];
    int32_t nutrients_net;
    int32_t minerals_net;
    int32_t energy_net;
    int32_t economy_out;
    int32_t labs_out;
    int32_t psych_out;
    uint8_t specialist_count;
    uint8_t specialist_types[SMAC_SIM_MAX_BASE_SPECS];
    uint8_t drones;
    uint8_t talents;
    uint8_t state_flags;
    int32_t energy_ineff;
    int32_t eco_damage;
    char name[SMAC_SIM_NAME_BYTES];
    uint8_t probe_riot_turns;
    uint8_t nerve_staple_turns;
} smac_sim_base;

typedef struct smac_combat_result {
    uint8_t happened;
    uint8_t attacker_won;
    uint8_t base_captured;
    uint8_t pod_outcome;
    uint32_t attacker_id;
    uint32_t defender_id;
    uint32_t rounds;
    uint32_t attacker_strength;
    uint32_t defender_strength;
    int16_t attacker_hp_left;
    int16_t defender_hp_left;
    uint8_t withdrew;
    uint8_t captured_unit;
    uint8_t promoted;
    uint8_t collateral_hits;
    uint8_t artillery_duel;
    int32_t energy_loot;
} smac_combat_result;

enum { SMAC_SCENARIO_OBJ_DISABLED = 9999 };

typedef struct smac_scenario_state {
    uint8_t active;
    uint32_t flags;
    uint32_t start_year;
    uint32_t end_year;
    int32_t objective_victory_count;
    int32_t objective_instant_count;
    int32_t param_a;
    int32_t param_b;
} smac_scenario_state;

/* The world owns its dynamic arrays and borrows rules for its lifetime. */
typedef struct smac_world {
    const smac_rules *rules;
    uint32_t ruleset_is_expansion;
    uint64_t rules_fingerprint;
    uint32_t turn;
    uint32_t year;
    uint8_t active_faction;
    uint32_t active_seat_player;
    smac_rng rng;
    uint32_t axis_x;
    uint32_t axis_y;
    uint32_t landmark_count;
    smac_map_landmark landmarks[SMAC_MAP_MAX_LANDMARKS];
    smac_sim_tile *tiles;
    size_t tile_count;
    smac_sim_faction factions[SMAC_SIM_MAX_FACTIONS];
    smac_faction *custom_factions[SMAC_SIM_MAX_FACTIONS];
    smac_sim_proto *protos;
    size_t proto_count;
    smac_sim_unit *units;
    size_t unit_count;
    size_t unit_cap;
    uint32_t next_unit_id;
    smac_sim_base *bases;
    size_t base_count;
    size_t base_cap;
    uint32_t next_base_id;
    uint32_t next_offer_id;
    smac_diplo_offer offers[SMAC_SIM_MAX_OFFERS];
    smac_council_state council;
    uint8_t victory_type;
    uint8_t victory_faction;
    uint32_t game_rules;
    uint32_t victory_turn;
    uint8_t victory_winners_mask;
    uint8_t game_continued;
    uint8_t corner_market_faction;
    uint32_t corner_market_turn;
    uint8_t council_defied_mask;
    uint8_t council_supreme_leader;
    uint8_t sunspot_turns;
    int8_t native_life_bias; /* -1 = rare, 0 = average/default, +1 = abundant */
    smac_scenario_state scenario;
    uint8_t smart_ai;
    uint8_t bugfix_rules;
} smac_world;

/*
 * On error, initializers, commands and native loading preserve the entire
 * destination world, including RNG state and owned storage. Any function
 * with output parameters preserves them on error. Lookups also preserve
 * outputs when no match is found.
 */
uint64_t smac_rules_fingerprint(const smac_rules *rules);
int smac_world_proto_legal(const smac_world *w, uint8_t faction_id, const smac_proto_spec *spec);
int32_t smac_world_proto_cost(const smac_world *w, const smac_proto_spec *spec);
int32_t smac_world_proto_build_cost(const smac_world *w, uint32_t base_id, uint16_t proto_id);
int smac_world_design_proto(smac_world *w, uint8_t faction_id, const smac_proto_spec *spec,
                            uint16_t *out_proto_id);
int smac_world_set_proto_obsolete(smac_world *w, uint8_t faction_id, uint16_t proto_id, int obsolete);
int smac_world_retire_proto(smac_world *w, uint8_t faction_id, uint16_t proto_id);
int smac_world_rename_proto(smac_world *w, uint8_t faction_id, uint16_t proto_id,
                            const char *name);
int32_t smac_world_upgrade_cost(const smac_world *w, uint32_t unit_id, uint16_t target_proto_id);
int smac_world_upgrade_unit(smac_world *w, uint32_t unit_id, uint16_t target_proto_id);
int smac_world_upgrade_proto_preview(const smac_world *w, uint8_t faction_id,
                                    uint16_t old_proto_id, uint16_t target_proto_id,
                                    uint32_t *out_unit_count, int32_t *out_total_cost);
int smac_world_upgrade_proto(smac_world *w, uint8_t faction_id, uint16_t old_proto_id,
                             uint16_t target_proto_id);
int smac_world_can_board_transport(const smac_world *w, uint32_t unit_id, uint32_t transport_id);
int smac_world_board_transport(smac_world *w, uint32_t unit_id, uint32_t transport_id);
int smac_world_unload_transport(smac_world *w, uint32_t transport_id);
int smac_world_set_home_base(smac_world *w, uint32_t unit_id);
int smac_world_disband_unit(smac_world *w, uint32_t unit_id);
int smac_world_can_cash_crawler(const smac_world *w, uint32_t unit_id, int32_t *out_minerals);
int smac_world_can_link_artifact(const smac_world *w, uint32_t unit_id);
int smac_world_link_artifact(smac_world *w, uint32_t unit_id);
int smac_world_can_cash_artifact(const smac_world *w, uint32_t unit_id, int32_t *out_minerals);
int smac_world_cash_artifact(smac_world *w, uint32_t unit_id);
int smac_world_can_sell_facility(const smac_world *w, uint32_t base_id, uint16_t facility_id,
                                int32_t *out_refund);
int smac_world_sell_facility(smac_world *w, uint32_t base_id, uint16_t facility_id);
int smac_world_can_nerve_staple(const smac_world *w, uint32_t base_id);
int smac_world_nerve_staple(smac_world *w, uint32_t base_id);
int smac_world_can_psi_gate(const smac_world *w, uint32_t unit_id, uint32_t dst_base_id);
int smac_world_psi_gate_unit(smac_world *w, uint32_t unit_id, uint32_t dst_base_id);
int smac_world_unit_visible_to(const smac_world *w, uint32_t unit_id, uint8_t viewer_faction);
int smac_world_can_airdrop(const smac_world *w, uint32_t unit_id, int32_t dst_x, int32_t dst_y);
int smac_world_airdrop_unit(smac_world *w, uint32_t unit_id, int32_t dst_x, int32_t dst_y);
void smac_world_free(smac_world *w);

typedef struct smac_world_gen_opts {
    uint8_t world_size_idx;
    uint32_t axis_x;
    uint32_t axis_y;
    uint8_t ocean_level;
    uint8_t erosion_level;
    uint8_t cloud_cover;
    uint8_t native_life;
    uint8_t difficulty;
    uint32_t game_rules;
    uint8_t no_landmarks;
    uint8_t has_faction_roster;
    uint8_t faction_roster[7];
} smac_world_gen_opts;

int smac_map_generate(const smac_rules *rules, const smac_world_gen_opts *opts,
                      uint64_t seed, smac_map *out_map);
int smac_world_init_generated(smac_world *w, const smac_rules *rules,
                              const smac_world_gen_opts *opts, uint64_t seed,
                              uint8_t human_faction_mask);
int smac_world_is_perihelion(const smac_world *w);

/*
 * The destination *w MUST be zero-initialized ({0}) or hold a previously
 * initialized smac_world. On success, prior allocations are freed and
 * replaced. On error, *w is left unchanged.
 */
int smac_world_init_from_map(smac_world *w, const smac_rules *rules,
                             const smac_map *map, uint64_t seed,
                             uint8_t human_faction_mask);
/*
 * L2 legacy import loads verified turn-boundary state (map, landmarks, active
 * factions, prototypes, bases, and on-map unit positions and home bases) and
 * starts at the first active faction with fresh unit HP and full movement.
 * Mid-turn legacy fields (partial movement, unit damage, active-faction cursor,
 * and faction-state blocks) remain deferred to L4 interchange under OPEN-006.
 *
 * The destination *w MUST be zero-initialized ({0}) or hold a previously
 * initialized smac_world. On success, prior allocations are freed and
 * replaced. On error, *w is left unchanged.
 */
int smac_world_init_from_sav(smac_world *w, const smac_rules *rules,
                             const smac_sav *sav, uint64_t seed,
                             uint8_t human_faction_mask);
uint64_t smac_world_hash(const smac_world *w);

uint16_t smac_world_diplo_flags(const smac_world *w, uint8_t faction_a, uint8_t faction_b);
int32_t smac_world_faction_attitude(const smac_world *w, uint8_t from_faction, uint8_t to_faction);
int32_t smac_world_base_commerce(const smac_world *w, uint32_t base_id);
int smac_world_has_infiltration(const smac_world *w, uint8_t viewer_faction, uint8_t target_faction);
int smac_world_declare_vendetta(smac_world *w, uint8_t target_faction);
int smac_world_cancel_pact(smac_world *w, uint8_t target_faction);
int smac_world_propose_diplomacy(smac_world *w, const smac_diplo_offer *proposal, uint32_t *out_offer_id, int *out_accepted);
int smac_world_respond_offer(smac_world *w, uint32_t offer_id, int accept);
int smac_world_cancel_offer(smac_world *w, uint32_t offer_id);
int32_t smac_world_council_votes(const smac_world *w, uint8_t faction_id);
int smac_world_can_convene_council(const smac_world *w, uint8_t faction_id, uint8_t proposal_idx);
int smac_world_convene_council(smac_world *w, uint8_t proposal_idx);
int smac_world_cast_council_vote(smac_world *w, uint8_t vote);
int smac_world_obliterate_base(smac_world *w, uint32_t base_id);

typedef enum smac_probe_mission {
    SMAC_PROBE_INFILTRATE = 0,
    SMAC_PROBE_STEAL_TECH,
    SMAC_PROBE_SABOTAGE,
    SMAC_PROBE_DRAIN_ENERGY,
    SMAC_PROBE_INCITE_RIOTS,
    SMAC_PROBE_ASSASSINATE,
    SMAC_PROBE_MIND_CONTROL,
    SMAC_PROBE_GENETIC_PLAGUE,
    SMAC_PROBE_SUBVERT_UNIT,
    SMAC_PROBE_FREE_LEADER,
    SMAC_PROBE_MISSION_COUNT
} smac_probe_mission;

typedef struct smac_probe_order {
    uint8_t mission;
    int32_t target_x;
    int32_t target_y;
    int16_t target_tech;
    int16_t target_facility;
    uint8_t frame_faction;
    uint8_t high_security;
    uint8_t target_faction;
} smac_probe_order;

typedef struct smac_probe_result {
    uint8_t executed;
    uint8_t succeeded;
    uint8_t probe_survived;
    uint8_t promoted;
    uint8_t exposed;
    uint8_t intercepted;
    uint8_t interception_won;
    uint8_t framed_faction;
    uint8_t atrocity;
    int32_t energy_spent;
    int32_t energy_stolen;
    int32_t research_lost;
    int16_t stolen_tech;
    int16_t destroyed_facility;
    uint32_t subverted_id;
    uint8_t liberated_faction;
} smac_probe_result;

int32_t smac_world_probe_cost(const smac_world *w, uint32_t unit_id,
                              const smac_probe_order *order);
int smac_world_can_probe(const smac_world *w, uint32_t unit_id,
                         const smac_probe_order *order);
int smac_world_probe_action(smac_world *w, uint32_t unit_id,
                            const smac_probe_order *order,
                            smac_probe_result *result_out);

typedef enum smac_governor_flags {
    SMAC_GOV_NONE     = 0u,
    SMAC_GOV_EXPLORE  = 1u << 0,
    SMAC_GOV_DISCOVER = 1u << 1,
    SMAC_GOV_BUILD    = 1u << 2,
    SMAC_GOV_CONQUER  = 1u << 3,
    SMAC_GOV_CITIZENS = 1u << 4,
    SMAC_GOV_PROD     = 1u << 5,
    SMAC_GOV_HURRY    = 1u << 6
} smac_governor_flags;

typedef struct smac_ai_turn_stats {
    uint32_t bases_founded;
    uint32_t units_moved;
    uint32_t combats;
    uint32_t probe_ops;
    uint32_t terraforms_started;
    uint32_t diplo_actions;
    uint32_t council_votes;
    uint32_t designs_created;
    uint32_t prod_changes;
    uint32_t hurries;
    uint32_t socio_changes;
    uint32_t research_picks;
} smac_ai_turn_stats;

int smac_world_ai_choose_research(smac_world *w, uint8_t faction_id, int32_t *out_tech);
int smac_world_ai_govern_base(smac_world *w, uint32_t base_id, uint32_t governor_flags);
int smac_world_ai_automate_unit(smac_world *w, uint32_t unit_id);
int smac_world_ai_take_turn(smac_world *w, smac_ai_turn_stats *stats_out);
int smac_world_ai_run_native_turn(smac_world *w, smac_ai_turn_stats *stats_out);

typedef int (*smac_ai_unit_move_cb)(void *user, uint32_t unit_id,
                                    int32_t from_x, int32_t from_y,
                                    int32_t to_x, int32_t to_y);

typedef struct smac_ai_turn_slice {
    uint8_t active;
    uint8_t is_native;
    uint8_t faction_id;
    uint8_t stage; /* 0 = admin/prepare, 1 = bases, 2 = units */
    uint32_t gov_flags;
    size_t base_idx;
    size_t unit_idx;
    uint32_t *unit_ids;
    size_t unit_count;
    size_t unit_cap;
    smac_ai_turn_stats stats;
} smac_ai_turn_slice;

void smac_ai_turn_slice_reset(smac_ai_turn_slice *slice);
void smac_ai_turn_slice_free(smac_ai_turn_slice *slice);
/* Returns 1 if more work remains, 0 when the faction/native turn completed, -1 on error.
 * work_budget == 0 defaults to 8. Executes the exact same operations in the exact same
 * order as smac_world_ai_take_turn() / smac_world_ai_run_native_turn() for bit-exact
 * smac_world_hash() and RNG parity. */
int smac_world_ai_step_slice(smac_world *w, smac_ai_turn_slice *slice,
                             int is_native, unsigned work_budget,
                             smac_ai_unit_move_cb move_cb, void *move_user,
                             smac_ai_turn_stats *stats_out);

int32_t smac_world_wrap_x(const smac_world *w, int32_t x);
int smac_world_step(const smac_world *w, int32_t x, int32_t y, smac_dir dir,
                    int32_t *out_x, int32_t *out_y);
int smac_world_tile_index(const smac_world *w, int32_t x, int32_t y,
                          size_t *out_idx);
smac_sim_tile *smac_world_tile_at(smac_world *w, int32_t x, int32_t y);
const smac_sim_tile *smac_world_tile_at_const(const smac_world *w,
                                             int32_t x, int32_t y);
int smac_world_tile_visible(const smac_world *w, int32_t x, int32_t y,
                            uint8_t faction_id);
/* Active fog-of-war sight: 1 iff any live unit (radius 1) or base (radius 2) of faction_id currently sees (x, y). smac_world_tile_visible() reports persistent explored territory. */
int smac_world_tile_in_sight(const smac_world *w, int32_t x, int32_t y, uint8_t faction_id);
int smac_world_tile_yield(const smac_world *w, int32_t x, int32_t y,
                          uint8_t faction_id, smac_tile_yield *out);
int smac_world_find_unit_at(const smac_world *w, int32_t x, int32_t y,
                            uint8_t filter_faction, uint32_t *out_unit_id);
int smac_world_find_base_at(const smac_world *w, int32_t x, int32_t y,
                            uint32_t *out_base_id);
int smac_world_base_radius_offset(uint8_t slot, int32_t *out_dx, int32_t *out_dy);
int smac_world_base_can_build(const smac_world *w, uint32_t base_id,
                             uint8_t is_facility, uint16_t item_id);

int smac_world_move_unit(smac_world *w, uint32_t unit_id, smac_dir dir,
                         smac_combat_result *combat_out);
int smac_world_combat_odds(const smac_world *w, uint32_t attacker_id,
                           int32_t dst_x, int32_t dst_y, int use_nerve_gas,
                           smac_combat_result *out);
int smac_world_attack_unit(smac_world *w, uint32_t unit_id, smac_dir dir,
                           int use_nerve_gas, smac_combat_result *combat_out);
int smac_world_can_bombard(const smac_world *w, uint32_t unit_id,
                           int32_t dst_x, int32_t dst_y);
int smac_world_bombard(smac_world *w, uint32_t unit_id, int32_t dst_x, int32_t dst_y,
                       smac_combat_result *combat_out);
int smac_world_can_launch_planet_buster(const smac_world *w, uint32_t unit_id,
                                        int32_t dst_x, int32_t dst_y);
int smac_world_launch_planet_buster(smac_world *w, uint32_t unit_id,
                                    int32_t dst_x, int32_t dst_y,
                                    smac_combat_result *combat_out);
int smac_world_can_launch_payload(const smac_world *w, uint32_t unit_id,
                                  int32_t dst_x, int32_t dst_y);
int smac_world_launch_payload(smac_world *w, uint32_t unit_id,
                              int32_t dst_x, int32_t dst_y,
                              smac_combat_result *combat_out);
int smac_world_can_terraform(const smac_world *w, uint32_t unit_id, uint8_t terrain_idx);
int32_t smac_world_terraform_turns(const smac_world *w, uint32_t unit_id, uint8_t terrain_idx);
int32_t smac_world_terraform_cost(const smac_world *w, uint32_t unit_id, uint8_t terrain_idx);
int smac_world_start_terraform(smac_world *w, uint32_t unit_id, uint8_t terrain_idx);
int smac_world_can_convoy(const smac_world *w, uint32_t unit_id, smac_unit_order order,
                          int32_t *out_amount);
int smac_world_set_unit_order(smac_world *w, uint32_t unit_id, smac_unit_order order);
int smac_world_found_base(smac_world *w, uint32_t unit_id, const char *name_opt,
                          uint32_t *out_base_id);
int smac_world_set_base_prod(smac_world *w, uint32_t base_id,
                             uint8_t is_facility, uint16_t item_id);
int smac_world_toggle_worked(smac_world *w, uint32_t base_id,
                             uint8_t radius_slot);
int smac_world_can_research(const smac_world *w, uint8_t faction_id, int32_t tech_idx);
int smac_world_set_research(smac_world *w, uint8_t faction_id, int32_t tech_idx);
int smac_world_rename_base(smac_world *w, uint32_t base_id, const char *name);
int smac_world_end_turn(smac_world *w);
int smac_world_faction_has_tech(const smac_world *w, uint8_t faction_id, int16_t preq);
int32_t smac_world_faction_social(const smac_world *w, uint8_t faction_id,
                                  smac_socio_stat stat);
int32_t smac_world_preview_social(const smac_world *w, uint8_t faction_id,
                                  const uint8_t choices[SMAC_RULES_SOCIO_CATEGORIES],
                                  smac_socio_stat stat);
int smac_world_socio_model_legal(const smac_world *w, uint8_t faction_id,
                                uint8_t category, uint8_t slot);
int32_t smac_world_socio_change_cost(const smac_world *w, uint8_t faction_id,
                                     const uint8_t choices[SMAC_RULES_SOCIO_CATEGORIES]);
int smac_world_set_socio(smac_world *w, uint8_t faction_id,
                         const uint8_t choices[SMAC_RULES_SOCIO_CATEGORIES]);
int32_t smac_world_alloc_cap(const smac_world *w, uint8_t faction_id);
int smac_world_set_alloc(smac_world *w, uint8_t faction_id,
                         uint8_t econ, uint8_t psych, uint8_t labs);
int smac_world_hurry_cost(const smac_world *w, uint32_t base_id,
                          int32_t *out_cost);
int smac_world_hurry_prod(smac_world *w, uint32_t base_id);
int smac_world_specialist_legal(const smac_world *w, uint8_t faction_id, uint8_t citizen_idx);
int smac_world_set_specialist(smac_world *w, uint32_t base_id,
                              uint8_t spec_slot, uint8_t citizen_idx);

typedef struct smac_score_report {
    uint8_t faction_id;
    uint8_t difficulty;
    uint8_t victory_type;
    uint8_t is_winner;
    uint8_t is_cooperative;
    uint8_t iron_man;
    int32_t own_citizens;
    int32_t pact_citizens;
    int32_t other_citizens;
    int32_t surrendered_citizens;
    int32_t commerce_points;
    int32_t tech_points;
    int32_t transcendent_points;
    int32_t project_points;
    int32_t victory_bonus;
    int32_t iron_man_bonus;
    int32_t total_score;
    int32_t rating_percent;
} smac_score_report;

int smac_world_set_game_rules(smac_world *w, uint32_t game_rules);
int smac_world_faction_alive(const smac_world *w, uint8_t faction_id);
uint8_t smac_world_leader_captor(const smac_world *w, uint8_t faction_id);
int smac_world_is_cooperative_victory(const smac_world *w);
int smac_world_can_continue(const smac_world *w);
int smac_world_continue_after_victory(smac_world *w);
int32_t smac_world_mandatory_retirement_year(const smac_world *w);
int32_t smac_world_retirement_warning_years(const smac_world *w);
int32_t smac_world_corner_market_cost(const smac_world *w, uint8_t faction_id);
int smac_world_can_corner_market(const smac_world *w, uint8_t faction_id);
int smac_world_corner_market(smac_world *w);
/* Single-human retirement triggers SMAC_VICTORY_RETIREMENT. With multiple humans, AI takes over (is_human = 0, hotseat_seat = 0). */
int smac_world_retire(smac_world *w, uint8_t faction_id);
int smac_world_check_victory(smac_world *w);
int32_t smac_world_subspace_generator_count(const smac_world *w, uint8_t faction_id);
int32_t smac_world_faction_objectives(const smac_world *w, uint8_t faction_id);
int smac_world_compute_score(const smac_world *w, uint8_t faction_id,
                             smac_score_report *out);

/* The caller owns the returned buffer and releases it with free(). */
int smac_world_save_native(const smac_world *w, uint8_t **out_buf,
                           size_t *out_len);
/*
 * The destination *out MUST be zero-initialized ({0}) or hold a previously
 * initialized smac_world. On success, prior allocations are freed and
 * replaced. On error, *out is left unchanged.
 */
int smac_world_load_native(const uint8_t *buf, size_t len,
                           const smac_rules *rules, smac_world *out);

/* out_map must be zero-initialized or own an initialized map. */
int smac_world_export_map(const smac_world *w, uint32_t flags, uint32_t seed, smac_map *out_map);
enum {
    SMAC_SAV_LOSS_NONE = 0,
    SMAC_SAV_LOSS_VARIANT = 1u << 0,
    SMAC_SAV_LOSS_MAP_DIMENSIONS = 1u << 1,
    SMAC_SAV_LOSS_FACTIONS = 1u << 2,
    SMAC_SAV_LOSS_CUSTOM_FACTIONS = 1u << 3,
    SMAC_SAV_LOSS_BASE_RECORDS = 1u << 4,
    SMAC_SAV_LOSS_PROJECT_OR_ORBITAL = 1u << 5,
    SMAC_SAV_LOSS_UNIT_STATE = 1u << 6,
    SMAC_SAV_LOSS_DIPLO_OR_COUNCIL = 1u << 7,
    SMAC_SAV_LOSS_VICTORY_OR_EVENTS = 1u << 8,
    SMAC_SAV_LOSS_SCENARIO = 1u << 9,
    SMAC_SAV_LOSS_PROTOTYPE = 1u << 10
};
/* out_sav must be zero-initialized or own valid state; unchanged on error. */
int smac_world_export_sav(const smac_world *w, const smac_sav *template_sav,
                          smac_sav *out_sav, uint32_t *out_loss_flags);
int smac_editor_set_elevation(smac_world *w, int32_t x, int32_t y, uint8_t radius, uint8_t altitude_level);
int smac_editor_set_rockiness(smac_world *w, int32_t x, int32_t y, uint8_t radius, uint8_t rockiness);
int smac_editor_set_rainfall(smac_world *w, int32_t x, int32_t y, uint8_t radius, uint8_t rainfall_raw);
int smac_editor_paint_item(smac_world *w, int32_t x, int32_t y, uint8_t radius, uint32_t item_bit, int add);
int smac_editor_set_landmark(smac_world *w, int32_t x, int32_t y, uint16_t lm_bit, const char *name_opt, int add);
int smac_editor_set_visibility(smac_world *w, uint8_t faction_id, int reveal);
int smac_editor_clear_enhancements(smac_world *w);
int smac_editor_clear_entities(smac_world *w);
int smac_editor_regenerate_map(smac_world *w, const smac_world_gen_opts *opts, uint64_t seed);
int smac_editor_spawn_unit(smac_world *w, uint8_t faction_id, uint16_t proto_id, int32_t x, int32_t y, uint8_t morale, uint32_t *out_unit_id);
int smac_editor_remove_unit(smac_world *w, uint32_t unit_id);
int smac_editor_place_base(smac_world *w, uint8_t faction_id, int32_t x, int32_t y, const char *name, uint8_t pop_size, uint32_t *out_base_id);
int smac_editor_remove_base(smac_world *w, uint32_t base_id);
int smac_editor_set_base_facility(smac_world *w, uint32_t base_id, uint16_t facility_id, int present);
int smac_editor_set_energy(smac_world *w, uint8_t faction_id, int32_t energy_credits);
int smac_editor_set_tech(smac_world *w, uint8_t faction_id, int32_t tech_idx, int granted);
int smac_editor_set_diplomacy(smac_world *w, uint8_t faction_a, uint8_t faction_b, uint16_t stance_flag);
int smac_editor_set_turn_year(smac_world *w, uint32_t turn, uint32_t year);
int smac_editor_set_game_rules(smac_world *w, uint32_t game_rules);
int smac_editor_set_difficulty(smac_world *w, uint8_t faction_id, uint8_t difficulty);
int smac_editor_set_active_faction(smac_world *w, uint8_t faction_id);
int smac_editor_eliminate_faction(smac_world *w, uint8_t faction_id, uint8_t captor_faction);
int smac_editor_edit_faction_identity(smac_world *w, uint8_t faction_id, const char *formal_name, const char *leader_name);
const smac_faction *smac_world_faction_rules(const smac_world *w, uint8_t faction_id);
int smac_editor_set_faction_rules(smac_world *w, uint8_t faction_id, const smac_faction *fac);
int smac_editor_set_scenario_rules(smac_world *w, const smac_scenario_state *cfg);
int smac_editor_set_base_objective(smac_world *w, uint32_t base_id, int is_objective);

#endif
