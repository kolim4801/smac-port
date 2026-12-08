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
    SMAC_RULES_MAX_FACTIONS = 48,
    SMAC_RULES_MAX_MODS = 16,
    SMAC_RULES_FACTION_SECTION_LINES = 23,
    SMAC_RULES_TERRAIN_SLOTS = 20,
    SMAC_RULES_RESOURCE_SLOTS = 9,
    SMAC_RULES_WORLDBUILDER_ROWS = 27,
    SMAC_RULES_TIMECONTROL_SLOTS = 6,
    SMAC_RULES_CITIZEN_SLOTS = 10,
    SMAC_RULES_SPECIALIST_SLOTS = 7,
    SMAC_RULES_SOCIO_CATEGORIES = 4,
    SMAC_RULES_SOCIO_MODELS_PER_CAT = 4,
    SMAC_RULES_SOCIO_MODELS = 16,
    SMAC_RULES_SOCIO_EFFECTS = 11,
    SMAC_RULES_DIFF_LEVELS = 6,
    SMAC_RULES_DIFF_ADJECTIVES = 8,
    SMAC_RULES_DIFF_ROWS = 14,
    SMAC_RULES_MAX_NATURAL = 32,
    SMAC_RULES_MAX_PROPOSALS = 16,
    SMAC_RESOURCE_IGNORED = -1,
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
    char (*base_names)[SMAC_RULES_MAX_NAME];
    char (*water_base_names)[SMAC_RULES_MAX_NAME];
} smac_faction;

typedef struct smac_terrain_order {
    char name[SMAC_RULES_MAX_NAME];
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
    char sea_name[SMAC_RULES_MAX_NAME];
    char sea_preq_id[SMAC_RULES_MAX_ID];
    int32_t sea_preq_idx;
    int32_t turns;
    char order_str[SMAC_RULES_MAX_NAME];
    char letter[8];
    char shortcut[16];
} smac_terrain_order;

typedef struct smac_resource_info {
    char name[SMAC_RULES_MAX_NAME];
    int32_t nutrients;
    int32_t minerals;
    int32_t energy;
    int32_t unused;
} smac_resource_info;

typedef struct smac_worldbuilder {
    int32_t params[SMAC_RULES_WORLDBUILDER_ROWS];
    int32_t continent_ratios[5];
} smac_worldbuilder;

typedef struct smac_time_control {
    char name[SMAC_RULES_MAX_NAME];
    int32_t values[7];
} smac_time_control;

typedef struct smac_citizen {
    char singular[SMAC_RULES_MAX_NAME];
    char plural[SMAC_RULES_MAX_NAME];
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
    char obsolete_id[SMAC_RULES_MAX_ID];
    int32_t obsolete_idx;
    int32_t econ;
    int32_t psych;
    int32_t labs;
    uint32_t flags;
    int32_t is_specialist;
} smac_citizen;

typedef struct smac_socio_model {
    char name[SMAC_RULES_MAX_NAME];
    int32_t category_idx;
    int32_t slot_idx;
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
    int8_t deltas[SMAC_RULES_SOCIO_EFFECTS];
} smac_socio_model;

typedef struct smac_natural_landmark {
    char name[SMAC_RULES_MAX_NAME];
    char short_name[SMAC_RULES_MAX_ID];
} smac_natural_landmark;

typedef struct smac_proposal {
    char name[SMAC_RULES_MAX_NAME];
    char preq_id[SMAC_RULES_MAX_ID];
    int32_t preq_idx;
    char desc[SMAC_RULES_MAX_DESC];
} smac_proposal;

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
    size_t base_roster_count;
    smac_terrain_order *terrain;
    size_t terrain_count;
    smac_resource_info *resources;
    size_t resource_count;
    smac_worldbuilder worldbuilder;
    int has_worldbuilder;
    smac_time_control *time_controls;
    size_t time_control_count;
    smac_citizen *citizens;
    size_t citizen_count;
    smac_socio_model *socio_models;
    size_t socio_model_count;
    char diff_levels[SMAC_RULES_DIFF_LEVELS][SMAC_RULES_MAX_NAME];
    char diff_adjectives[SMAC_RULES_DIFF_ADJECTIVES][SMAC_RULES_MAX_NAME];
    smac_natural_landmark *natural_landmarks;
    size_t natural_landmark_count;
    smac_proposal *proposals;
    size_t proposal_count;
} smac_rules;

/**
 * `*out` must be zero-initialized (`{0}`) or a previously loaded `smac_rules`.
 * On success, frees any tables previously owned by `*out` before installing
 * the new rules. On error, leaves `*out` unchanged.
 */
int smac_rules_load(const smac_vfs *vfs, const char *rules_relpath, smac_rules *out);
int smac_rules_load_faction_roster(smac_rules *r, const smac_vfs *vfs);
int smac_rules_validate(const smac_rules *r);
int smac_rules_find_tech(const smac_rules *r, const char *id);
void smac_rules_free(smac_rules *r);
void smac_faction_free(smac_faction *fac);
int smac_faction_clone(const smac_faction *src, smac_faction *out);
int smac_faction_set_base_names(smac_faction *fac, const char *const *land_names,
                                size_t land_count, const char *const *water_names,
                                size_t water_count);
/* Faction outputs must be zero-initialized or own a previously initialized faction. */
int smac_faction_init_default(smac_faction *out, const char *file_stem,
                              const char *formal_name, const char *leader_name);
int smac_faction_validate(const smac_rules *r_opt, const smac_faction *fac);
/* The caller owns the returned NUL-terminated text. The length excludes the NUL. */
int smac_faction_serialize(const smac_faction *fac, char **out_text, size_t *out_len);
int smac_faction_parse_text(const char *file_stem, const char *section_key,
                            const uint8_t *data, size_t len, smac_faction *out);
int smac_rules_replace_faction(smac_rules *r, size_t idx, const smac_faction *fac);

#endif
