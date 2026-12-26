/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim/internal.h"
#include "fmt/txt.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static unsigned char ascii_lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + ('a' - 'A')) : c;
}

static int ascii_contains(const char *hay, const char *needle)
{
    if (!hay || !needle) return 0;
    for (; ; ++hay) {
        const char *h = hay;
        const char *n = needle;
        while (*h && *n && ascii_lower((unsigned char)*h) == ascii_lower((unsigned char)*n)) {
            ++h;
            ++n;
        }
        if (!*n) return 1;
        if (!*hay) return 0;
    }
}

static int32_t clamp_i32(int64_t v)
{
    if (v > INT32_MAX) return INT32_MAX;
    if (v < INT32_MIN) return INT32_MIN;
    return (int32_t)v;
}

static int live_fac(const smac_world *w, uint8_t fac)
{
    return w && fac > 0 && fac < SMAC_SIM_MAX_FACTIONS &&
           w->factions[fac].active && !w->factions[fac].eliminated;
}

static int any_alien_alive(const smac_world *w)
{
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (live_fac(w, f) && smac_sim_faction_is_alien(w, f)) return 1;
    return 0;
}

static int is_surrendered_to(const smac_world *w, uint8_t fac, uint8_t master)
{
    return live_fac(w, fac) && live_fac(w, master) &&
           (w->factions[fac].diplo_flags[master] & SMAC_DIPLO_SURRENDERED) != 0;
}

static int is_surrendered_to_any(const smac_world *w, uint8_t fac)
{
    for (uint8_t m = 1; m < SMAC_SIM_MAX_FACTIONS; ++m)
        if (m != fac && is_surrendered_to(w, fac, m)) return 1;
    return 0;
}

static int faction_has_base(const smac_world *w, uint8_t fac)
{
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && w->bases[i].faction_id == fac) return 1;
    return 0;
}

static const smac_sim_base *faction_hq(const smac_world *w, uint8_t fac)
{
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == fac && smac_sim_base_has_facility(b, 0))
            return b;
    }
    return NULL;
}

static int faction_has_hq(const smac_world *w, uint8_t fac)
{
    return faction_hq(w, fac) != NULL;
}

static int faction_has_colony(const smac_world *w, uint8_t fac)
{
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->faction_id == fac && u->proto_id < w->proto_count &&
            w->protos[u->proto_id].plan == 8) return 1;
    }
    return 0;
}

static int64_t faction_pop(const smac_world *w, uint8_t fac)
{
    int64_t pop = 0;
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && w->bases[i].faction_id == fac)
            pop += w->bases[i].pop_size;
    return pop;
}

static unsigned mask_popcount(uint8_t mask)
{
    unsigned count = 0;
    for (; mask; mask &= (uint8_t)(mask - 1u)) ++count;
    return count;
}

static int is_winning_victory(uint8_t type)
{
    return (type >= SMAC_VICTORY_CONQUEST && type <= SMAC_VICTORY_TIME) ||
           type == SMAC_VICTORY_PROGENITOR || type == SMAC_VICTORY_SCENARIO;
}

static uint8_t coop_winners_mask(const smac_world *w, uint8_t primary)
{
    if (smac_sim_faction_is_alien(w, primary)) return (uint8_t)(1u << primary);
    uint8_t mask = (uint8_t)(1u << primary);
    if (w->game_rules & SMAC_RULE_VICTORY_COOPERATIVE) {
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
            if (f != primary && !smac_sim_faction_is_alien(w, f) &&
                live_fac(w, f) && !is_surrendered_to_any(w, f) &&
                smac_sim_is_pact(w, primary, f)) mask |= (uint8_t)(1u << f);
    }
    return mask;
}

static void cleanup_dead_council_and_corner(smac_world *w, uint8_t fac)
{
    if (w->council_supreme_leader == fac) {
        w->council_supreme_leader = 0;
        w->council_defied_mask = 0;
    } else {
        w->council_defied_mask &= (uint8_t)~(1u << fac);
    }
    if (w->corner_market_faction == fac) {
        w->corner_market_faction = 0;
        w->corner_market_turn = 0;
    }
    for (uint8_t o = 0; o < SMAC_SIM_MAX_FACTIONS; ++o) {
        w->factions[fac].loan_turns[o] = 0;
        w->factions[o].loan_turns[fac] = 0;
        w->factions[fac].loan_payment[o] = 0;
        w->factions[o].loan_payment[fac] = 0;
    }
    if (w->council.governor_faction == fac) w->council.governor_faction = 0;
    smac_sim_prune_council_faction(w, fac);
}

static void record_victory(smac_world *w, smac_victory_type type, uint8_t fac, uint8_t mask)
{
    w->victory_type = (uint8_t)type;
    w->victory_faction = fac;
    w->victory_turn = w->turn;
    w->victory_winners_mask = mask;
    w->council_supreme_leader = 0;
    w->council_defied_mask = 0;
}

int smac_sim_world_has_project(const smac_world *w, const char *name_substr)
{
    if (!w || !w->rules || !w->rules->facilities || !name_substr) return 0;
    for (uint16_t fid = 0; fid < 128 && fid < w->rules->facility_count; ++fid) {
        if (!w->rules->facilities[fid].is_project ||
            !ascii_contains(w->rules->facilities[fid].name, name_substr)) continue;
        for (size_t i = 0; i < w->base_count; ++i)
            if (w->bases[i].alive && smac_sim_base_has_facility(&w->bases[i], fid)) return 1;
    }
    return 0;
}

int smac_sim_is_transcendent_thought(const smac_world *w, int32_t tech_idx)
{
    return w && w->rules && w->rules->techs && tech_idx >= 0 && tech_idx < 128 &&
           (size_t)tech_idx < w->rules->tech_count &&
           smac_txt_ieq(w->rules->techs[tech_idx].id, "TranT");
}

int smac_world_set_game_rules(smac_world *w, uint32_t game_rules)
{
    if (!w || (game_rules & ~(uint32_t)SMAC_RULE_VALID_MASK)) return -1;
    w->game_rules = game_rules;
    if (!(game_rules & SMAC_RULE_VICTORY_DIPLOMATIC)) {
        w->council_supreme_leader = 0;
        w->council_defied_mask = 0;
    }
    return 0;
}

int smac_world_faction_alive(const smac_world *w, uint8_t faction_id)
{
    return live_fac(w, faction_id) &&
           (faction_has_base(w, faction_id) || faction_has_colony(w, faction_id));
}

int32_t smac_world_faction_objectives(const smac_world *w, uint8_t faction_id)
{
    if (!live_fac(w, faction_id)) return 0;
    int32_t count = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == faction_id &&
            (b->state_flags & SMAC_BASE_FLAG_OBJECTIVE)) ++count;
    }
    return count;
}

int32_t smac_world_mandatory_retirement_year(const smac_world *w)
{
    if (!w) return 0;
    if (w->scenario.active && w->scenario.end_year > 0u)
        return w->scenario.end_year > (uint32_t)INT32_MAX
             ? INT32_MAX : (int32_t)w->scenario.end_year;
    int human_diff = -1;
    int diff = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!live_fac(w, f)) continue;
        int difficulty = w->factions[f].difficulty;
        if (difficulty > diff) diff = difficulty;
        if (w->factions[f].is_human && difficulty > human_diff) human_diff = difficulty;
    }
    if (human_diff >= 0) diff = human_diff;
    return diff <= 2 ? smac_sim_rule_i32(w->rules, 67, 0, 2600)
                     : smac_sim_rule_i32(w->rules, 68, 0, 2500);
}

int32_t smac_world_retirement_warning_years(const smac_world *w)
{
    if (!w || w->victory_type != SMAC_VICTORY_NONE || w->game_continued) return 0;
    int32_t end = smac_world_mandatory_retirement_year(w);
    int64_t remaining = end - (int64_t)w->year;
    return end > 0 && remaining > 0 && remaining <= 20 ? (int32_t)remaining : 0;
}

int32_t smac_world_corner_market_cost(const smac_world *w, uint8_t fac)
{
    if (!live_fac(w, fac)) return -1;
    const smac_rules *r = w->rules;
    int64_t sum = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        uint8_t def = b->faction_id;
        if (!b->alive || def == fac || def >= SMAC_SIM_MAX_FACTIONS ||
            is_surrendered_to(w, def, fac) ||
            ((w->game_rules & SMAC_RULE_VICTORY_COOPERATIVE) &&
             !smac_sim_faction_is_alien(w, fac) && !smac_sim_faction_is_alien(w, def) &&
             smac_sim_is_pact(w, fac, def))) continue;

        int fac_n = 0;
        int proj_n = 0;
        if (r && r->facilities) {
            for (uint16_t fid = 0; fid < 128 && fid < r->facility_count; ++fid) {
                if (!smac_sim_base_has_facility(b, fid)) continue;
                if (r->facilities[fid].is_project) ++proj_n;
                else ++fac_n;
            }
        }
        int32_t def_ec = w->factions[def].energy_credits;
        def_ec = def_ec > 0 ? def_ec / 4 : 0;
        const smac_sim_base *hq = faction_hq(w, def);
        int32_t dist = hq ? smac_sim_distance(w, b->x, b->y, hq->x, hq->y) : 16;
        int64_t raw = ((int64_t)b->pop_size * 100 + fac_n * 50 + proj_n * 200 + def_ec)
                      * 16 / ((int64_t)dist + 2);
        if (b->state_flags & SMAC_BASE_FLAG_RIOT) raw /= 2;
        sum += raw < 1 ? 1 : raw;
        if (sum >= INT32_MAX) return INT32_MAX;
    }
    return sum < 1000 ? 1000 : clamp_i32(sum);
}

int32_t smac_world_subspace_generator_count(const smac_world *w, uint8_t faction_id)
{
    if (!live_fac(w, faction_id) || !smac_sim_faction_is_alien(w, faction_id)) return 0;
    int32_t min_pop = smac_sim_rule_i32(w->rules, 70, 0, 10);
    if (min_pop < 1) min_pop = 1;
    int32_t count = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->faction_id == faction_id && (int32_t)b->pop_size >= min_pop &&
            smac_sim_base_has_facility_named(w, b, "Subspace Generator"))
            ++count;
    }
    return count;
}

uint8_t smac_world_leader_captor(const smac_world *w, uint8_t faction_id)
{
    if (!w || !faction_id || faction_id >= SMAC_SIM_MAX_FACTIONS ||
        !w->factions[faction_id].active || !w->factions[faction_id].eliminated)
        return 0;
    return w->factions[faction_id].captured_by;
}

int smac_world_can_corner_market(const smac_world *w, uint8_t fac)
{
    if (!live_fac(w, fac) || w->victory_type || w->game_continued ||
        smac_sim_faction_is_alien(w, fac) ||
        !(w->game_rules & SMAC_RULE_VICTORY_ECONOMIC) ||
        w->corner_market_faction || !faction_has_hq(w, fac)) return 0;
    int32_t eco_tech = smac_sim_rule_tech_idx(w->rules, 58);
    return eco_tech < 0 || smac_sim_faction_has_tech(w, fac, (int16_t)eco_tech);
}

int smac_world_corner_market(smac_world *w)
{
    if (!w) return -1;
    uint8_t fac = w->active_faction;
    if (!smac_world_can_corner_market(w, fac)) return -1;
    int32_t cost = smac_world_corner_market_cost(w, fac);
    if (w->factions[fac].energy_credits < cost) return -1;
    int32_t turns = smac_sim_rule_i32(w->rules, 48, 0, 20);
    if ((uint64_t)w->turn + (uint64_t)(turns < 1 ? 1 : turns) > UINT32_MAX) return -1;
    w->factions[fac].energy_credits -= cost;
    w->corner_market_faction = fac;
    w->corner_market_turn = w->turn + (uint32_t)(turns < 1 ? 1 : turns);
    return 0;
}

void smac_sim_check_corner_foil(smac_world *w)
{
    if (!w || !w->corner_market_faction) return;
    uint8_t fac = w->corner_market_faction;
    if (!live_fac(w, fac) || !faction_has_hq(w, fac)) {
        w->corner_market_faction = 0;
        w->corner_market_turn = 0;
    }
}

void smac_sim_repair_active_faction(smac_world *w)
{
    if (!w || live_fac(w, w->active_faction)) return;
    uint8_t cur = w->active_faction < SMAC_SIM_MAX_FACTIONS
        ? w->active_faction : SMAC_SIM_MAX_FACTIONS - 1;
    for (unsigned i = 0; i < SMAC_SIM_MAX_FACTIONS - 1; ++i) {
        cur = cur % (SMAC_SIM_MAX_FACTIONS - 1) + 1;
        if (!live_fac(w, cur)) continue;
        w->active_faction = cur;
        break;
    }
    smac_sim_sync_active_seat(w);
}

void smac_sim_check_eliminations_by(smac_world *w, uint8_t killer_faction)
{
    if (!w || !w->turn) return;
    uint8_t dead_mask = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!live_fac(w, f) || faction_has_base(w, f) || faction_has_colony(w, f)) continue;
        w->factions[f].eliminated = 1;
        dead_mask |= (uint8_t)(1u << f);
    }
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!(dead_mask & (1u << f))) continue;
        if (killer_faction > 0 && killer_faction != f &&
            killer_faction < SMAC_SIM_MAX_FACTIONS && live_fac(w, killer_faction) &&
            !(dead_mask & (1u << killer_faction)))
            w->factions[f].captured_by = killer_faction;
        else
            w->factions[f].captured_by = 0;
        for (size_t i = 0; i < w->unit_count; ++i)
            if (w->units[i].alive && w->units[i].faction_id == f)
                smac_sim_kill_unit(w, &w->units[i]);
    }
    for (uint8_t k = 1; k < SMAC_SIM_MAX_FACTIONS; ++k)
        if (w->factions[k].eliminated && w->factions[k].captured_by &&
            (dead_mask & (1u << w->factions[k].captured_by)))
            w->factions[k].captured_by = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (dead_mask & (1u << f)) cleanup_dead_council_and_corner(w, f);
    smac_sim_prune_stale_offers(w);
    smac_sim_check_corner_foil(w);
    (void)smac_world_check_victory(w);
    smac_sim_repair_active_faction(w);
}

void smac_sim_check_eliminations(smac_world *w)
{
    smac_sim_check_eliminations_by(w, 0);
}

void smac_sim_on_project_completed(smac_world *w, uint8_t fac, uint16_t fac_id)
{
    if (!live_fac(w, fac) || w->victory_type || w->game_continued ||
        !(w->game_rules & SMAC_RULE_VICTORY_TRANSCENDENCE) ||
        !w->rules || !w->rules->facilities || fac_id >= 128 ||
        fac_id >= w->rules->facility_count) return;
    if (w->rules->facilities[fac_id].is_project &&
        ascii_contains(w->rules->facilities[fac_id].name, "Ascent to Transcendence"))
        record_victory(w, SMAC_VICTORY_TRANSCENDENCE, fac, coop_winners_mask(w, fac));
}

void smac_sim_on_diplomatic_victory(smac_world *w, uint8_t winner)
{
    if (live_fac(w, winner) && !smac_sim_faction_is_alien(w, winner) &&
        !w->victory_type && !w->game_continued &&
        (w->game_rules & SMAC_RULE_VICTORY_DIPLOMATIC) && !any_alien_alive(w))
        record_victory(w, SMAC_VICTORY_DIPLOMATIC, winner, coop_winners_mask(w, winner));
}

int smac_world_check_victory(smac_world *w)
{
    if (!w || w->game_continued) return 0;
    if (w->victory_type) return 1;

    unsigned active_total = 0;
    uint8_t first_human = 0;
    int live_human = 0;
    uint8_t independent = 0;
    uint8_t primary = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        if (!w->factions[f].active) continue;
        ++active_total;
        if (w->factions[f].is_human) {
            if (!first_human) first_human = f;
            if (live_fac(w, f)) live_human = 1;
        }
        if (live_fac(w, f) && !is_surrendered_to_any(w, f)) {
            if (!primary) primary = f;
            independent |= (uint8_t)(1u << f);
        }
    }
    if (first_human && !live_human) {
        record_victory(w, SMAC_VICTORY_DEFEAT, 0, 0);
        return 1;
    }
    uint8_t leader = w->council_supreme_leader;
    if (leader) {
        if (!live_fac(w, leader) || is_surrendered_to_any(w, leader) ||
            !(w->game_rules & SMAC_RULE_VICTORY_DIPLOMATIC) || any_alien_alive(w)) {
            w->council_supreme_leader = 0;
            w->council_defied_mask = 0;
        } else {
            for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
                if ((w->council_defied_mask & (1u << f)) &&
                    (!live_fac(w, f) || is_surrendered_to_any(w, f)))
                    w->council_defied_mask &= (uint8_t)~(1u << f);
            if (!w->council_defied_mask) {
                w->council_supreme_leader = 0;
                record_victory(w, SMAC_VICTORY_DIPLOMATIC, leader, coop_winners_mask(w, leader));
                return 1;
            }
        }
    }
    if (w->game_rules & SMAC_RULE_VICTORY_TRANSCENDENCE) {
        int32_t need = smac_sim_rule_i32(w->rules, 71, 0, 6);
        if (need < 1) need = 1;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (live_fac(w, f) && smac_sim_faction_is_alien(w, f) &&
                !is_surrendered_to_any(w, f) &&
                smac_world_subspace_generator_count(w, f) >= need) {
                record_victory(w, SMAC_VICTORY_PROGENITOR, f, (uint8_t)(1u << f));
                return 1;
            }
        }
    }
    if (w->scenario.active && w->scenario.objective_instant_count > 0 &&
        w->scenario.objective_instant_count < SMAC_SCENARIO_OBJ_DISABLED) {
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (live_fac(w, f) &&
                smac_world_faction_objectives(w, f) >= w->scenario.objective_instant_count) {
                record_victory(w, SMAC_VICTORY_SCENARIO, f, coop_winners_mask(w, f));
                return 1;
            }
        }
    }
    if (active_total < 2 || !primary || !(w->game_rules & SMAC_RULE_VICTORY_CONQUEST))
        return 0;

    unsigned count = mask_popcount(independent);
    if (count == 1) {
        record_victory(w, SMAC_VICTORY_CONQUEST, primary, independent);
        return 1;
    }
    if (count > 3 || !(w->game_rules & SMAC_RULE_VICTORY_COOPERATIVE)) return 0;
    int64_t best_pop = -1;
    for (uint8_t a = 1; a < SMAC_SIM_MAX_FACTIONS; ++a) {
        if (!(independent & (1u << a))) continue;
        if (smac_sim_faction_is_alien(w, a)) return 0;
        for (uint8_t b = a + 1; b < SMAC_SIM_MAX_FACTIONS; ++b)
            if ((independent & (1u << b)) && !smac_sim_is_pact(w, a, b)) return 0;
        int64_t pop = faction_pop(w, a);
        if (pop > best_pop) {
            primary = a;
            best_pop = pop;
        }
    }
    record_victory(w, SMAC_VICTORY_CONQUEST, primary, independent);
    return 1;
}

void smac_sim_advance_victory_round(smac_world *w)
{
    if (!w) return;
    smac_sim_check_corner_foil(w);
    uint8_t fac = w->corner_market_faction;
    if (fac && w->turn >= w->corner_market_turn) {
        w->corner_market_faction = 0;
        w->corner_market_turn = 0;
        if (!w->victory_type && !w->game_continued &&
            (w->game_rules & SMAC_RULE_VICTORY_ECONOMIC))
            record_victory(w, SMAC_VICTORY_ECONOMIC, fac, coop_winners_mask(w, fac));
    }
    int check_eliminations = w->game_rules != 0 || w->base_count > 0;
    for (uint8_t f = 1; !check_eliminations && f < SMAC_SIM_MAX_FACTIONS; ++f)
        check_eliminations = live_fac(w, f) && faction_has_colony(w, f);
    if (check_eliminations) smac_sim_check_eliminations(w);
    if (w->victory_type || w->game_continued ||
        (int64_t)w->year < smac_world_mandatory_retirement_year(w)) return;

    if (w->scenario.active && w->scenario.objective_victory_count >= 0 &&
        w->scenario.objective_victory_count < SMAC_SCENARIO_OBJ_DISABLED) {
        uint8_t objective_winner = 0;
        int32_t best_objectives = -1;
        int32_t best_score = INT32_MIN;
        int64_t total_objectives = 0;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (!live_fac(w, f)) continue;
            int32_t objs = smac_world_faction_objectives(w, f);
            total_objectives += objs;
            if (objs < w->scenario.objective_victory_count) continue;
            smac_score_report score;
            if (smac_world_compute_score(w, f, &score) != 0) continue;
            if (!objective_winner || objs > best_objectives ||
                (objs == best_objectives && score.total_score > best_score)) {
                objective_winner = f;
                best_objectives = objs;
                best_score = score.total_score;
            }
        }
        if (w->scenario.objective_victory_count > 0 || total_objectives > 0) {
            if (objective_winner)
                record_victory(w, SMAC_VICTORY_SCENARIO, objective_winner,
                               coop_winners_mask(w, objective_winner));
            else
                record_victory(w, SMAC_VICTORY_DEFEAT, 0, 0);
            return;
        }
    }

    uint8_t winner = 0;
    int32_t best = INT32_MIN;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
        smac_score_report score;
        if (!live_fac(w, f) || smac_world_compute_score(w, f, &score) != 0) continue;
        if (!winner || score.total_score > best) {
            winner = f;
            best = score.total_score;
        }
    }
    if (winner) record_victory(w, SMAC_VICTORY_TIME, winner, (uint8_t)(1u << winner));
}

int smac_world_retire(smac_world *w, uint8_t faction_id)
{
    if (!live_fac(w, faction_id) || !w->factions[faction_id].is_human ||
        w->active_faction != faction_id || (w->victory_type && !w->game_continued)) return -1;

    unsigned humans = 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (live_fac(w, f) && w->factions[f].is_human) ++humans;
    if (humans < 2) {
        record_victory(w, SMAC_VICTORY_RETIREMENT, faction_id, 0);
        w->game_continued = 0;
        return 0;
    }
    w->factions[faction_id].is_human = 0;
    w->factions[faction_id].hotseat_seat = 0;
    smac_sim_sync_active_seat(w);
    return 0;
}

int smac_world_is_cooperative_victory(const smac_world *w)
{
    return w && w->victory_type != SMAC_VICTORY_NONE &&
           (mask_popcount(w->victory_winners_mask) >= 2 ||
            w->victory_type == SMAC_VICTORY_COOPERATIVE);
}

int smac_world_can_continue(const smac_world *w)
{
    if (!w || !is_winning_victory(w->victory_type) || w->game_continued) return 0;
    for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f)
        if (live_fac(w, f)) return 1;
    return 0;
}

int smac_world_continue_after_victory(smac_world *w)
{
    if (!smac_world_can_continue(w)) return -1;
    w->game_continued = 1;
    smac_sim_repair_active_faction(w);
    smac_sim_sync_active_seat(w);
    return 0;
}

int smac_world_compute_score(const smac_world *w, uint8_t fac, smac_score_report *out)
{
    if (!w || !out || !fac || fac >= SMAC_SIM_MAX_FACTIONS || !w->factions[fac].active)
        return -1;
    const smac_sim_faction *f = &w->factions[fac];
    unsigned winners = mask_popcount(w->victory_winners_mask);
    smac_score_report score = {
        .faction_id = fac,
        .difficulty = f->difficulty,
        .victory_type = w->victory_type,
        .is_winner = is_winning_victory(w->victory_type) &&
                     (w->victory_faction == fac || (w->victory_winners_mask & (1u << fac)) != 0),
        .is_cooperative = smac_world_is_cooperative_victory(w),
        .iron_man = (w->game_rules & SMAC_RULE_IRON_MAN) != 0
    };

    int64_t own = faction_pop(w, fac);
    int64_t pact = 0;
    int64_t other = 0;
    int64_t surrendered = 0;
    int diplomatic_or_economic = w->victory_type == SMAC_VICTORY_DIPLOMATIC ||
                                 w->victory_type == SMAC_VICTORY_ECONOMIC;
    for (uint8_t def = 1; def < SMAC_SIM_MAX_FACTIONS; ++def) {
        if (def == fac) continue;
        if (w->factions[def].diplo_flags[fac] & SMAC_DIPLO_SURRENDERED) {
            surrendered += faction_pop(w, def);
        } else if (score.is_winner && diplomatic_or_economic && live_fac(w, def)) {
            int64_t pop = faction_pop(w, def);
            if (smac_sim_is_pact(w, fac, def)) pact += pop;
            else other += pop;
        }
    }
    score.own_citizens = clamp_i32(own);
    score.pact_citizens = clamp_i32(pact);
    score.other_citizens = clamp_i32(other / 2);
    score.surrendered_citizens = clamp_i32(surrendered);

    const smac_rules *r = w->rules;
    int64_t commerce = 0;
    int64_t projects = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->faction_id != fac) continue;
        commerce += smac_sim_base_commerce(w, i);
        if (r && r->facilities)
            for (uint16_t fid = 0; fid < 128 && fid < r->facility_count; ++fid)
                if (r->facilities[fid].is_project && smac_sim_base_has_facility(b, fid))
                    ++projects;
    }
    score.commerce_points = clamp_i32(commerce);
    score.tech_points = clamp_i32(f->tech_count);
    score.transcendent_points = 10 * (int32_t)f->transcendent_thoughts;
    score.project_points = clamp_i32(25 * projects);

    int64_t bonus = 0;
    if (score.is_winner) {
        int64_t pool = 0;
        switch (w->victory_type) {
        case SMAC_VICTORY_PROGENITOR:
        case SMAC_VICTORY_TRANSCENDENCE: pool = 2000; break;
        case SMAC_VICTORY_DIPLOMATIC:
        case SMAC_VICTORY_ECONOMIC: pool = 1200; break;
        case SMAC_VICTORY_CONQUEST:
        case SMAC_VICTORY_COOPERATIVE: pool = 1000; break;
        case SMAC_VICTORY_SCENARIO: pool = 1000; break;
        default: break;
        }
        pool -= 2 * (int64_t)(w->victory_turn ? w->victory_turn : w->turn);
        if (pool < 0) pool = 0;
        if (winners <= 1) {
            bonus = pool;
        } else if (diplomatic_or_economic) {
            if (w->victory_faction == fac) bonus = pool;
            else if (smac_sim_is_pact(w, w->victory_faction, fac)) bonus = pool / 2;
        } else {
            int64_t sum_pop = 0;
            for (uint8_t winner = 1; winner < SMAC_SIM_MAX_FACTIONS; ++winner)
                if (w->victory_winners_mask & (1u << winner)) sum_pop += faction_pop(w, winner);
            bonus = sum_pop > 0 ? pool * own / sum_pop : pool / winners;
        }
    }
    score.victory_bonus = (int32_t)bonus;
    int64_t total = own + score.pact_citizens + score.other_citizens + surrendered +
                    commerce + f->tech_count + score.transcendent_points +
                    25 * projects + bonus;
    if (score.iron_man) {
        score.iron_man_bonus = clamp_i32(total);
        total *= 2;
    }
    score.total_score = clamp_i32(total);
    score.rating_percent = clamp_i32((int64_t)score.total_score * (25 * (f->difficulty + 2)) / 1000);
    *out = score;
    return 0;
}
