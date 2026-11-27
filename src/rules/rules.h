/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_RULES_H
#define SMAC_RULES_H

#include <stddef.h>
#include <stdint.h>

#include "vfs/vfs.h"

const char *smac_rules_component(void);

enum {
    SMAC_RULES_MAX_NAME = 64,
    SMAC_RULES_MAX_ID = 24,
    SMAC_RULES_MAX_DESC = 96,
    SMAC_RULES_MAX_RULES = 96,
    SMAC_RULES_MAX_WORLD_SIZES = 16,
    SMAC_RULES_MAX_TECHS = 128,
    SMAC_RULES_MAX_CHASSIS = 16,
    SMAC_RULES_MAX_REACTORS = 8,
    SMAC_RULES_MAX_WEAPONS = 48,
    SMAC_RULES_MAX_DEFENSES = 32,
    SMAC_RULES_MAX_ABILITIES = 32,
    SMAC_RULES_MAX_UNITS = 64,
    SMAC_RULES_MAX_FACILITIES = 192,
    SMAC_RULES_BASE_FACILITY_SLOTS = 38,
    SMAC_RULES_BASE_PROJECT_SLOTS = 33,
    SMAC_RULES_EXP_FACILITY_SLOTS = 69,
    SMAC_RULES_EXP_PROJECT_SLOTS = 64,
    SMAC_RULES_MAX_FACTIONS = 24,
    SMAC_RULES_MAX_MODS = 16,
    SMAC_RULES_FACTION_SECTION_LINES = 23,
    SMAC_PREQ_NONE = -1,
    SMAC_PREQ_DISABLE = -2
};

typedef struct smac_rule_row {
    uint8_t col_count;
    uint8_t is_num[5];
    int32_t values[5];
    char raw[5][SMAC_RULES_MAX_ID];
} smac_rule_row;

typedef struct smac_world_size {
    char name[SMAC_RULES_MAX_NAME];
    int32_t width;
    int32_t height;
} smac_world_size;

typedef struct smac_tech {
    char name[SMAC_RULES_MAX_NAME];
    char id[SMAC_RULES_MAX_ID];
    int32_t ai[4];
    char preq1_id[SMAC_RULES_MAX_ID];
    char preq2_id[SMAC_RULES_MAX_ID];
    int32_t preq1_idx;
    int32_t preq2_idx;
    uint32_t flags;
} smac_tech;

typedef struct smac_chassis {
    char name[SMAC_RULES_MAX_NAME];
    int32_t speed;
    int32_t triad;
    int32_t range;
    int32_t missile;
    int32_t cargo;
    int32_t cost;
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
} smac_chassis;

typedef struct smac_reactor {
    char name[SMAC_RULES_MAX_NAME];
    char short_name[SMAC_RULES_MAX_ID];
    int32_t power;
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
} smac_reactor;

typedef struct smac_weapon {
    char name[SMAC_RULES_MAX_NAME];
    char short_name[SMAC_RULES_MAX_ID];
    int32_t offense;
    int32_t mode;
    int32_t cost;
    int32_t icon;
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
} smac_weapon;

typedef struct smac_defense {
    char name[SMAC_RULES_MAX_NAME];
    char short_name[SMAC_RULES_MAX_ID];
    int32_t defense;
    int32_t mode;
    int32_t cost;
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
} smac_defense;

typedef struct smac_ability {
    char name[SMAC_RULES_MAX_NAME];
    int32_t cost;
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
    char abbrev[SMAC_RULES_MAX_ID];
    uint32_t flags;
    char desc[SMAC_RULES_MAX_DESC];
} smac_ability;

typedef struct smac_unit_proto {
    char name[SMAC_RULES_MAX_NAME];
    char chassis_name[SMAC_RULES_MAX_NAME];
    char weapon_name[SMAC_RULES_MAX_NAME];
    char defense_name[SMAC_RULES_MAX_NAME];
    int32_t plan;
    int32_t cost;
    int32_t carry;
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
    int32_t icon;
    uint32_t ability_bits;
} smac_unit_proto;

typedef struct smac_facility {
    char name[SMAC_RULES_MAX_NAME];
    int32_t cost;
    int32_t maint;
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
    char free_tech_id[SMAC_RULES_MAX_ID];
    int32_t free_tech_idx;
    char desc[SMAC_RULES_MAX_DESC];
    int32_t is_project;
    int32_t ai[5];
} smac_facility;

typedef struct smac_faction_mod {
    char kind[SMAC_RULES_MAX_ID];
    char value[SMAC_RULES_MAX_ID];
} smac_faction_mod;

typedef struct smac_faction_pref {
    char category[SMAC_RULES_MAX_ID];
    char model[SMAC_RULES_MAX_ID];
    char emphasis[SMAC_RULES_MAX_ID];
} smac_faction_pref;

typedef struct smac_faction {
    char file_stem[SMAC_RULES_MAX_ID];
    char section_key[SMAC_RULES_MAX_ID];
    char formal_name[SMAC_RULES_MAX_NAME];
    char noun[SMAC_RULES_MAX_NAME];
    char plural_name[SMAC_RULES_MAX_NAME];
    char gender[8];
    int32_t is_plural;
    char leader_name[SMAC_RULES_MAX_NAME];
    char leader_gender[8];
    int32_t ai[5];
    smac_faction_mod mods[SMAC_RULES_MAX_MODS];
    size_t mod_count;
    smac_faction_pref favored;
    smac_faction_pref aversion;
    size_t base_name_count;
    size_t water_base_name_count;
} smac_faction;

typedef struct smac_rules {
    int is_expansion;

    /* Owned, heap-allocated tables. */
    smac_rule_row *rules;
    size_t rule_count;
    smac_world_size *world_sizes;
    size_t world_size_count;
    smac_tech *techs;
    size_t tech_count;
    smac_chassis *chassis;
    size_t chassis_count;
    smac_reactor *reactors;
    size_t reactor_count;
    smac_weapon *weapons;
    size_t weapon_count;
    smac_defense *defenses;
    size_t defense_count;
    smac_ability *abilities;
    size_t ability_count;
    smac_unit_proto *units;
    size_t unit_count;
    smac_facility *facilities;
    size_t facility_count;
    smac_faction *factions;
    size_t faction_count;
} smac_rules;

/**
 * `*out` must be zero-initialized (`{0}`) or a previously loaded `smac_rules`.
 * On success, frees any tables previously owned by `*out` before installing
 * the new rules. On error, leaves `*out` unchanged.
 */
int smac_rules_load(const smac_vfs *vfs, const char *rules_relpath, smac_rules *out);
int smac_rules_validate(const smac_rules *r);
int smac_rules_find_tech(const smac_rules *r, const char *id);
void smac_rules_free(smac_rules *r);

#endif
