/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_SIM_INTERNAL_H
#define SMAC_SIM_INTERNAL_H

#include "sim/world.h"

int32_t smac_sim_calc_proto_cost(const smac_rules *r, uint8_t chassis_id, uint8_t weapon_id,
                                 uint8_t armor_id, uint8_t reactor_id, uint32_t ability_flags);
uint8_t smac_sim_calc_proto_carry(const smac_rules *r, uint8_t chassis_id, uint8_t weapon_id,
                                 uint8_t reactor_id, uint32_t ability_flags);
int smac_sim_faction_has_freeproto(const smac_world *w, uint8_t faction_id);
int smac_sim_proto_needs_prototyping(const smac_world *w, uint8_t faction_id, uint16_t proto_id);
int32_t smac_sim_base_unit_raw_cost(const smac_world *w, const smac_sim_base *b, uint16_t proto_id);
void smac_sim_mark_proto_tried(smac_world *w, uint8_t faction_id, uint16_t proto_id);
int smac_sim_proto_icon(const smac_world *w, uint16_t proto_id);
int smac_sim_proto_is_ogre(const smac_world *w, uint16_t proto_id);
int smac_sim_proto_is_fungal_tower(const smac_world *w, uint16_t proto_id);
int smac_sim_proto_is_psi_artillery(const smac_world *w, uint16_t proto_id);
int smac_sim_proto_is_native_transport(const smac_world *w, uint16_t proto_id);
int32_t smac_sim_unit_max_moves_thirds(const smac_world *w, const smac_sim_unit *u);
int32_t smac_sim_air_max_range(const smac_world *w, const smac_sim_unit *u);
uint8_t smac_sim_transport_capacity(const smac_world *w, const smac_sim_unit *transport);
int smac_sim_transport_can_carry(const smac_world *w, const smac_sim_unit *transport,
                                 const smac_sim_unit *passenger);
size_t smac_sim_transport_load_count(const smac_world *w, uint32_t transport_id);
void smac_sim_kill_unit(smac_world *w, smac_sim_unit *u);
void smac_sim_set_default_production(const smac_world *w, smac_sim_base *b);
int32_t smac_sim_rule_tech_idx(const smac_rules *r, size_t row_idx);

int smac_sim_valid_rules_ptrs(const smac_rules *r);
uint64_t smac_sim_rules_fingerprint_v4(const smac_rules *r);
int smac_sim_rules_has_hq(const smac_rules *r);
int32_t smac_sim_rule_i32(const smac_rules *r, size_t idx, size_t col, int32_t fallback);
int32_t smac_sim_distance(const smac_world *w, int32_t x1, int32_t y1, int32_t x2, int32_t y2);
int smac_sim_base_radius_offset(uint8_t slot, int32_t *out_dx, int32_t *out_dy);
void smac_sim_reveal_around(smac_world *w, int32_t x, int32_t y, int32_t radius, uint8_t faction_id);
void smac_sim_reveal_owned_sensors(smac_world *w);
void smac_sim_reveal_base_radius(smac_world *w, int32_t x, int32_t y, uint8_t faction_id);
int32_t smac_sim_unit_sight_radius(const smac_world *w, const smac_sim_unit *u);
int smac_sim_tile_has_any_unit(const smac_world *w, int32_t x, int32_t y);
int smac_sim_tile_has_friendly_sensor(const smac_world *w, int32_t x, int32_t y, uint8_t faction_id);
void smac_sim_refresh_unit_tile_flag(smac_world *w, int32_t x, int32_t y);
int smac_sim_find_unit_index(const smac_world *w, uint32_t unit_id, size_t *out_idx);
int smac_sim_find_base_index(const smac_world *w, uint32_t base_id, size_t *out_idx);
int smac_sim_add_unit(smac_world *w, uint8_t faction_id, uint16_t proto_id,
                      int32_t x, int32_t y, int16_t home_base_id, uint32_t *out_id);
int smac_sim_add_base(smac_world *w, uint8_t faction_id, int32_t x, int32_t y,
                      const char *name, uint8_t pop_size, uint32_t *out_id);
int smac_sim_grant_faction_facilities(smac_world *w, size_t base_idx, int only_freefac);
void smac_sim_recalc_base(smac_world *w, size_t base_idx);
void smac_sim_recalc_faction_bases(smac_world *w, uint8_t faction_id);
void smac_sim_recalc_network_backbone(smac_world *w);
void smac_sim_recalc_bases_near_tile(smac_world *w, int32_t x, int32_t y);
int32_t smac_sim_alloc_cap(const smac_world *w, uint8_t faction_id);
void smac_sim_auto_assign_workers(smac_world *w, size_t base_idx);
void smac_sim_adjust_workers(smac_world *w, size_t base_idx);
const smac_faction *smac_sim_faction_rules(const smac_world *w, uint8_t faction_id);
int smac_sim_faction_has_mod(const smac_world *w, uint8_t faction_id, const char *kind);
int smac_sim_faction_is_alien(const smac_world *w, uint8_t faction_id);
int smac_sim_faction_is_aquatic(const smac_world *w, uint8_t faction_id);
uint32_t smac_sim_faction_free_abilities(const smac_world *w, uint8_t faction_id,
                                        uint8_t chassis_id, uint8_t weapon_id, uint8_t armor_id);
int smac_sim_faction_has_mod_value(const smac_world *w, uint8_t faction_id, const char *kind,
                                   const char *value);
int32_t smac_sim_faction_mod_i32(const smac_world *w, uint8_t faction_id, const char *kind,
                                 int32_t fallback);
int32_t smac_sim_faction_mod_sum_i32(const smac_world *w, uint8_t faction_id, const char *kind);
void smac_sim_base_pop_limits(const smac_world *w, uint8_t faction_id, int32_t *out_limit,
                              int32_t *out_limit_mid);
int32_t smac_sim_faction_social_rating(const smac_world *w, uint8_t faction_id, const char *stat_name);
int32_t smac_sim_faction_intrinsic_social(const smac_world *w, uint8_t faction_id,
                                         smac_socio_stat stat);
int smac_sim_faction_has_tech(const smac_world *w, uint8_t faction_id, int16_t preq);
void smac_sim_sync_tech_share(smac_world *w, uint8_t fac);
int smac_sim_faction_has_project(const smac_world *w, uint8_t faction_id, const char *name_substr);
int smac_sim_specialist_legal(const smac_world *w, uint8_t faction_id, uint8_t citizen_idx);
uint8_t smac_sim_default_specialist(const smac_world *w, uint8_t faction_id);
int32_t smac_sim_prod_row_mult(const smac_world *w, uint8_t faction_id);
int32_t smac_sim_growth_row_mult(const smac_world *w, int32_t growth_rating);
int smac_sim_base_can_build(const smac_world *w, const smac_sim_base *b,
                            uint8_t is_facility, uint16_t item_id);
int32_t smac_sim_base_free_support(const smac_world *w, uint8_t faction_id);
int smac_sim_unit_needs_support(const smac_world *w, const smac_sim_unit *u);
#define SMAC_BASE_FLAG_OBJECTIVE_LEGACY 0x08u

uint32_t smac_sim_unit_abilities(const smac_world *w, const smac_sim_unit *u);
int smac_sim_unit_is_submarine(const smac_world *w, const smac_sim_unit *u);
int smac_sim_base_has_facility(const smac_sim_base *b, uint16_t id);
int smac_sim_base_has_facility_named(const smac_world *w, const smac_sim_base *b,
                                     const char *name_substr);
int smac_sim_populate_protos_from_rules(smac_world *w, const smac_rules *rules);
void smac_sim_sync_active_seat(smac_world *w);
int smac_sim_terraform_tile_legal(const smac_world *w, const smac_sim_unit *u, uint8_t terrain_idx);
int smac_sim_is_convoy_order(uint8_t order);
int smac_sim_convoy_tile_legal(const smac_world *w, const smac_sim_unit *u, uint8_t order,
                               int32_t *out_amount);
void smac_sim_cancel_illegal_terraforms(smac_world *w, int32_t x, int32_t y);
void smac_sim_advance_terraforming(smac_world *w, uint8_t faction_id);
void smac_sim_check_base_ecology(smac_world *w, size_t base_idx);
size_t smac_sim_pick_native_eco_proto(smac_world *w, uint8_t triad);

int smac_sim_is_pact(const smac_world *w, uint8_t faction_id, uint8_t other_faction);
int smac_sim_tile_passable_for_triad(const smac_world *w, int32_t x, int32_t y,
                                    const smac_sim_tile *t, uint8_t triad);
void smac_sim_update_contacts(smac_world *w);
void smac_sim_update_contacts_near(smac_world *w, uint8_t faction_id, int32_t x, int32_t y, int radius);
void smac_sim_prune_stale_offers(smac_world *w);
void smac_sim_prune_council_faction(smac_world *w, uint8_t faction_id);
void smac_sim_on_hostile_act(smac_world *w, uint8_t attacker, uint8_t defender);
void smac_sim_record_atrocity(smac_world *w, uint8_t offender, uint8_t victim, int major);
int32_t smac_sim_base_commerce(const smac_world *w, size_t base_idx);
void smac_sim_advance_diplomacy_turn(smac_world *w, uint8_t faction_id);
void smac_sim_advance_diplomacy_round(smac_world *w);
void smac_sim_transfer_base(smac_world *w, size_t base_idx, uint8_t new_faction);
void smac_sim_grant_tech(smac_world *w, uint8_t faction_id, int32_t tech_idx);
void smac_sim_destroy_base_cleanup(smac_world *w, int32_t dst_x, int32_t dst_y, int32_t blast, const uint8_t *fac_lost, const uint8_t *destroyed);

int smac_sim_can_attack_unit(const smac_world *w, const smac_sim_unit *att,
                             const smac_sim_unit *def, const smac_sim_tile *dst);
int smac_sim_is_planet_buster(const smac_world *w, const smac_sim_proto *p);
int smac_sim_is_tectonic_missile(const smac_world *w, const smac_sim_proto *p);
int smac_sim_is_fungal_missile(const smac_world *w, const smac_sim_proto *p);
int smac_sim_is_special_payload_missile(const smac_world *w, const smac_sim_proto *p);
int smac_sim_nerve_gas_allowed(const smac_sim_proto *ap, const smac_sim_unit *def,
                              int use_nerve_gas);
void smac_sim_compute_combat_strengths(const smac_world *w, const smac_sim_unit *att,
                                       const smac_sim_unit *def, const smac_sim_tile *dst,
                                       int use_nerve_gas, int64_t *out_atk, int64_t *out_dfs);
size_t smac_sim_strongest_enemy(const smac_world *w, int32_t x, int32_t y, uint8_t fac,
                                const smac_sim_unit *att, int use_nerve_gas);
void smac_sim_resolve_combat(smac_world *w, size_t att_idx, size_t def_idx,
                             int32_t dx, int32_t dy, int use_nerve_gas,
                             smac_combat_result *out);
int smac_sim_can_bombard_idx(const smac_world *w, size_t idx, int32_t dst_x, int32_t dst_y);
int smac_sim_bombard_idx(smac_world *w, size_t idx, int32_t dst_x, int32_t dst_y,
                         smac_combat_result *combat_out);
void smac_sim_apply_base_morale(smac_world *w, const smac_sim_base *b, smac_sim_unit *u);
int smac_sim_is_probe(const smac_world *w, const smac_sim_proto *p);
void smac_sim_recalc_commerce_group(smac_world *w, uint8_t faction_id);
void smac_sim_evacuate_base_tile(smac_world *w, size_t base_idx, uint8_t prev_owner);
void smac_sim_establish_contact(smac_world *w, uint8_t faction_a, uint8_t faction_b);

int32_t smac_sim_ai_faction_power(const smac_world *w, uint8_t faction_id);
int smac_sim_ai_govern_base_stats(smac_world *w, uint32_t base_id, uint32_t governor_flags,
                                  smac_ai_turn_stats *stats);
int smac_sim_ai_automate_unit_stats(smac_world *w, uint32_t unit_id,
                                    smac_ai_turn_stats *stats);
size_t smac_sim_ai_native_prepare(smac_world *w, uint32_t *out_ids, size_t max_ids);
void smac_sim_ai_native_step_unit(smac_world *w, uint32_t unit_id,
                                  smac_ai_turn_stats *stats);

int smac_sim_world_has_project(const smac_world *w, const char *name_substr);
int smac_sim_is_transcendent_thought(const smac_world *w, int32_t tech_idx);
void smac_sim_check_corner_foil(smac_world *w);
void smac_sim_check_eliminations(smac_world *w);
void smac_sim_check_eliminations_by(smac_world *w, uint8_t killer_faction);
void smac_sim_on_faction_liberated(smac_world *w, uint8_t liberated, uint8_t liberator, uint8_t captor);
void smac_sim_repair_active_faction(smac_world *w);
void smac_sim_on_project_completed(smac_world *w, uint8_t fac, uint16_t fac_id);
void smac_sim_on_diplomatic_victory(smac_world *w, uint8_t winner);
void smac_sim_advance_victory_round(smac_world *w);

int smac_sim_init_from_map_roster(smac_world *w, const smac_rules *r,
                                  const smac_map *map, uint64_t seed,
                                  uint8_t mask, const uint8_t roster_opt[7]);
#endif
