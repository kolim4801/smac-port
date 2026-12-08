/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rules/rules.h"

#include "fmt/txt.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char scratch[1024];
    const char *fields[1024];
} rules_csv;

typedef int (*parse_row_fn)(const smac_rules *, const char *, void *);

const char *smac_rules_component(void)
{
    return "rules";
}

void smac_faction_free(smac_faction *fac)
{
    if (!fac)
        return;

    free(fac->base_names);
    free(fac->water_base_names);
    memset(fac, 0, sizeof *fac);
}

void smac_rules_free(smac_rules *r)
{
    if (!r)
        return;

    free(r->rules);
    free(r->world_sizes);
    free(r->techs);
    free(r->chassis);
    free(r->reactors);
    free(r->weapons);
    free(r->defenses);
    free(r->abilities);
    free(r->units);
    free(r->facilities);
    if (r->factions) {
        for (size_t i = 0; i < r->faction_count; ++i)
            smac_faction_free(&r->factions[i]);
    }
    free(r->factions);
    free(r->terrain);
    free(r->resources);
    free(r->time_controls);
    free(r->citizens);
    free(r->socio_models);
    free(r->natural_landmarks);
    free(r->proposals);
    memset(r, 0, sizeof *r);
}

int smac_rules_find_tech(const smac_rules *r, const char *id)
{
    if (!r || !r->techs || r->tech_count > SMAC_RULES_MAX_TECHS ||
        !id || !*id)
        return -1;

    for (size_t i = 0; i < r->tech_count; ++i) {
        const char *tech_id = r->techs[i].id;
        if (memchr(tech_id, '\0', sizeof r->techs[i].id) &&
            smac_txt_ieq(tech_id, id))
            return (int)i;
    }
    return -1;
}

static int resolve_preq(const smac_rules *r, const char *id, int32_t *idx)
{
    if (smac_txt_ieq(id, "None"))
        *idx = SMAC_PREQ_NONE;
    else if (smac_txt_ieq(id, "Disable"))
        *idx = SMAC_PREQ_DISABLE;
    else {
        int tech = smac_rules_find_tech(r, id);
        if (tech < 0)
            return -1;
        *idx = tech;
    }
    return 0;
}

static size_t split_row(rules_csv *csv, const char *line)
{
    return smac_txt_split_csv(line, csv->scratch, sizeof csv->scratch,
                              csv->fields, sizeof csv->fields / sizeof csv->fields[0]);
}

static int copy_text(char *dest, size_t cap, const char *src)
{
    size_t len = strlen(src);
    if (len >= cap)
        return -1;
    memcpy(dest, src, len + 1);
    return 0;
}

#define COPY(dest, src) copy_text((dest), sizeof(dest), (src))

static int parse_preq(const smac_rules *r, const char *field, char *id,
                      size_t cap, int32_t *idx)
{
    return copy_text(id, cap, field) || resolve_preq(r, id, idx);
}

#define PREQ(row, field) \
    parse_preq(r, (field), (row)->preq_id, sizeof (row)->preq_id, &(row)->preq_idx)

static int parse_i32_strict(const char *field, int32_t *out)
{
    if (!field || strchr(field, ';') != NULL)
        return -1;
    return smac_txt_parse_i32(field, out);
}

static int parse_ints_strict(const char *const *fields, int32_t *values, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (parse_i32_strict(fields[i], &values[i]) != 0)
            return -1;
    }
    return 0;
}

static int copy_raw_field_range(const char *line, size_t first_field,
                                size_t last_field, int to_eol, char *dest, size_t cap)
{
    const char *p = line;
    for (size_t i = 0; i < first_field; ++i) {
        p = strchr(p, ',');
        if (!p)
            return -1;
        ++p;
    }

    const char *end;
    if (to_eol) {
        end = p + strlen(p);
    } else {
        if (last_field < first_field)
            return -1;

        const char *q = p;
        size_t remaining = last_field - first_field;
        for (;;) {
            q = strchr(q, ',');
            if (!q)
                return -1;
            if (!remaining)
                break;
            --remaining;
            ++q;
        }
        end = q;
    }

    while (p < end && (*p == ' ' || *p == '\t'))
        ++p;
    while (end > p && (end[-1] == ' ' || end[-1] == '\t'))
        --end;
    size_t len = (size_t)(end - p);
    if (!len || len >= cap)
        return -1;
    memcpy(dest, p, len);
    dest[len] = '\0';
    return 0;
}

static int valid_tech_id(const char *id, size_t cap)
{
    if (!id || !memchr(id, '\0', cap) || !id[0])
        return 0;

    char c = id[0];
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')))
        return 0;

    for (size_t k = 1; id[k]; ++k) {
        c = id[k];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '=' || c == '-'))
            return 0;
    }

    if (smac_txt_ieq(id, "None") || smac_txt_ieq(id, "Disable"))
        return 0;
    return 1;
}

static int strip_comment_after_commas(const char *line, size_t skip_commas,
                                      char *out, size_t cap)
{
    const char *p = line;
    for (size_t i = 0; i < skip_commas; ++i) {
        p = strchr(p, ',');
        if (!p)
            break;
        ++p;
    }
    const char *semi = p ? strchr(p, ';') : NULL;
    size_t len = semi ? (size_t)(semi - line) : strlen(line);
    if (len >= cap)
        return -1;
    memcpy(out, line, len);
    out[len] = '\0';
    return 0;
}

static size_t trim_trailing_empty(const char *const *f, size_t cols)
{
    return (cols > 0u && !f[cols - 1u][0]) ? (cols - 1u) : cols;
}

static int parse_tech(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_tech *tech = entry;
    (void)r;

    char clean[1024];
    if (strip_comment_after_commas(line, 8u, clean, sizeof clean))
        return -1;

    return split_row(&csv, clean) != 9 || !f[0][0] ||
           COPY(tech->name, f[0]) || COPY(tech->id, f[1]) ||
           !valid_tech_id(tech->id, sizeof tech->id) ||
           parse_ints_strict(f + 2, tech->ai, 4) ||
           COPY(tech->preq1_id, f[6]) || COPY(tech->preq2_id, f[7]) ||
           smac_txt_parse_bin_u32(f[8], &tech->flags);
}

static int unique_tech_ids(const smac_rules *r)
{
    for (size_t i = 0; i < r->tech_count; ++i) {
        const char *id = r->techs[i].id;
        if (!valid_tech_id(id, sizeof r->techs[i].id))
            return 0;
        for (size_t j = 0; j < i; ++j) {
            if (smac_txt_ieq(id, r->techs[j].id))
                return 0;
        }
    }
    return 1;
}

static int tech_cycle_dfs(const smac_rules *r, size_t idx, uint8_t *state)
{
    if (state[idx] == 1u)
        return 1;
    if (state[idx] == 2u)
        return 0;

    state[idx] = 1u;
    const smac_tech *tech = &r->techs[idx];
    const int32_t prereqs[] = {tech->preq1_idx, tech->preq2_idx};
    for (size_t i = 0; i < sizeof prereqs / sizeof prereqs[0]; ++i) {
        int32_t p = prereqs[i];
        if (p >= 0 &&
            ((size_t)p >= r->tech_count || tech_cycle_dfs(r, (size_t)p, state)))
            return 1;
    }
    state[idx] = 2u;
    return 0;
}

static int has_tech_cycle(const smac_rules *r)
{
    if (r->tech_count > SMAC_RULES_MAX_TECHS)
        return 1;

    uint8_t state[SMAC_RULES_MAX_TECHS] = {0};
    for (size_t i = 0; i < r->tech_count; ++i) {
        if (tech_cycle_dfs(r, i, state))
            return 1;
    }
    return 0;
}

static int resolve_techs(smac_rules *r)
{
    if (!unique_tech_ids(r))
        return -1;

    for (size_t i = 0; i < r->tech_count; ++i) {
        smac_tech *tech = &r->techs[i];
        if (resolve_preq(r, tech->preq1_id, &tech->preq1_idx) ||
            resolve_preq(r, tech->preq2_id, &tech->preq2_idx))
            return -1;
    }
    return has_tech_cycle(r) ? -1 : 0;
}

static int parse_rule(const smac_rules *r, const char *line, void *entry)
{
    char prefix[1024];
    char scratch[1024];
    const char *fields[16];
    smac_rule_row *row = entry;

    const char *semi = strchr(line, ';');
    size_t len = semi ? (size_t)(semi - line) : strlen(line);
    if (len >= sizeof prefix)
        return -1;
    memcpy(prefix, line, len);
    prefix[len] = '\0';

    size_t cols = smac_txt_split_csv(prefix, scratch, sizeof scratch, fields, 16);
    while (cols && !fields[cols - 1][0])
        --cols;
    if (!cols || cols > 5)
        return -1;

    row->col_count = (uint8_t)cols;
    if (smac_txt_parse_i32(fields[0], &row->values[0]) == 0) {
        row->is_num[0] = 1;
    } else {
        int32_t idx;
        if (copy_text(row->raw[0], sizeof row->raw[0], fields[0]) ||
            !row->raw[0][0] || resolve_preq(r, row->raw[0], &idx))
            return -1;
    }
    for (size_t i = 1u; i < cols; ++i) {
        if (smac_txt_parse_i32(fields[i], &row->values[i]) != 0)
            return -1;
        row->is_num[i] = 1;
    }
    return 0;
}

static int parse_world_size(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_world_size *row = entry;
    (void)r;

    char clean[1024];
    if (strip_comment_after_commas(line, 2u, clean, sizeof clean))
        return -1;

    size_t cols = split_row(&csv, clean);
    return !(cols == 3u || (cols == 4u && !f[3][0])) ||
           !f[0][0] || COPY(row->name, f[0]) ||
           parse_i32_strict(f[1], &row->width) || row->width <= 0 ||
           smac_txt_parse_i32(f[2], &row->height) || row->height <= 0;
}

static int parse_chassis(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_chassis *row = entry;

    return split_row(&csv, line) < 15 || !f[0][0] || COPY(row->name, f[0]) ||
           parse_i32_strict(f[8], &row->speed) ||
           parse_i32_strict(f[9], &row->triad) ||
           row->triad < 0 || row->triad > 2 ||
           parse_i32_strict(f[10], &row->range) ||
           parse_i32_strict(f[11], &row->missile) ||
           parse_i32_strict(f[12], &row->cargo) ||
           parse_i32_strict(f[13], &row->cost) || PREQ(row, f[14]);
}

static int parse_reactor(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_reactor *row = entry;

    return split_row(&csv, line) < 4 || !f[0][0] || !f[1][0] ||
           COPY(row->name, f[0]) || COPY(row->short_name, f[1]) ||
           parse_i32_strict(f[2], &row->power) || row->power <= 0 ||
           PREQ(row, f[3]);
}

static int parse_weapon(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_weapon *row = entry;

    return split_row(&csv, line) < 7 || !f[0][0] || !f[1][0] ||
           COPY(row->name, f[0]) || COPY(row->short_name, f[1]) ||
           parse_i32_strict(f[2], &row->offense) ||
           parse_i32_strict(f[3], &row->mode) ||
           parse_i32_strict(f[4], &row->cost) ||
           parse_i32_strict(f[5], &row->icon) || PREQ(row, f[6]);
}

static int parse_defense(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_defense *row = entry;

    return split_row(&csv, line) < 6 || !f[0][0] || !f[1][0] ||
           COPY(row->name, f[0]) || COPY(row->short_name, f[1]) ||
           parse_i32_strict(f[2], &row->defense) ||
           parse_i32_strict(f[3], &row->mode) ||
           row->mode < 0 || row->mode > 2 ||
           parse_i32_strict(f[4], &row->cost) || PREQ(row, f[5]);
}

static int parse_ability(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_ability *row = entry;
    size_t cols = split_row(&csv, line);
    size_t end_c = (cols > 6u && !f[cols - 1u][0]) ? cols - 1u : cols;

    if (end_c < 6u || !f[0][0] || COPY(row->name, f[0]) ||
        parse_i32_strict(f[1], &row->cost) || PREQ(row, f[2]) ||
        COPY(row->abbrev, f[3]) || strchr(f[4], ';') != NULL ||
        smac_txt_parse_bin_u32(f[4], &row->flags))
        return -1;
    return copy_raw_field_range(line, 5u, end_c - 1u, cols == end_c,
                                row->desc, sizeof row->desc);
}

static int unique_components(const smac_rules *r)
{
    if (r->chassis_count > SMAC_RULES_MAX_CHASSIS ||
        r->weapon_count > SMAC_RULES_MAX_WEAPONS ||
        r->defense_count > SMAC_RULES_MAX_DEFENSES)
        return 0;

    for (size_t i = 0; i < r->chassis_count; ++i) {
        const smac_chassis *row = &r->chassis[i];
        if (!row->name[0] || !memchr(row->name, '\0', sizeof row->name))
            return 0;
        for (size_t j = 0; j < i; ++j) {
            if (smac_txt_ieq(row->name, r->chassis[j].name))
                return 0;
        }
    }

    for (size_t i = 0; i < r->weapon_count; ++i) {
        const smac_weapon *row = &r->weapons[i];
        if (!row->name[0] || !row->short_name[0] ||
            !memchr(row->name, '\0', sizeof row->name) ||
            !memchr(row->short_name, '\0', sizeof row->short_name))
            return 0;
        for (size_t j = 0; j < i; ++j) {
            const smac_weapon *prev = &r->weapons[j];
            if (smac_txt_ieq(row->name, prev->name) ||
                smac_txt_ieq(row->name, prev->short_name) ||
                smac_txt_ieq(row->short_name, prev->name) ||
                smac_txt_ieq(row->short_name, prev->short_name))
                return 0;
        }
    }

    for (size_t i = 0; i < r->defense_count; ++i) {
        const smac_defense *row = &r->defenses[i];
        if (!row->name[0] || !row->short_name[0] ||
            !memchr(row->name, '\0', sizeof row->name) ||
            !memchr(row->short_name, '\0', sizeof row->short_name))
            return 0;
        for (size_t j = 0; j < i; ++j) {
            const smac_defense *prev = &r->defenses[j];
            if (smac_txt_ieq(row->name, prev->name) ||
                smac_txt_ieq(row->name, prev->short_name) ||
                smac_txt_ieq(row->short_name, prev->name) ||
                smac_txt_ieq(row->short_name, prev->short_name))
                return 0;
        }
    }
    return 1;
}

static int find_chassis(const smac_rules *r, const char *name)
{
    for (size_t i = 0; i < r->chassis_count; ++i) {
        const smac_chassis *row = &r->chassis[i];
        if (memchr(row->name, '\0', sizeof row->name) && smac_txt_ieq(row->name, name))
            return (int)i;
    }
    return -1;
}

static int find_weapon(const smac_rules *r, const char *name)
{
    for (size_t i = 0; i < r->weapon_count; ++i) {
        const smac_weapon *row = &r->weapons[i];
        if ((memchr(row->name, '\0', sizeof row->name) && smac_txt_ieq(row->name, name)) ||
            (memchr(row->short_name, '\0', sizeof row->short_name) &&
             smac_txt_ieq(row->short_name, name)))
            return (int)i;
    }
    return -1;
}

static int find_defense(const smac_rules *r, const char *name)
{
    for (size_t i = 0; i < r->defense_count; ++i) {
        const smac_defense *row = &r->defenses[i];
        if ((memchr(row->name, '\0', sizeof row->name) && smac_txt_ieq(row->name, name)) ||
            (memchr(row->short_name, '\0', sizeof row->short_name) &&
             smac_txt_ieq(row->short_name, name)))
            return (int)i;
    }
    return -1;
}

static int parse_unit(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_unit_proto *row = entry;

    char clean[1024];
    if (strip_comment_after_commas(line, 9u, clean, sizeof clean))
        return -1;

    if (split_row(&csv, clean) < 10 || !f[0][0] || COPY(row->name, f[0]) ||
        COPY(row->chassis_name, f[1]) || COPY(row->weapon_name, f[2]) ||
        COPY(row->defense_name, f[3]) ||
        parse_i32_strict(f[4], &row->plan) ||
        parse_i32_strict(f[5], &row->cost) ||
        parse_i32_strict(f[6], &row->carry) || PREQ(row, f[7]) ||
        parse_i32_strict(f[8], &row->icon) ||
        strchr(f[9], ';') != NULL ||
        smac_txt_parse_bin_u32(f[9], &row->ability_bits) ||
        find_chassis(r, row->chassis_name) < 0 ||
        find_weapon(r, row->weapon_name) < 0 ||
        find_defense(r, row->defense_name) < 0)
        return -1;

    uint32_t valid_mask = (r->ability_count >= 32u) ? UINT32_MAX :
                          ((UINT32_C(1) << r->ability_count) - 1u);
    if ((row->ability_bits & ~valid_mask) != 0u)
        return -1;
    return 0;
}

static int parse_facility_head(const smac_rules *r, const char *const *f,
                               smac_facility *row)
{
    return !f[0][0] || COPY(row->name, f[0]) ||
           parse_i32_strict(f[1], &row->cost) ||
           parse_i32_strict(f[2], &row->maint) || PREQ(row, f[3]) ||
           parse_preq(r, f[4], row->free_tech_id, sizeof row->free_tech_id,
                      &row->free_tech_idx);
}

static int parse_regular_facility(const smac_rules *r, const char *line, smac_facility *row)
{
    rules_csv csv;
    const char **f = csv.fields;
    size_t cols = split_row(&csv, line);
    if (cols < 6u || parse_facility_head(r, f, row))
        return -1;

    row->is_project = 0;
    memset(row->ai, 0, sizeof row->ai);
    return copy_raw_field_range(line, 5u, 0u, 1, row->desc, sizeof row->desc);
}

static int parse_project_ai(const char *const *p, int32_t ai[5])
{
    return parse_ints_strict(p, ai, 4u) || smac_txt_parse_i32(p[4], &ai[4]);
}

static int parse_project_facility(const smac_rules *r, const char *line, smac_facility *row)
{
    rules_csv csv;
    const char **f = csv.fields;
    size_t cols = split_row(&csv, line);
    size_t eol_end = (cols > 11u && !f[cols - 1u][0]) ? cols - 1u : cols;
    size_t best_end = 0u;
    size_t matches = 0u;
    int32_t cand_ai[5], best_ai[5];
    int eol_matched = 0;

    if (eol_end >= 11u) {
        int has_comment_field = 0;
        for (size_t j = 5u; j < eol_end - 5u; ++j) {
            if (f[j][0] == ';') {
                has_comment_field = 1;
                break;
            }
        }
        if (!has_comment_field && parse_project_ai(f + eol_end - 5u, cand_ai) == 0) {
            eol_matched = 1;
            best_end = eol_end;
            memcpy(best_ai, cand_ai, sizeof cand_ai);
            matches = 1u;
        }
    }
    for (size_t k = 5u; k < cols; ++k) {
        if (strchr(f[k], ';') == NULL)
            continue;
        int starts_comment = (f[k][0] == ';');
        if (k >= 10u) {
            size_t cand = starts_comment ? k : (k + 1u);
            size_t trim = (cand > 11u && !f[cand - 1u][0]) ? cand - 1u : cand;
            if ((!eol_matched || trim != eol_end) && trim >= 11u &&
                parse_project_ai(f + trim - 5u, cand_ai) == 0) {
                if (!matches) {
                    best_end = trim;
                    memcpy(best_ai, cand_ai, sizeof cand_ai);
                }
                ++matches;
                break;
            }
        }
        if (starts_comment)
            break;
    }
    if (matches != 1u || parse_facility_head(r, f, row) != 0)
        return -1;

    memcpy(row->ai, best_ai, sizeof best_ai);
    row->is_project = 1;
    return copy_raw_field_range(line, 5u, best_end - 6u, 0,
                                row->desc, sizeof row->desc);
}

static int lookup_section(const smac_txt_doc *doc, const char *name, int required,
                          const smac_txt_section **out_sec)
{
    if (!out_sec)
        return -1;
    *out_sec = NULL;
    if (!doc || !name)
        return -1;

    const smac_txt_section *match = NULL;
    for (size_t i = 0; i < doc->section_count; ++i) {
        const smac_txt_section *sec = &doc->sections[i];
        if (smac_txt_ieq(sec->name, name)) {
            if (match)
                return -1;
            match = sec;
        }
    }
    if (required && !match)
        return -1;
    *out_sec = match;
    return 0;
}

static void *load_table(const smac_txt_doc *doc, const char *name,
                        size_t limit, int counted, size_t stride,
                        parse_row_fn parse, const smac_rules *r, size_t *count)
{
    const smac_txt_section *sec;
    size_t first = counted ? 1u : 0u;
    if (lookup_section(doc, name, 1, &sec) ||
        sec->line_count <= first || sec->line_count - first > limit)
        return NULL;

    size_t rows = sec->line_count - first;
    if (counted) {
        int32_t declared;
        if (smac_txt_parse_i32(sec->lines[0], &declared) ||
            declared <= 0 || (size_t)declared != rows)
            return NULL;
    }

    unsigned char *table = calloc(rows, stride);
    if (!table)
        return NULL;

    for (size_t i = 0; i < rows; ++i) {
        if (parse(r, sec->lines[first + i], table + i * stride)) {
            free(table);
            return NULL;
        }
    }
    *count = rows;
    return table;
}

static int parse_faction_header(smac_faction *row, const char *line)
{
    rules_csv csv;
    const char **f = csv.fields;
    size_t cols = split_row(&csv, line);
    if (cols && !f[cols - 1][0])
        --cols;

    return cols < 12 || !f[0][0] || !f[1][0] || !f[2][0] || !f[3][0] ||
           !f[5][0] || !f[6][0] ||
           COPY(row->formal_name, f[0]) ||
           COPY(row->noun, f[1]) || COPY(row->plural_name, f[2]) ||
           COPY(row->gender, f[3]) ||
           parse_i32_strict(f[4], &row->is_plural) ||
           COPY(row->leader_name, f[5]) || COPY(row->leader_gender, f[6]) ||
           parse_ints_strict(f + 7, row->ai, 4u) ||
           smac_txt_parse_i32(f[11], &row->ai[4]);
}

static int in_word_list(const char *s, const char *const *list, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (smac_txt_ieq(s, list[i]))
            return 1;
    }
    return 0;
}

static int valid_str(const char *s, size_t cap)
{
    return s != NULL && memchr(s, '\0', cap) != NULL && s[0] != '\0';
}

static int find_social_effect_idx(const char *s)
{
    static const char *const effects[SMAC_RULES_SOCIO_EFFECTS] = {
        "ECONOMY", "EFFIC", "SUPPORT", "TALENT", "MORALE", "POLICE",
        "GROWTH", "PLANET", "PROBE", "INDUSTRY", "RESEARCH",
    };

    for (size_t i = 0; i < SMAC_RULES_SOCIO_EFFECTS; ++i) {
        if (smac_txt_ieq(s, effects[i]))
            return (int)i;
    }
    return -1;
}

static int is_social_effect(const char *s)
{
    return find_social_effect_idx(s) >= 0;
}

static const char *const k_socio_categories[SMAC_RULES_SOCIO_CATEGORIES] = {
    "Politics", "Economics", "Values", "Future Society",
};

static int is_socio_model_in_category(const char *category, const char *model)
{
    static const char *const politics[] = {
        "FRONTIER", "POLICE STATE", "DEMOCRACY", "DEMOCRATIC",
        "FUNDAMENTALISM", "FUNDAMENTALIST",
    };
    static const char *const economics[] = {
        "SIMPLE", "FREE MARKET", "PLANNED", "GREEN",
    };
    static const char *const values[] = {
        "SURVIVAL", "POWER", "KNOWLEDGE", "WEALTH",
    };
    static const char *const future[] = {
        "NONE", "CYBERNETIC", "EUDAIMONIC", "THOUGHT CONTROL",
    };

    if (smac_txt_ieq(category, "POLITICS"))
        return in_word_list(model, politics, sizeof politics / sizeof politics[0]);
    if (smac_txt_ieq(category, "ECONOMICS"))
        return in_word_list(model, economics, sizeof economics / sizeof economics[0]);
    if (smac_txt_ieq(category, "VALUES"))
        return in_word_list(model, values, sizeof values / sizeof values[0]);
    if (smac_txt_ieq(category, "FUTURE SOCIETY"))
        return in_word_list(model, future, sizeof future / sizeof future[0]);
    return 0;
}

static int is_socio_model(const char *s)
{
    return is_socio_model_in_category("POLITICS", s) ||
           is_socio_model_in_category("ECONOMICS", s) ||
           is_socio_model_in_category("VALUES", s) ||
           is_socio_model_in_category("FUTURE SOCIETY", s);
}

static int valid_faction_pref(const smac_faction_pref *p, int allow_nil_emphasis)
{
    if (!valid_str(p->category, sizeof p->category) ||
        !valid_str(p->model, sizeof p->model) ||
        !valid_str(p->emphasis, sizeof p->emphasis))
        return 0;
    if (smac_txt_ieq(p->category, "nil") &&
        smac_txt_ieq(p->model, "nil") &&
        smac_txt_ieq(p->emphasis, "nil"))
        return 1;
    return is_socio_model_in_category(p->category, p->model) &&
           (is_social_effect(p->emphasis) ||
            (allow_nil_emphasis && smac_txt_ieq(p->emphasis, "nil")));
}

static int parse_faction_pref(smac_faction_pref *out, const char *line,
                              int allow_nil_emphasis)
{
    rules_csv csv;
    const char **f = csv.fields;
    size_t cols = split_row(&csv, line);
    if (cols == 4u && !f[3][0])
        --cols;
    if (cols != 3u || COPY(out->category, f[0]) ||
        COPY(out->model, f[1]) || COPY(out->emphasis, f[2]) ||
        !valid_faction_pref(out, allow_nil_emphasis))
        return -1;
    return 0;
}

static int valid_social_mod_value(const char *v)
{
    const char sign = v[0];
    size_t count = 1;

    if (sign != '+' && sign != '-')
        return 0;
    while (count < 4 && v[count] == sign)
        ++count;
    return is_social_effect(v + count);
}

static int is_int_faction_mod(const char *kind)
{
    static const char *const kinds[] = {
        "AQUATIC", "ALIEN", "COMMERCE", "DEFENSE", "DRONE", "ENERGY",
        "FANATIC", "FREEPROTO",
        "FUNGENERGY", "FUNGMINERALS", "FUNGNUTRIENT", "HURRY", "INTEREST",
        "MINDCONTROL", "NODRONE", "OFFENSE", "POPULATION", "PROBECOST",
        "PSI", "RESEARCH", "REVOLT", "SHARE", "SHARETECH", "TALENT",
        "TECHCOST", "TECHSHARE", "TECHSTEAL", "TERRAFORM", "VOTES",
        "WORMPOLICE",
    };

    return in_word_list(kind, kinds, sizeof kinds / sizeof kinds[0]);
}

static int valid_faction_mod(const smac_rules *r, const char *kind,
                             const char *value)
{
    int32_t v;

    if (smac_txt_ieq(kind, "TECH")) {
        if (r)
            return smac_rules_find_tech(r, value) >= 0 ||
                   (parse_i32_strict(value, &v) == 0 && v > 0);
        return valid_tech_id(value, strlen(value) + 1u) ||
               (parse_i32_strict(value, &v) == 0 && v > 0);
    }
    if (smac_txt_ieq(kind, "SOCIAL"))
        return valid_social_mod_value(value);
    if (smac_txt_ieq(kind, "IMMUNITY") || smac_txt_ieq(kind, "ROBUST"))
        return is_social_effect(value);
    if (smac_txt_ieq(kind, "IMPUNITY") || smac_txt_ieq(kind, "PENALTY"))
        return is_socio_model(value);
    if (smac_txt_ieq(kind, "FACILITY") || smac_txt_ieq(kind, "FREEFAC")) {
        if (parse_i32_strict(value, &v) != 0 || v < 1)
            return 0;
        if (r == NULL)
            return 1;
        size_t fac_slots = r->is_expansion ? SMAC_RULES_EXP_FACILITY_SLOTS
                                           : SMAC_RULES_BASE_FACILITY_SLOTS;
        return (size_t)v <= fac_slots && (size_t)v <= r->facility_count;
    }
    if (smac_txt_ieq(kind, "UNIT"))
        return parse_i32_strict(value, &v) == 0 && v >= 0 &&
               (r == NULL || (size_t)v < r->unit_count);
    if (smac_txt_ieq(kind, "FREEABIL"))
        return parse_i32_strict(value, &v) == 0 && v >= 0 &&
               (r == NULL || (size_t)v < r->ability_count);
    if (is_int_faction_mod(kind))
        return parse_i32_strict(value, &v) == 0;
    return 0;
}

static int parse_faction_mods(smac_faction *row, const char *line)
{
    rules_csv csv;
    const char **f = csv.fields;
    size_t cols = split_row(&csv, line);
    if (cols % 2 && !f[cols - 1][0])
        --cols;
    if (cols < 2 || cols > SMAC_RULES_MAX_MODS * 2 || cols % 2)
        return -1;

    row->mod_count = cols / 2;
    for (size_t i = 0; i < row->mod_count; ++i) {
        if (!f[2 * i][0] || !f[2 * i + 1][0] ||
            COPY(row->mods[i].kind, f[2 * i]) ||
            COPY(row->mods[i].value, f[2 * i + 1]) ||
            !valid_faction_mod(NULL, row->mods[i].kind, row->mods[i].value))
            return -1;
    }
    return 0;
}

static int read_doc(const smac_vfs *vfs, const char *path, uint8_t **buf,
                    smac_txt_doc *doc)
{
    size_t len = 0;
    if (smac_vfs_read_file(vfs, path, SMAC_TXT_MAX_FILE_BYTES, buf, &len))
        return -1;
    return smac_txt_parse(*buf, len, doc);
}

static const char faction_whitespace[] = " \t\r\n\v\f";

static size_t trim_base_name(const char **name)
{
    *name += strspn(*name, faction_whitespace);
    size_t len = strlen(*name);
    while (len && strchr(faction_whitespace, (*name)[len - 1]))
        --len;
    return len;
}

static int copy_base_list(const smac_txt_section *sec,
                          char (**out_names)[SMAC_RULES_MAX_NAME], size_t *out_count)
{
    if (!sec || !sec->line_count) {
        *out_names = NULL;
        *out_count = 0;
        return 0;
    }

    char (*names)[SMAC_RULES_MAX_NAME] = calloc(sec->line_count, sizeof *names);
    if (!names)
        return -1;

    for (size_t i = 0; i < sec->line_count; ++i) {
        const char *name = sec->lines[i];
        size_t len = trim_base_name(&name);
        if (len >= sizeof names[i])
            len = sizeof names[i] - 1;
        memcpy(names[i], name, len);
        names[i][len] = '\0';
    }

    *out_names = names;
    *out_count = sec->line_count;
    return 0;
}

static int parse_faction_doc(smac_faction *row, const smac_txt_doc *doc)
{
    const smac_txt_section *sec;
    const smac_txt_section *bases;
    const smac_txt_section *water;

    if (lookup_section(doc, row->section_key, 1, &sec) ||
        lookup_section(doc, "BASES", 1, &bases) ||
        lookup_section(doc, "WATERBASES", 0, &water) ||
        sec->line_count != SMAC_RULES_FACTION_SECTION_LINES || !bases->line_count ||
        parse_faction_header(row, sec->lines[0]) ||
        parse_faction_mods(row, sec->lines[1]))
        return -1;

    if (parse_faction_pref(&row->favored, sec->lines[2], 0) ||
        parse_faction_pref(&row->aversion, sec->lines[3], 1))
        return -1;

    /* Lines 4..5 are faction adjective and lieutenant CSV rows; 6..22 are text lines. */
    rules_csv text_csv;
    for (size_t i = 4u; i <= 5u; ++i) {
        if (split_row(&text_csv, sec->lines[i]) < 2u ||
            !text_csv.fields[0][0] || !text_csv.fields[1][0])
            return -1;
    }

    if (copy_base_list(bases, &row->base_names, &row->base_name_count))
        return -1;
    if (copy_base_list(water, &row->water_base_names, &row->water_base_name_count)) {
        free(row->base_names);
        row->base_names = NULL;
        row->base_name_count = 0;
        return -1;
    }
    return 0;
}

static int load_faction(const smac_vfs *vfs, const char *line, smac_faction *row)
{
    rules_csv csv;
    const char **f = csv.fields;
    char path[SMAC_RULES_MAX_ID + sizeof ".txt" - 1];
    uint8_t *buf = NULL;
    smac_txt_doc doc = {0};

    if (split_row(&csv, line) < 2 || !f[0][0] || !f[1][0] ||
        COPY(row->file_stem, f[0]) || COPY(row->section_key, f[1]))
        return -1;

    int len = snprintf(path, sizeof path, "%s.txt", row->file_stem);
    if (len < 0 || (size_t)len >= sizeof path)
        return -1;

    int result = read_doc(vfs, path, &buf, &doc);
    if (result == 0)
        result = parse_faction_doc(row, &doc);

    smac_txt_free(&doc);
    free(buf);
    return result;
}

static int load_factions(const smac_vfs *vfs, const smac_txt_doc *doc, smac_rules *r)
{
    const smac_txt_section *base;
    const smac_txt_section *extra;
    if (lookup_section(doc, "FACTIONS", 1, &base) ||
        lookup_section(doc, "NEWFACTIONS", 0, &extra))
        return -1;

    size_t extra_count = extra ? extra->line_count : 0u;
    if (!base->line_count || base->line_count > SMAC_RULES_MAX_FACTIONS ||
        extra_count > SMAC_RULES_MAX_FACTIONS - base->line_count)
        return -1;

    r->is_expansion = extra_count != 0;
    r->faction_count = base->line_count + extra_count;
    r->factions = calloc(r->faction_count, sizeof *r->factions);
    if (!r->factions)
        return -1;

    for (size_t i = 0; i < base->line_count; ++i) {
        if (load_faction(vfs, base->lines[i], &r->factions[i]))
            return -1;
    }
    for (size_t i = 0; i < extra_count; ++i) {
        if (load_faction(vfs, extra->lines[i], &r->factions[base->line_count + i]))
            return -1;
    }
    for (size_t i = 0; i < r->faction_count; ++i) {
        for (size_t j = 0; j < i; ++j) {
            if (smac_txt_ieq(r->factions[i].file_stem, r->factions[j].file_stem) ||
                smac_txt_ieq(r->factions[i].section_key, r->factions[j].section_key))
                return -1;
        }
    }
    return 0;
}

static int parse_terrain(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_terrain_order *row = entry;
    size_t cols = split_row(&csv, line);
    return cols < 8u || !f[0][0] || !f[2][0] || !f[5][0] ||
           !f[6][0] || !f[7][0] ||
           COPY(row->name, f[0]) || PREQ(row, f[1]) ||
           COPY(row->sea_name, f[2]) ||
           parse_preq(r, f[3], row->sea_preq_id, sizeof row->sea_preq_id,
                      &row->sea_preq_idx) ||
           parse_i32_strict(f[4], &row->turns) || row->turns < 0 ||
           COPY(row->order_str, f[5]) || COPY(row->letter, f[6]) ||
           COPY(row->shortcut, f[7]);
}

static int parse_resource_cell(const char *field, int32_t *value);

static int parse_resource_info(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_resource_info *row = entry;
    (void)r;

    return split_row(&csv, line) < 5u || !f[0][0] || COPY(row->name, f[0]) ||
           parse_resource_cell(f[1], &row->nutrients) ||
           parse_resource_cell(f[2], &row->minerals) ||
           parse_resource_cell(f[3], &row->energy) ||
           parse_resource_cell(f[4], &row->unused);
}

static int parse_resource_cell(const char *field, int32_t *value)
{
    if (strcmp(field, "*") == 0) {
        *value = SMAC_RESOURCE_IGNORED;
        return 0;
    }
    return parse_i32_strict(field, value) || *value < 0;
}

static int load_worldbuilder(const smac_txt_doc *doc, smac_rules *r)
{
    const smac_txt_section *sec;
    if (lookup_section(doc, "WORLDBUILDER", 1, &sec) ||
        sec->line_count != SMAC_RULES_WORLDBUILDER_ROWS)
        return -1;

    rules_csv csv;
    const char **f = csv.fields;
    char clean[1024];
    for (size_t i = 0; i < sec->line_count; ++i) {
        if (strip_comment_after_commas(sec->lines[i], 0u, clean, sizeof clean))
            return -1;
        size_t cols = trim_trailing_empty(f, split_row(&csv, clean));
        if (i == 25u) {
            if (cols != 5u ||
                parse_ints_strict(f, r->worldbuilder.continent_ratios, 5u))
                return -1;
            for (size_t k = 0; k < 5u; ++k) {
                if (r->worldbuilder.continent_ratios[k] < 0)
                    return -1;
            }
            r->worldbuilder.params[i] = r->worldbuilder.continent_ratios[0];
        } else if (cols != 1u ||
                   parse_i32_strict(f[0], &r->worldbuilder.params[i]) ||
                   r->worldbuilder.params[i] < 0) {
            return -1;
        }
    }
    r->has_worldbuilder = 1;
    return 0;
}

static int parse_time_control(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_time_control *row = entry;
    (void)r;

    size_t cols = trim_trailing_empty(f, split_row(&csv, line));
    if (cols != 8u || !f[0][0] || COPY(row->name, f[0]) ||
        parse_ints_strict(f + 1, row->values, 7u))
        return -1;
    for (size_t k = 0; k < 7u; ++k) {
        if (row->values[k] < 0)
            return -1;
    }
    return 0;
}

static int load_citizens(const smac_txt_doc *doc, smac_rules *r)
{
    const smac_txt_section *sec;
    if (lookup_section(doc, "CITIZENS", 1, &sec) ||
        sec->line_count != SMAC_RULES_CITIZEN_SLOTS)
        return -1;

    r->citizens = calloc(sec->line_count, sizeof *r->citizens);
    if (!r->citizens)
        return -1;

    rules_csv csv;
    const char **f = csv.fields;
    for (size_t i = 0; i < sec->line_count; ++i) {
        smac_citizen *row = &r->citizens[i];
        int specialist = i < SMAC_RULES_SPECIALIST_SLOTS;
        size_t cols = trim_trailing_empty(f, split_row(&csv, sec->lines[i]));
        if (cols != (specialist ? 8u : 2u) || !f[0][0] || !f[1][0] ||
            COPY(row->singular, f[0]) || COPY(row->plural, f[1]))
            return -1;

        if (specialist) {
            if (PREQ(row, f[2]) ||
                parse_preq(r, f[3], row->obsolete_id, sizeof row->obsolete_id,
                           &row->obsolete_idx) ||
                parse_i32_strict(f[4], &row->econ) || row->econ < 0 ||
                parse_i32_strict(f[5], &row->psych) || row->psych < 0 ||
                parse_i32_strict(f[6], &row->labs) || row->labs < 0 ||
                strchr(f[7], ';') != NULL ||
                smac_txt_parse_bin_u32(f[7], &row->flags))
                return -1;
        } else {
            if (COPY(row->preq_id, "None") || COPY(row->obsolete_id, "None"))
                return -1;
            row->preq_idx = SMAC_PREQ_NONE;
            row->obsolete_idx = SMAC_PREQ_NONE;
        }
        row->is_specialist = specialist;
    }
    r->citizen_count = sec->line_count;
    return 0;
}

static int parse_socio_effect_mod(const char *s, int32_t *delta)
{
    char sign = s[0];
    if (sign != '+' && sign != '-')
        return -1;

    int32_t count = 1;
    while (count < 5 && s[count] == sign)
        ++count;
    int effect = find_social_effect_idx(s + count);
    if (effect < 0)
        return -1;
    *delta = sign == '+' ? count : -count;
    return effect;
}

static int load_socio(const smac_txt_doc *doc, smac_rules *r)
{
    const smac_txt_section *sec;
    if (lookup_section(doc, "SOCIO", 1, &sec) ||
        sec->line_count != 3u + SMAC_RULES_SOCIO_MODELS)
        return -1;

    rules_csv csv;
    const char **f = csv.fields;
    for (size_t i = 0; i < 2u; ++i) {
        size_t cols = trim_trailing_empty(f, split_row(&csv, sec->lines[i]));
        if (cols != SMAC_RULES_SOCIO_EFFECTS)
            return -1;
        for (size_t k = 0; k < cols; ++k) {
            if (find_social_effect_idx(f[k]) != (int)k)
                return -1;
        }
    }
    size_t cols = trim_trailing_empty(f, split_row(&csv, sec->lines[2]));
    if (cols != SMAC_RULES_SOCIO_CATEGORIES)
        return -1;
    for (size_t k = 0; k < cols; ++k) {
        if (!smac_txt_ieq(f[k], k_socio_categories[k]))
            return -1;
    }

    r->socio_models = calloc(SMAC_RULES_SOCIO_MODELS, sizeof *r->socio_models);
    if (!r->socio_models)
        return -1;

    for (size_t i = 0; i < SMAC_RULES_SOCIO_MODELS; ++i) {
        smac_socio_model *row = &r->socio_models[i];
        size_t cat = i / SMAC_RULES_SOCIO_MODELS_PER_CAT;
        row->category_idx = (int32_t)cat;
        row->slot_idx = (int32_t)(i % SMAC_RULES_SOCIO_MODELS_PER_CAT);
        cols = trim_trailing_empty(f, split_row(&csv, sec->lines[i + 3u]));
        if (cols < 2u || cols > 6u ||
            !is_socio_model_in_category(k_socio_categories[cat], f[0]) ||
            COPY(row->name, f[0]) || PREQ(row, f[1]))
            return -1;

        for (size_t k = 2u; k < cols; ++k) {
            int32_t delta;
            int eff = parse_socio_effect_mod(f[k], &delta);
            if (eff < 0 || row->deltas[eff] != 0)
                return -1;
            row->deltas[eff] = (int8_t)delta;
        }
    }
    r->socio_model_count = SMAC_RULES_SOCIO_MODELS;
    return 0;
}

static int load_diff(const smac_txt_doc *doc, smac_rules *r)
{
    const smac_txt_section *sec;
    if (lookup_section(doc, "DIFF", 1, &sec) ||
        sec->line_count != SMAC_RULES_DIFF_ROWS)
        return -1;

    rules_csv csv;
    const char **f = csv.fields;
    for (size_t i = 0; i < sec->line_count; ++i) {
        size_t cols = trim_trailing_empty(f, split_row(&csv, sec->lines[i]));
        if (cols != 1u || !f[0][0])
            return -1;
        if (i < 6u ? COPY(r->diff_levels[i], f[0])
                   : COPY(r->diff_adjectives[i - 6u], f[0]))
            return -1;
    }
    return 0;
}

static int parse_proposal(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_proposal *row = entry;

    size_t cols = trim_trailing_empty(f, split_row(&csv, line));
    return cols != 3u || !f[0][0] || COPY(row->name, f[0]) ||
           PREQ(row, f[1]) || COPY(row->desc, f[2]);
}

static int parse_natural_landmark(const smac_rules *r, const char *line, void *entry)
{
    rules_csv csv;
    const char **f = csv.fields;
    smac_natural_landmark *row = entry;
    (void)r;

    size_t cols = trim_trailing_empty(f, split_row(&csv, line));
    return cols != 2u || !f[0][0] || !f[1][0] ||
           COPY(row->name, f[0]) || COPY(row->short_name, f[1]);
}

static int load_facilities(const smac_txt_doc *doc, smac_rules *r)
{
    size_t fac_slots = r->is_expansion ? SMAC_RULES_EXP_FACILITY_SLOTS : SMAC_RULES_BASE_FACILITY_SLOTS;
    size_t proj_slots = r->is_expansion ? SMAC_RULES_EXP_PROJECT_SLOTS : SMAC_RULES_BASE_PROJECT_SLOTS;
    size_t expected = fac_slots + proj_slots;
    const smac_txt_section *sec;
    if (lookup_section(doc, "FACILITIES", 1, &sec) ||
        sec->line_count != expected || expected > SMAC_RULES_MAX_FACILITIES)
        return -1;

    smac_facility *facs = calloc(expected, sizeof *facs);
    if (!facs)
        return -1;

    for (size_t i = 0; i < expected; ++i) {
        int result = i < fac_slots ? parse_regular_facility(r, sec->lines[i], &facs[i])
                                   : parse_project_facility(r, sec->lines[i], &facs[i]);
        if (result) {
            free(facs);
            return -1;
        }
    }

    r->facilities = facs;
    r->facility_count = expected;
    return 0;
}

static int load_tables(const smac_txt_doc *doc, smac_rules *r)
{
#define LOAD(member, count, name, limit, counted, parser) \
    ((r->member = load_table(doc, (name), (limit), (counted), sizeof *r->member, \
                             (parser), r, &r->count)) == NULL)

    if (LOAD(techs, tech_count, "TECHNOLOGY", SMAC_RULES_MAX_TECHS, 0, parse_tech) ||
        resolve_techs(r) ||
        LOAD(rules, rule_count, "RULES", SMAC_RULES_MAX_RULES, 0, parse_rule) ||
        LOAD(world_sizes, world_size_count, "WORLDSIZE", SMAC_RULES_MAX_WORLD_SIZES,
             1, parse_world_size) ||
        LOAD(chassis, chassis_count, "CHASSIS", SMAC_RULES_MAX_CHASSIS, 0, parse_chassis) ||
        LOAD(reactors, reactor_count, "REACTORS", SMAC_RULES_MAX_REACTORS, 0, parse_reactor) ||
        LOAD(weapons, weapon_count, "WEAPONS", SMAC_RULES_MAX_WEAPONS, 0, parse_weapon) ||
        LOAD(defenses, defense_count, "DEFENSES", SMAC_RULES_MAX_DEFENSES, 0, parse_defense) ||
        !unique_components(r) ||
        LOAD(abilities, ability_count, "ABILITIES", SMAC_RULES_MAX_ABILITIES, 0, parse_ability) ||
        LOAD(units, unit_count, "UNITS", SMAC_RULES_MAX_UNITS, 1, parse_unit) ||
        LOAD(terrain, terrain_count, "TERRAIN", SMAC_RULES_TERRAIN_SLOTS, 0, parse_terrain) ||
        LOAD(resources, resource_count, "RESOURCEINFO", SMAC_RULES_RESOURCE_SLOTS,
             0, parse_resource_info) ||
        LOAD(time_controls, time_control_count, "TIMECONTROLS", SMAC_RULES_TIMECONTROL_SLOTS,
             0, parse_time_control) ||
        LOAD(proposals, proposal_count, "PROPOSALS", SMAC_RULES_MAX_PROPOSALS, 0, parse_proposal) ||
        LOAD(natural_landmarks, natural_landmark_count, "NATURAL", SMAC_RULES_MAX_NATURAL,
             0, parse_natural_landmark) ||
        load_worldbuilder(doc, r) || load_citizens(doc, r) ||
        load_socio(doc, r) || load_diff(doc, r))
        return -1;

#undef LOAD
    const smac_txt_section *extra;
    if (lookup_section(doc, "NEWFACTIONS", 0, &extra))
        return -1;
    if (extra) {
        if (!extra->line_count)
            return -1;
        r->is_expansion = 1;
    }
    return load_facilities(doc, r);
}

int smac_rules_load(const smac_vfs *vfs, const char *rules_relpath, smac_rules *out)
{
    if (!out || !vfs || !rules_relpath)
        return -1;

    uint8_t *buf = NULL;
    smac_txt_doc doc = {0};
    smac_rules tmp = {0};
    int failed = read_doc(vfs, rules_relpath, &buf, &doc) ||
                 load_tables(&doc, &tmp) || load_factions(vfs, &doc, &tmp) ||
                 smac_rules_validate(&tmp);
    smac_txt_free(&doc);
    free(buf);
    if (failed) {
        smac_rules_free(&tmp);
        return -1;
    }
    smac_rules_free(out);
    *out = tmp;
    return 0;
}

static int roster_has_faction(const smac_rules *r, const char *stem, const char *key)
{
    for (size_t i = 0; i < r->faction_count; ++i) {
        if (smac_txt_ieq(r->factions[i].file_stem, stem) ||
            smac_txt_ieq(r->factions[i].section_key, key))
            return 1;
    }
    return 0;
}

static int valid_faction(const smac_rules *r, const smac_faction *row);

static int roster_append(smac_rules *r, smac_faction *cand)
{
    if (r->faction_count >= SMAC_RULES_MAX_FACTIONS ||
        roster_has_faction(r, cand->file_stem, cand->section_key) ||
        !valid_faction(r, cand)) {
        smac_faction_free(cand);
        return 0;
    }
    smac_faction *next = realloc(r->factions, (r->faction_count + 1) * sizeof *r->factions);
    if (!next) {
        smac_faction_free(cand);
        return -1;
    }
    r->factions = next;
    r->factions[r->faction_count++] = *cand;
    memset(cand, 0, sizeof *cand);
    return 0;
}

static const char *find_vfs_basename(const smac_vfs *vfs, const char *name)
{
    for (size_t i = 0, n = smac_vfs_count(vfs); i < n; ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        const char *slash = strrchr(path, '/');
        if (smac_txt_ieq(slash ? slash + 1 : path, name))
            return path;
    }
    return NULL;
}

int smac_rules_load_faction_roster(smac_rules *r, const smac_vfs *vfs)
{
    if (!r || !vfs)
        return -1;

    if (!r->base_roster_count) r->base_roster_count = r->faction_count;

    const char *alt = find_vfs_basename(vfs, r->is_expansion ? "alpha.txt" : "alphax.txt");
    if (alt) {
        uint8_t *buf = NULL;
        smac_txt_doc doc = {0};
        if (read_doc(vfs, alt, &buf, &doc) == 0) {
            const smac_txt_section *sec;
            const char *tags[] = {"FACTIONS", "NEWFACTIONS"};
            for (size_t i = 0; i < 2; ++i) {
                if (lookup_section(&doc, tags[i], i == 0, &sec) == 0 && sec) {
                    for (size_t j = 0; j < sec->line_count; ++j) {
                        smac_faction cand = {0};
                        if (load_faction(vfs, sec->lines[j], &cand) == 0) {
                            if (roster_append(r, &cand)) {
                                smac_txt_free(&doc);
                                free(buf);
                                return -1;
                            }
                        } else {
                            smac_faction_free(&cand);
                        }
                    }
                }
            }
        }
        smac_txt_free(&doc);
        free(buf);
    }

    static const char *skip[] = {
        "alpha.txt", "alphax.txt", "help.txt", "helpx.txt", "concept.txt",
        "concepts.txt", "conceptx.txt", "tutor.txt", "script.txt", "scenario.txt",
        "credits.txt", "readme.txt", "labels.txt", "interlude.txt", "blurbs.txt",
        "blurbsx.txt", "prefs.txt"
    };
    for (size_t i = 0, n = smac_vfs_count(vfs); i < n && r->faction_count < SMAC_RULES_MAX_FACTIONS; ++i) {
        const char *path = smac_vfs_entry_path(vfs, i);
        const char *slash = strrchr(path, '/');
        const char *base = slash ? slash + 1 : path;
        size_t blen = strlen(base);
        if (blen < 5 || !smac_txt_ieq(base + blen - 4, ".txt"))
            continue;
        int skipped = 0;
        for (size_t j = 0; j < sizeof skip / sizeof skip[0]; ++j) {
            if (smac_txt_ieq(base, skip[j])) {
                skipped = 1;
                break;
            }
        }
        if (skipped)
            continue;

        char stem[SMAC_RULES_MAX_ID] = {0};
        if (blen - 4 >= sizeof stem)
            continue;
        memcpy(stem, base, blen - 4);

        if (roster_has_faction(r, stem, stem))
            continue;

        uint8_t *buf = NULL; size_t len = 0; if (smac_vfs_read_file(vfs, path, SMAC_TXT_MAX_FILE_BYTES, &buf, &len) != 0) { free(buf); continue; }

        smac_txt_doc doc = {0};
        const smac_txt_section *bases, *sec = NULL;
        if (smac_txt_parse(buf, len, &doc) == 0 && lookup_section(&doc, "BASES", 1, &bases) == 0) {
            for (size_t j = 0; j < doc.section_count; ++j) {
                if (smac_txt_ieq(doc.sections[j].name, stem)) {
                    sec = &doc.sections[j];
                    break;
                }
            }
            if (!sec) {
                for (size_t j = 0; j < doc.section_count; ++j) {
                    const smac_txt_section *s = &doc.sections[j];
                    if (s->line_count == SMAC_RULES_FACTION_SECTION_LINES &&
                        !smac_txt_ieq(s->name, "BASES") && !smac_txt_ieq(s->name, "WATERBASES")) {
                        sec = s;
                        break;
                    }
                }
            }
            if (sec) {
                smac_faction cand = {0};
                if (COPY(cand.file_stem, stem) == 0 && COPY(cand.section_key, sec->name) == 0 && parse_faction_doc(&cand, &doc) == 0) {
                    if (roster_append(r, &cand)) {
                        smac_txt_free(&doc);
                        free(buf);
                        return -1;
                    }
                } else {
                    smac_faction_free(&cand);
                }
            }
        }
        smac_txt_free(&doc);
        free(buf);
    }
    return 0;
}

static int valid_preq(const smac_rules *r, const char *id, size_t id_cap, int32_t idx)
{
    int32_t expected = 0;
    return memchr(id, '\0', id_cap) != NULL &&
           resolve_preq(r, id, &expected) == 0 &&
           expected == idx;
}

static int valid_tables(const smac_rules *r)
{
#define TABLE(member, count, limit) (r->member && r->count && r->count <= (limit))

    return TABLE(rules, rule_count, SMAC_RULES_MAX_RULES) &&
           TABLE(world_sizes, world_size_count, SMAC_RULES_MAX_WORLD_SIZES) &&
           TABLE(techs, tech_count, SMAC_RULES_MAX_TECHS) &&
           TABLE(chassis, chassis_count, SMAC_RULES_MAX_CHASSIS) &&
           TABLE(reactors, reactor_count, SMAC_RULES_MAX_REACTORS) &&
           TABLE(weapons, weapon_count, SMAC_RULES_MAX_WEAPONS) &&
           TABLE(defenses, defense_count, SMAC_RULES_MAX_DEFENSES) &&
           TABLE(abilities, ability_count, SMAC_RULES_MAX_ABILITIES) &&
           TABLE(units, unit_count, SMAC_RULES_MAX_UNITS) &&
           r->terrain && r->terrain_count == SMAC_RULES_TERRAIN_SLOTS &&
           r->resources && r->resource_count == SMAC_RULES_RESOURCE_SLOTS &&
           r->has_worldbuilder == 1 &&
           r->time_controls && r->time_control_count == SMAC_RULES_TIMECONTROL_SLOTS &&
           r->citizens && r->citizen_count == SMAC_RULES_CITIZEN_SLOTS &&
           r->socio_models && r->socio_model_count == SMAC_RULES_SOCIO_MODELS &&
           TABLE(proposals, proposal_count, SMAC_RULES_MAX_PROPOSALS) &&
           TABLE(natural_landmarks, natural_landmark_count, SMAC_RULES_MAX_NATURAL) &&
           TABLE(facilities, facility_count, SMAC_RULES_MAX_FACILITIES) &&
           TABLE(factions, faction_count, SMAC_RULES_MAX_FACTIONS);

#undef TABLE
}

static int valid_prereqs(const smac_rules *r)
{
#define CHECK_PREQ(member, count, id_field, idx_field) \
    for (size_t i = 0; i < r->count; ++i) { \
        if (!valid_preq(r, r->member[i].id_field, sizeof r->member[i].id_field, \
                        r->member[i].idx_field)) \
            return 0; \
    }

    CHECK_PREQ(techs, tech_count, preq1_id, preq1_idx)
    CHECK_PREQ(techs, tech_count, preq2_id, preq2_idx)
    CHECK_PREQ(chassis, chassis_count, preq_id, preq_idx)
    CHECK_PREQ(reactors, reactor_count, preq_id, preq_idx)
    CHECK_PREQ(weapons, weapon_count, preq_id, preq_idx)
    CHECK_PREQ(defenses, defense_count, preq_id, preq_idx)
    CHECK_PREQ(abilities, ability_count, preq_id, preq_idx)
    CHECK_PREQ(units, unit_count, preq_id, preq_idx)
    CHECK_PREQ(terrain, terrain_count, preq_id, preq_idx)
    CHECK_PREQ(terrain, terrain_count, sea_preq_id, sea_preq_idx)
    CHECK_PREQ(citizens, citizen_count, preq_id, preq_idx)
    CHECK_PREQ(citizens, citizen_count, obsolete_id, obsolete_idx)
    CHECK_PREQ(socio_models, socio_model_count, preq_id, preq_idx)
    CHECK_PREQ(facilities, facility_count, preq_id, preq_idx)
    CHECK_PREQ(facilities, facility_count, free_tech_id, free_tech_idx)

#undef CHECK_PREQ
    return 1;
}

static int valid_faction(const smac_rules *r, const smac_faction *row)
{
    if (!row || !valid_str(row->file_stem, sizeof row->file_stem) ||
        !valid_str(row->section_key, sizeof row->section_key) ||
        !valid_str(row->formal_name, sizeof row->formal_name) ||
        !valid_str(row->noun, sizeof row->noun) ||
        !valid_str(row->plural_name, sizeof row->plural_name) ||
        !valid_str(row->gender, sizeof row->gender) ||
        !valid_str(row->leader_name, sizeof row->leader_name) ||
        !valid_str(row->leader_gender, sizeof row->leader_gender) ||
        !valid_faction_pref(&row->favored, 0) ||
        !valid_faction_pref(&row->aversion, 1) ||
        !row->base_names || !row->base_name_count ||
        row->base_name_count > SIZE_MAX / sizeof *row->base_names ||
        (row->water_base_name_count && !row->water_base_names) ||
        row->water_base_name_count > SIZE_MAX / sizeof *row->water_base_names ||
        !row->mod_count || row->mod_count > SMAC_RULES_MAX_MODS)
        return 0;

    for (size_t i = 0; i < row->base_name_count; ++i) {
        if (!valid_str(row->base_names[i], sizeof row->base_names[i]))
            return 0;
    }
    for (size_t i = 0; i < row->water_base_name_count; ++i) {
        if (!valid_str(row->water_base_names[i], sizeof row->water_base_names[i]))
            return 0;
    }
    for (size_t i = 0; i < row->mod_count; ++i) {
        const smac_faction_mod *mod = &row->mods[i];
        if (!valid_str(mod->kind, sizeof mod->kind) ||
            !valid_str(mod->value, sizeof mod->value) ||
            !valid_faction_mod(r, mod->kind, mod->value))
            return 0;
    }
    return 1;
}

int smac_rules_validate(const smac_rules *r)
{
    if (!r || (r->is_expansion != 0 && r->is_expansion != 1) ||
        !valid_tables(r) || !unique_tech_ids(r) || !unique_components(r) ||
        !valid_prereqs(r) || has_tech_cycle(r))
        return -1;

    for (size_t i = 0; i < r->tech_count; ++i) {
        if (!valid_str(r->techs[i].name, sizeof r->techs[i].name))
            return -1;
    }

    for (size_t i = 0; i < r->chassis_count; ++i) {
        if (r->chassis[i].triad < 0 || r->chassis[i].triad > 2)
            return -1;
    }

    for (size_t i = 0; i < r->reactor_count; ++i) {
        if (!valid_str(r->reactors[i].name, sizeof r->reactors[i].name) ||
            !valid_str(r->reactors[i].short_name, sizeof r->reactors[i].short_name) ||
            r->reactors[i].power <= 0)
            return -1;
    }

    for (size_t i = 0; i < r->defense_count; ++i) {
        if (r->defenses[i].mode < 0 || r->defenses[i].mode > 2)
            return -1;
    }

    for (size_t i = 0; i < r->world_size_count; ++i) {
        if (!valid_str(r->world_sizes[i].name, sizeof r->world_sizes[i].name) ||
            r->world_sizes[i].width <= 0 || r->world_sizes[i].height <= 0)
            return -1;
    }

    for (size_t i = 0; i < r->ability_count; ++i) {
        if (!valid_str(r->abilities[i].name, sizeof r->abilities[i].name) ||
            !memchr(r->abilities[i].abbrev, '\0', sizeof r->abilities[i].abbrev) ||
            !valid_str(r->abilities[i].desc, sizeof r->abilities[i].desc))
            return -1;
    }

    for (size_t i = 0; i < r->rule_count; ++i) {
        const smac_rule_row *row = &r->rules[i];
        if (row->col_count < 1u || row->col_count > 5u)
            return -1;
        int32_t idx;
        if (!row->is_num[0] &&
            (!row->raw[0][0] || !memchr(row->raw[0], '\0', sizeof row->raw[0]) ||
             resolve_preq(r, row->raw[0], &idx)))
            return -1;
        for (size_t c = 1u; c < row->col_count; ++c) {
            if (!row->is_num[c])
                return -1;
        }
    }

    for (size_t i = 0; i < r->unit_count; ++i) {
        const smac_unit_proto *row = &r->units[i];
        uint32_t valid_mask = (r->ability_count >= 32u) ? UINT32_MAX :
                              ((UINT32_C(1) << r->ability_count) - 1u);
        if (!valid_str(row->name, sizeof row->name) ||
            (row->ability_bits & ~valid_mask) != 0u ||
            !memchr(row->chassis_name, '\0', sizeof row->chassis_name) ||
            !memchr(row->weapon_name, '\0', sizeof row->weapon_name) ||
            !memchr(row->defense_name, '\0', sizeof row->defense_name) ||
            find_chassis(r, row->chassis_name) < 0 ||
            find_weapon(r, row->weapon_name) < 0 ||
            find_defense(r, row->defense_name) < 0)
            return -1;
    }

    for (size_t i = 0; i < r->terrain_count; ++i) {
        const smac_terrain_order *row = &r->terrain[i];
        if (!valid_str(row->name, sizeof row->name) ||
            !valid_str(row->sea_name, sizeof row->sea_name) ||
            !valid_str(row->order_str, sizeof row->order_str) ||
            !valid_str(row->letter, sizeof row->letter) ||
            !valid_str(row->shortcut, sizeof row->shortcut) || row->turns < 0)
            return -1;
    }

    for (size_t i = 0; i < r->resource_count; ++i) {
        const smac_resource_info *row = &r->resources[i];
        if (!valid_str(row->name, sizeof row->name) ||
            row->nutrients < SMAC_RESOURCE_IGNORED ||
            row->minerals < SMAC_RESOURCE_IGNORED ||
            row->energy < SMAC_RESOURCE_IGNORED ||
            row->unused < SMAC_RESOURCE_IGNORED)
            return -1;
    }

    for (size_t i = 0; i < SMAC_RULES_WORLDBUILDER_ROWS; ++i) {
        if (r->worldbuilder.params[i] < 0)
            return -1;
    }
    for (size_t k = 0; k < 5u; ++k) {
        if (r->worldbuilder.continent_ratios[k] < 0)
            return -1;
    }
    if (r->worldbuilder.params[25] != r->worldbuilder.continent_ratios[0])
        return -1;

    for (size_t i = 0; i < r->time_control_count; ++i) {
        const smac_time_control *row = &r->time_controls[i];
        if (!valid_str(row->name, sizeof row->name))
            return -1;
        for (size_t k = 0; k < 7u; ++k) {
            if (row->values[k] < 0)
                return -1;
        }
    }

    for (size_t i = 0; i < r->citizen_count; ++i) {
        const smac_citizen *row = &r->citizens[i];
        int specialist = i < SMAC_RULES_SPECIALIST_SLOTS;
        if (!valid_str(row->singular, sizeof row->singular) ||
            !valid_str(row->plural, sizeof row->plural) ||
            row->is_specialist != specialist ||
            row->econ < 0 || row->psych < 0 || row->labs < 0 ||
            (!specialist && (row->econ != 0 || row->psych != 0 ||
                             row->labs != 0 || row->flags != 0u)))
            return -1;
    }

    for (size_t i = 0; i < r->socio_model_count; ++i) {
        const smac_socio_model *row = &r->socio_models[i];
        if (row->category_idx != (int32_t)(i / SMAC_RULES_SOCIO_MODELS_PER_CAT) ||
            row->slot_idx != (int32_t)(i % SMAC_RULES_SOCIO_MODELS_PER_CAT) ||
            !valid_str(row->name, sizeof row->name) ||
            !is_socio_model_in_category(k_socio_categories[row->category_idx], row->name))
            return -1;
        for (size_t e = 0; e < SMAC_RULES_SOCIO_EFFECTS; ++e) {
            if (row->deltas[e] < -5 || row->deltas[e] > 5)
                return -1;
        }
    }

    for (size_t i = 0; i < 6u; ++i) {
        if (!valid_str(r->diff_levels[i], sizeof r->diff_levels[i]))
            return -1;
    }
    for (size_t i = 0; i < 8u; ++i) {
        if (!valid_str(r->diff_adjectives[i], sizeof r->diff_adjectives[i]))
            return -1;
    }

    for (size_t i = 0; i < r->proposal_count; ++i) {
        const smac_proposal *row = &r->proposals[i];
        if (!valid_str(row->name, sizeof row->name) ||
            row->preq_idx < SMAC_PREQ_DISABLE || row->preq_idx >= (int32_t)r->tech_count)
            return -1;
    }

    for (size_t i = 0; i < r->natural_landmark_count; ++i) {
        const smac_natural_landmark *row = &r->natural_landmarks[i];
        if (!valid_str(row->name, sizeof row->name) ||
            !valid_str(row->short_name, sizeof row->short_name))
            return -1;
    }

    size_t fac_slots = r->is_expansion ? SMAC_RULES_EXP_FACILITY_SLOTS : SMAC_RULES_BASE_FACILITY_SLOTS;
    size_t proj_slots = r->is_expansion ? SMAC_RULES_EXP_PROJECT_SLOTS : SMAC_RULES_BASE_PROJECT_SLOTS;
    if (r->facility_count != fac_slots + proj_slots)
        return -1;

    for (size_t i = 0; i < r->facility_count; ++i) {
        const smac_facility *row = &r->facilities[i];
        if (!row->name[0] || !memchr(row->name, '\0', sizeof row->name) ||
            !row->desc[0] || !memchr(row->desc, '\0', sizeof row->desc) ||
            row->is_project != (i >= fac_slots ? 1 : 0))
            return -1;
    }

    for (size_t i = 0; i < r->faction_count; ++i) {
        if (!valid_faction(r, &r->factions[i]))
            return -1;
        for (size_t j = 0; j < i; ++j) {
            if (smac_txt_ieq(r->factions[i].file_stem, r->factions[j].file_stem) ||
                smac_txt_ieq(r->factions[i].section_key, r->factions[j].section_key))
                return -1;
        }
    }
    return 0;
}

static const char faction_csv_delimiters[] = ",\r\n#;";
static const char faction_key_chars[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_";

static int valid_faction_key(const char *key)
{
    return key && key[0] && strlen(key) < SMAC_RULES_MAX_ID &&
           key[strspn(key, faction_key_chars)] == '\0';
}

static int valid_faction_field(const char *field, size_t cap)
{
    if (!field || !field[0])
        return 0;
    size_t len = strlen(field);
    if (len >= cap || (unsigned char)field[0] == ' ' ||
        (unsigned char)field[len - 1] == ' ')
        return 0;
    for (size_t i = 0; i < len; ++i) {
        unsigned char ch = (unsigned char)field[i];
        if (ch < 0x20u || ch == 0x7fu || strchr(faction_csv_delimiters, ch) != NULL)
            return 0;
    }
    return 1;
}

static int make_faction_base_names(const char *const *source, size_t count,
                                   char (**out)[SMAC_RULES_MAX_NAME])
{
    if (!count)
        return 0;

    char (*names)[SMAC_RULES_MAX_NAME] = calloc(count, sizeof *names);
    if (!names)
        return -1;

    for (size_t i = 0; i < count; ++i) {
        const char *name = source[i];
        size_t len = name ? trim_base_name(&name) : 0;
        if (!len || len >= sizeof names[i] ||
            strcspn(name, faction_csv_delimiters) < len) {
            free(names);
            return -1;
        }
        memcpy(names[i], name, len);
    }

    *out = names;
    return 0;
}

int smac_faction_set_base_names(smac_faction *fac, const char *const *land_names,
                                size_t land_count, const char *const *water_names,
                                size_t water_count)
{
    if (!fac || !land_names || !land_count ||
        land_count > SMAC_TXT_MAX_SECTION_LINES ||
        (water_count && (!water_names || water_count > SMAC_TXT_MAX_SECTION_LINES)))
        return -1;

    char (*land)[SMAC_RULES_MAX_NAME] = NULL;
    char (*water)[SMAC_RULES_MAX_NAME] = NULL;
    if (make_faction_base_names(land_names, land_count, &land) ||
        make_faction_base_names(water_names, water_count, &water)) {
        free(land);
        return -1;
    }

    free(fac->base_names);
    free(fac->water_base_names);
    fac->base_names = land;
    fac->base_name_count = land_count;
    fac->water_base_names = water;
    fac->water_base_name_count = water_count;
    return 0;
}

int smac_faction_init_default(smac_faction *out, const char *file_stem,
                              const char *formal_name, const char *leader_name)
{
    if (!out || !valid_faction_field(file_stem, sizeof out->file_stem) ||
        !valid_faction_field(formal_name, sizeof out->formal_name) ||
        !valid_faction_field(leader_name, sizeof out->leader_name))
        return -1;

    smac_faction tmp = {
        .noun = "Settlers",
        .plural_name = "Settlers",
        .gender = "M",
        .is_plural = 1,
        .leader_gender = "M",
        .ai = {0, 1, 1, 0, 1},
        .mods = {{"SOCIAL", "+RESEARCH"}},
        .mod_count = 1,
        .favored = {"Values", "Knowledge", "RESEARCH"},
        .aversion = {"Politics", "Fundamentalist", "nil"},
    };
    COPY(tmp.file_stem, file_stem);
    COPY(tmp.formal_name, formal_name);
    COPY(tmp.leader_name, leader_name);

    for (size_t i = 0; file_stem[i]; ++i) {
        char ch = file_stem[i];
        if (ch >= 'a' && ch <= 'z')
            ch = (char)(ch - 'a' + 'A');
        tmp.section_key[i] = strchr(faction_key_chars, ch) ? ch : '_';
    }

    const char *const land[] = {"Alpha Base", "Beta Base", "Gamma Base", "Delta Base"};
    const char *const water[] = {"Sea Alpha", "Sea Beta"};
    if (smac_faction_set_base_names(&tmp, land, sizeof land / sizeof land[0],
                                    water, sizeof water / sizeof water[0]))
        return -1;

    smac_faction_free(out);
    *out = tmp;
    return 0;
}

int smac_faction_validate(const smac_rules *r_opt, const smac_faction *fac)
{
    return fac && valid_faction(r_opt, fac) ? 0 : -1;
}

static int append_faction_text(char *text, size_t cap, size_t *len,
                               const char *format, ...)
{
    va_list args;
    va_start(args, format);
    int written = vsnprintf(text + *len, cap - *len, format, args);
    va_end(args);

    if (written < 0 || (size_t)written >= cap - *len)
        return -1;
    *len += (size_t)written;
    return 0;
}

int smac_faction_serialize(const smac_faction *fac, char **out_text, size_t *out_len)
{
    if (!out_text || !out_len || !valid_faction(NULL, fac) ||
        !valid_faction_key(fac->section_key) ||
        fac->base_name_count > SMAC_TXT_MAX_SECTION_LINES ||
        fac->water_base_name_count > SMAC_TXT_MAX_SECTION_LINES)
        return -1;

    const smac_faction_pref *favored = &fac->favored;
    const smac_faction_pref *aversion = &fac->aversion;
    const char *const fields[] = {
        fac->file_stem, fac->formal_name, fac->noun, fac->plural_name,
        fac->gender, fac->leader_name, fac->leader_gender,
        favored->category, favored->model, favored->emphasis,
        aversion->category, aversion->model, aversion->emphasis,
    };
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
        if (!valid_faction_field(fields[i], SIZE_MAX))
            return -1;
    }

    static const char filler[] = "The settlement is ready.\r\n";
    /* The fixed fields cover the repeated header values and CSV punctuation. */
    size_t cap = 3u * sizeof *fac + 256u +
                 (SMAC_RULES_FACTION_SECTION_LINES - 6u) * sizeof filler +
                 (fac->base_name_count + fac->water_base_name_count) *
                     (SMAC_RULES_MAX_NAME + 2u);
    char *text = malloc(cap);
    if (!text)
        return -1;

    size_t len = 0;
    if (append_faction_text(text, cap, &len,
                            "#%s\r\n%s, %s, %s, %s, %" PRId32 ", %s, %s, "
                            "%" PRId32 ", %" PRId32 ", %" PRId32 ", %" PRId32 ", %" PRId32 "\r\n",
                            fac->section_key, fac->formal_name, fac->noun,
                            fac->plural_name, fac->gender, fac->is_plural,
                            fac->leader_name, fac->leader_gender, fac->ai[0],
                            fac->ai[1], fac->ai[2], fac->ai[3], fac->ai[4]))
        goto error;

    for (size_t i = 0; i < fac->mod_count; ++i) {
        const smac_faction_mod *mod = &fac->mods[i];
        if (strpbrk(mod->kind, faction_csv_delimiters) ||
            strpbrk(mod->value, faction_csv_delimiters) ||
            append_faction_text(text, cap, &len, "%s%s, %s",
                                i ? ", " : "", mod->kind, mod->value))
            goto error;
    }

    if (append_faction_text(text, cap, &len,
                            "\r\n%s, %s, %s\r\n%s, %s, %s\r\n"
                            "%s, %s\r\nCommander, %s, %s, %s\r\n",
                            favored->category, favored->model, favored->emphasis,
                            aversion->category, aversion->model, aversion->emphasis,
                            fac->noun, fac->noun, fac->leader_name,
                            fac->noun, fac->formal_name))
        goto error;

    for (size_t i = 6; i < SMAC_RULES_FACTION_SECTION_LINES; ++i) {
        if (append_faction_text(text, cap, &len, "%s", filler))
            goto error;
    }

    if (append_faction_text(text, cap, &len, "#BASES\r\n"))
        goto error;
    for (size_t i = 0; i < fac->base_name_count; ++i) {
        if (strpbrk(fac->base_names[i], faction_csv_delimiters) ||
            append_faction_text(text, cap, &len, "%s\r\n", fac->base_names[i]))
            goto error;
    }

    if (fac->water_base_name_count &&
        append_faction_text(text, cap, &len, "#WATERBASES\r\n"))
        goto error;
    for (size_t i = 0; i < fac->water_base_name_count; ++i) {
        if (strpbrk(fac->water_base_names[i], faction_csv_delimiters) ||
            append_faction_text(text, cap, &len, "%s\r\n", fac->water_base_names[i]))
            goto error;
    }

    if (append_faction_text(text, cap, &len, "# ;\r\n"))
        goto error;
    *out_text = text;
    *out_len = len;
    return 0;

error:
    free(text);
    return -1;
}

int smac_faction_parse_text(const char *file_stem, const char *section_key,
                            const uint8_t *data, size_t len, smac_faction *out)
{
    if (!file_stem || !file_stem[0] || strlen(file_stem) >= SMAC_RULES_MAX_ID ||
        !valid_faction_key(section_key) || !data || len > SMAC_TXT_MAX_FILE_BYTES ||
        !out)
        return -1;

    smac_txt_doc doc = {0};
    if (smac_txt_parse(data, len, &doc))
        return -1;

    smac_faction tmp = {0};
    COPY(tmp.file_stem, file_stem);
    COPY(tmp.section_key, section_key);
    int invalid = parse_faction_doc(&tmp, &doc) || !valid_faction(NULL, &tmp);
    smac_txt_free(&doc);
    if (invalid) {
        smac_faction_free(&tmp);
        return -1;
    }

    smac_faction_free(out);
    *out = tmp;
    return 0;
}

int smac_faction_clone(const smac_faction *src, smac_faction *out)
{
    if (!src || !out || !valid_faction(NULL, src))
        return -1;

    smac_faction copy = *src;
    size_t land_bytes = src->base_name_count * sizeof *src->base_names;
    size_t water_bytes = src->water_base_name_count * sizeof *src->water_base_names;
    copy.base_names = malloc(land_bytes);
    if (!copy.base_names)
        return -1;
    memcpy(copy.base_names, src->base_names, land_bytes);

    copy.water_base_names = NULL;
    if (water_bytes > 0) {
        copy.water_base_names = malloc(water_bytes);
        if (!copy.water_base_names) {
            free(copy.base_names);
            return -1;
        }
        memcpy(copy.water_base_names, src->water_base_names, water_bytes);
    }

    smac_faction_free(out);
    *out = copy;
    return 0;
}

int smac_rules_replace_faction(smac_rules *r, size_t idx, const smac_faction *fac)
{
    if (!r || !r->factions || idx >= r->faction_count || !valid_faction(r, fac))
        return -1;

    for (size_t j = 0; j < r->faction_count; ++j) {
        if (j != idx &&
            (smac_txt_ieq(fac->file_stem, r->factions[j].file_stem) ||
             smac_txt_ieq(fac->section_key, r->factions[j].section_key)))
            return -1;
    }

    smac_faction copy = {0};
    if (smac_faction_clone(fac, &copy))
        return -1;
    smac_faction_free(&r->factions[idx]);
    r->factions[idx] = copy;
    return 0;
}
