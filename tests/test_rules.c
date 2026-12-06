/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _XOPEN_SOURCE 700

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fmt/fmt.h"
#include "fmt/txt.h"
#include "rules/rules.h"

#define SCHECK(condition)                                                       \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);       \
            goto cleanup;                                                       \
        }                                                                       \
    } while (0)

static int test_txt_parser(void)
{
    static const char input[] =
        "#SEC\r\n"
        "## translator\r\n"
        "; full line comment\r\n"
        "Item, , Alpha; Beta\r\n"
        "# ; end marker\r\n"
        "#DIALOG\r\n#xs 440\r\n#caption Title\r\n";
    static const struct {
        const char *data;
        size_t len;
    } invalid[] = {
        {"#SEC\nA\0B\n", sizeof("#SEC\nA\0B\n") - 1u},
        {"#SEC\nA\rB\n", sizeof("#SEC\nA\rB\n") - 1u},
        {"#SEC\nA\r", sizeof("#SEC\nA\r") - 1u},
        {"orphan\n#SEC\n", sizeof("orphan\n#SEC\n") - 1u},
        {"#SEC extra\n", sizeof("#SEC extra\n") - 1u},
        {"#SEC\n#BAD!NAME\n", sizeof("#SEC\n#BAD!NAME\n") - 1u},
        {"#SEC\n#\n", sizeof("#SEC\n#\n") - 1u},
        {"#SEC\n#!BAD\n", sizeof("#SEC\n#!BAD\n") - 1u},
    };
    smac_txt_doc doc = {0};
    const smac_txt_section *section;
    const char *fields[3];
    char scratch[sizeof(input)];
    int32_t integer = 0;
    uint32_t binary = 0;
    int result = 1;

    SCHECK(smac_txt_parse((const uint8_t *)input, sizeof(input) - 1u,
                          &doc) == 0);
    section = smac_txt_find_section(&doc, "sEc");
    SCHECK(doc.section_count == 2u && section && section->line_count == 1u);
    SCHECK(smac_txt_split_csv(section->lines[0], scratch, sizeof(scratch),
                              fields, 3u) == 3u);
    SCHECK(strcmp(fields[0], "Item") == 0 && fields[1][0] == '\0' &&
           strcmp(fields[2], "Alpha; Beta") == 0);
    SCHECK(smac_txt_split_csv(section->lines[0], scratch, sizeof(scratch),
                              fields, 2u) == 0u);
    SCHECK(smac_txt_split_csv(section->lines[0], scratch, 1u, fields, 3u) == 0u);
    section = smac_txt_find_section(&doc, "DIALOG");
    SCHECK(section && section->line_count == 2u &&
           strcmp(section->lines[0], "#xs 440") == 0 &&
           strcmp(section->lines[1], "#caption Title") == 0);

    SCHECK(smac_txt_parse_i32("42 ; note", &integer) == 0 && integer == 42);
    SCHECK(smac_txt_parse_i32("", &integer) != 0);
    SCHECK(smac_txt_parse_i32("1x", &integer) != 0);
    SCHECK(smac_txt_parse_i32("2147483648", &integer) != 0);
    SCHECK(smac_txt_parse_bin_u32("0101", &binary) == 0 && binary == 5u);
    SCHECK(smac_txt_parse_bin_u32("", &binary) != 0);
    SCHECK(smac_txt_parse_bin_u32("012", &binary) != 0);
    SCHECK(smac_txt_parse_bin_u32("1" "00000000" "00000000"
                                "00000000" "00000000", &binary) != 0);

    SCHECK(smac_txt_parse((const uint8_t *)input, sizeof(input) - 1u,
                          &doc) == 0 && doc.section_count == 2u);
    SCHECK(smac_txt_parse((const uint8_t *)invalid[0].data, invalid[0].len,
                          &doc) != 0 && doc.section_count == 2u);
    smac_txt_free(&doc);
    doc = (smac_txt_doc){0};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        SCHECK(smac_txt_parse((const uint8_t *)invalid[i].data, invalid[i].len,
                              &doc) != 0);
        smac_txt_free(&doc);
        doc = (smac_txt_doc){0};
    }
    result = 0;

cleanup:
    smac_txt_free(&doc);
    return result;
}

static int remove_tree_at(int parent, const char *name, unsigned depth)
{
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) {
        if (errno == ENOTDIR || errno == ELOOP)
            return unlinkat(parent, name, 0);
        return errno == ENOENT ? 0 : -1;
    }
    if (depth >= 32u) {
        close(fd);
        return -1;
    }

    DIR *dir = fdopendir(fd);
    if (!dir) {
        close(fd);
        return -1;
    }
    int result = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno != 0)
                result = -1;
            break;
        }
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0 &&
            remove_tree_at(fd, entry->d_name, depth + 1u) != 0)
            result = -1;
    }
    if (closedir(dir) != 0)
        result = -1;
    if (unlinkat(parent, name, AT_REMOVEDIR) != 0)
        result = -1;
    return result;
}

static int remove_dir_contents(int dirfd, unsigned depth)
{
    if (dirfd < 0 || depth >= 32u)
        return -1;
    int dup_fd = dup(dirfd);
    if (dup_fd < 0)
        return -1;
    DIR *dir = fdopendir(dup_fd);
    if (!dir) {
        close(dup_fd);
        return -1;
    }
    int result = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno != 0)
                result = -1;
            break;
        }
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0 &&
            remove_tree_at(dirfd, entry->d_name, depth + 1u) != 0)
            result = -1;
    }
    if (closedir(dir) != 0)
        result = -1;
    return result;
}

static FILE *open_fixture(int dir, const char *name)
{
    int fd = openat(dir, name, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (fd < 0)
        return NULL;
    FILE *file = fdopen(fd, "w");
    if (!file)
        close(fd);
    return file;
}

typedef struct {
    const char *chassis_triad;
    const char *unit_chassis;
    const char *unit_weapon;
    const char *unit_defense;
    const char *unit_bits;
    const char *extra_rule;
    const char *extra_weapon;
    const char *project_row;
    const char *extra_fac;
    const char *extra_faction;
    const char *bad_world;
    const char *terrain_row;
    const char *resource_row;
    const char *wb_extra;
    const char *citizen_row;
    const char *socio_row;
    const char *diff_row;
    const char *natural_row;
} rules_fixture_opts;

static int is_disallowed_tmp(const char *path)
{
    return !path || !path[0] || strcmp(path, "/tmp") == 0 ||
           strncmp(path, "/tmp/", 5) == 0;
}

static int write_rules_ex(int dir, const char *name, const char *preq,
                          const char *second_id, const char *second_preq,
                          unsigned unit_count, const char *faction_stem,
                          int expansion, const char *suffix,
                          rules_fixture_opts opts)
{
    FILE *file = open_fixture(dir, name);
    if (!file)
        return -1;

    const char *table_tech = strcmp(second_id, "TechB") == 0 ? "TechB" : "TechA";
    size_t fac_slots = expansion ? SMAC_RULES_EXP_FACILITY_SLOTS
                                 : SMAC_RULES_BASE_FACILITY_SLOTS;
    size_t proj_slots = expansion ? SMAC_RULES_EXP_PROJECT_SLOTS
                                  : SMAC_RULES_BASE_PROJECT_SLOTS;
    int written = fprintf(file,
        "#RULES\n"
        "3, ; comment, with, many, commas\n"
        "%s, ; tech rule\n"
        "%s"
        "#WORLDSIZE\n"
        "1\n"
        "%s"
        "#TECHNOLOGY\n"
        "First Tech, TechA, 1, 2, 3, 4, %s, None, 00000000 ; note, with, commas\n"
        "Second Tech, %s, 4, 3, 2, 1, %s, None, 00000000\n"
        "#CHASSIS\n"
        "Frame,M1, Frame2,M1, Def1,M2, Def2,M1, 1, %s, 0, 0, 1, 1, None, Off1,M2, Off2,M1,\n"
        "#REACTORS\n"
        "Power, Pwr, 1, None\n"
        "#WEAPONS\n"
        "Tool, Tl, 1, 0, 1, 0, None\n"
        "%s"
        "#DEFENSES\n"
        "Shield, Sh, 1, 0, 1, None\n"
        "#ABILITIES\n"
        "Option, 1, %s, , 0101, Option part1,part2\n"
        "#UNITS\n"
        "%u\n"
        "Prototype, %s, %s, %s, 0, 1, 0, TechA, 0, %s\n"
        "#FACILITIES\n"
        "Building, 4, 1, TechA, None, First part, second part\n"
        "CommaFac, 4, 1, TechA, None, A, 1, 2, 3, 4, 5,\n",
        table_tech, opts.extra_rule ? opts.extra_rule : "",
        opts.bad_world ? opts.bad_world : "SizeOne, 24, 48\n",
        preq, second_id, second_preq, opts.chassis_triad ? opts.chassis_triad : "0",
        opts.extra_weapon ? opts.extra_weapon : "",
        table_tech, unit_count, opts.unit_chassis ? opts.unit_chassis : "Frame",
        opts.unit_weapon ? opts.unit_weapon : "Tool",
        opts.unit_defense ? opts.unit_defense : "Shield",
        opts.unit_bits ? opts.unit_bits : "0000");
    for (size_t i = 2; written >= 0 && i < fac_slots; ++i)
        written = fprintf(file, "Fac%zu, 4, 1, TechA, None, Desc\n", i);
    if (written >= 0) {
        if (opts.project_row && opts.project_row[0])
            written = fputs(opts.project_row, file);
        else
            written = fprintf(file,
                "Project, 20, 0, %s, None, Project; text, 1, 2, 3, 4, 5, ; note, x\n",
                table_tech);
    }
    if (written >= 0)
        written = fprintf(file,
            "ProjSemi, 20, 0, %s, None, p1,p2,p3,p4,p5,p6; part7, 1, 2, 3, 4, 5, ; note, 9, 8, 7, 6, 5\n",
            table_tech);
    if (written >= 0)
        written = fprintf(file,
            "ProjSemi2, 20, 0, %s, None, p1; p2, 1, 2, 3, 4, 5, ; note, 9, 8, 7, 6, 5 ; second\n",
            table_tech);
    for (size_t i = fac_slots + 3u; written >= 0 && i < fac_slots + proj_slots; ++i)
        written = fprintf(file, "Proj%zu, 20, 0, %s, None, Proj desc, 1, 2, 3, 4, 5,\n",
                          i, table_tech);
    if (written >= 0)
        written = fprintf(file, "%s#TERRAIN\n%s",
                          opts.extra_fac ? opts.extra_fac : "",
                          opts.terrain_row ? opts.terrain_row :
                          "Order0, None, Sea0, Disable, 4, Cmd0, f, F\n");
    for (size_t i = 1; written >= 0 && i < 19u; ++i)
        written = fprintf(file, "Order%zu, TechA, Sea%zu, None, 4, Cmd, x, X\n", i, i);
    if (written >= 0)
        written = fprintf(file,
                          "Order19, None, Sea19, Disable, 8, Cmd19, ?, ?, (editor note)\n"
                          "#RESOURCEINFO\n%s",
                          opts.resource_row ? opts.resource_row : "Res0, 1, 2, 3, 0\n");
    for (size_t i = 1; written >= 0 && i < 5u; ++i)
        written = fprintf(file, "Res%zu, 1, 1, 1, 0\n", i);
    if (written >= 0)
        written = fputs("Res5, 1, *, *, 0, note\n", file);
    for (size_t i = 6; written >= 0 && i < 9u; ++i)
        written = fprintf(file, "Res%zu, 2, 1, 1, 0\n", i);
    if (written >= 0)
        written = fputs("#WORLDBUILDER\n", file);
    for (size_t i = 0; written >= 0 && i < 25u; ++i)
        written = fputs("10, ; wb note\n", file);
    if (written >= 0)
        written = fprintf(file, "3,6,12,18,24 ; ratios\n36 ; islands\n%s#TIMECONTROLS\n",
                          opts.wb_extra ? opts.wb_extra : "");
    for (size_t i = 0; written >= 0 && i < 6u; ++i)
        written = fprintf(file, "TC%zu, 0, 1, 2, 3, 4, 5, 6,\n", i);
    if (written >= 0)
        written = fprintf(file, "#CITIZENS\n%s",
                          opts.citizen_row ? opts.citizen_row :
                          "Spec0, Spec0s, TechA, None, 3, 0, 2, 0000101\n");
    for (size_t i = 1; written >= 0 && i < 7u; ++i)
        written = fprintf(file, "Spec%zu, Specs%zu, TechA, None, 1, 1, 0, 0000000\n", i, i);
    for (size_t i = 0; written >= 0 && i < 3u; ++i)
        written = fprintf(file, "Folk%zu, Folks%zu,\n", i, i);
    if (written >= 0)
        written = fprintf(file,
                          "#SOCIO\n"
                          "ECONOMY, EFFIC, SUPPORT, TALENT, MORALE, POLICE, GROWTH, PLANET, PROBE, INDUSTRY, RESEARCH\n"
                          "ECONOMY, EFFIC, SUPPORT, TALENT, MORALE, POLICE, GROWTH, PLANET, PROBE, INDUSTRY, RESEARCH\n"
                          "Politics, Economics, Values, Future Society\n"
                          "Frontier, None\nPolice State, None\nDemocracy, None\n"
                          "Fundamentalist, None\nSimple, None\n"
                          "%s"
                          "Planned, None\nGreen, None\nSurvival, None\nPower, None\n"
                          "Knowledge, None\nWealth, None\nNone, None\nCybernetic, None\n"
                          "Eudaimonic, None\nThought Control, None\n"
                          "#DIFF\n%s",
                          opts.socio_row ? opts.socio_row :
                          "Free Market, TechA, ++ECONOMY, ---PLANET, -----POLICE\n",
                          opts.diff_row ? opts.diff_row : "Level0,\n");
    for (size_t i = 1; written >= 0 && i < 6u; ++i)
        written = fprintf(file, "Level%zu,\n", i);
    for (size_t i = 6; written >= 0 && i < 14u; ++i)
        written = fprintf(file, "Adj%zu\n", i);
    if (written >= 0)
        written = fprintf(file, "#PROPOSALS\nPropOne, None, DescOne\n"
                          "#NATURAL\n%sSiteTwo, Two\n#FACTIONS\n%s, FAC1\n%s",
                          opts.natural_row ? opts.natural_row : "SiteOne, One\n",
                          faction_stem,
                          opts.extra_faction ? opts.extra_faction : "");
    if (written >= 0 && expansion)
        written = fputs("#NEWFACTIONS\nfac2, FAC2\n", file);
    if (written >= 0 && suffix)
        written = fputs(suffix, file);
    int closed = fclose(file);
    return written < 0 || closed != 0 ? -1 : 0;
}

static int write_rules(int dir, const char *name, const char *preq,
                       const char *second_id, const char *second_preq,
                       unsigned unit_count, const char *faction_stem,
                       int expansion, const char *suffix)
{
    return write_rules_ex(dir, name, preq, second_id, second_preq, unit_count,
                          faction_stem, expansion, suffix, (rules_fixture_opts){0});
}

static int write_faction_full(int dir, const char *name, const char *key,
                              const char *tech, const char *mod, const char *value,
                              const char *extra_mods, const char *favored,
                              const char *aversion, int extra_line)
{
    FILE *file = open_fixture(dir, name);
    if (!file)
        return -1;
    int written = fprintf(file,
        "#%s\n"
        "Group, Member, Members, F, 1, Leader, F, 0, 0, 0, 0, 0\n"
        "TECH, %s, %s, %s%s%s\n"
        "%s\n"
        "%s\n"
        "Adj1, Adj2,\n"
        "Aide1, Aide2, Place\n",
        key, tech, mod, value, extra_mods ? ", " : "",
        extra_mods ? extra_mods : "",
        favored ? favored : "Economics, Green, PLANET",
        aversion ? aversion : "Politics, Democratic, nil");
    for (size_t i = 6u; written >= 0 && i < SMAC_RULES_FACTION_SECTION_LINES; ++i)
        written = fputs("Text\n", file);
    if (written >= 0 && extra_line)
        written = fputs("Extra, 1\n", file);
    if (written >= 0)
        written = fputs("#BASES\nBaseOne\nBaseTwo\n#END\n", file);
    int closed = fclose(file);
    return written < 0 || closed != 0 ? -1 : 0;
}

static int write_faction_ex(int dir, const char *name, const char *key,
                            const char *tech, const char *mod, const char *value,
                            const char *extra_mods, int extra_line)
{
    return write_faction_full(dir, name, key, tech, mod, value, extra_mods,
                              NULL, NULL, extra_line);
}

static int write_faction(int dir, const char *name, const char *key,
                         const char *tech, const char *number)
{
    return write_faction_ex(dir, name, key, tech, "TECH", number, NULL, 0);
}

static int test_rules_synthetic_sandbox(void)
{
    static const struct {
        const char *preq;
        const char *second_id;
        unsigned unit_count;
        const char *stem;
        const char *mod_tech;
        const char *mod_number;
    } invalid[] = {
        {"",           "TechB", 1u, "fac1",    "TechA",      "1"},
        {"NoSuchTech", "TechB", 1u, "fac1",    "TechA",      "1"},
        {"None",       "TechA", 1u, "fac1",    "TechA",      "1"},
        {"TechB",      "TechB", 2u, "fac1",    "TechA",      "1"},
        {"TechB",      "TechB", 1u, "missing", "TechA",      "1"},
        {"TechB",      "TechB", 1u, "fac1",    "NoSuchTech", "1"},
        {"TechB",      "TechB", 1u, "fac1",    "TechA",      "0"},
        {"TechA",      "TechB", 1u, "fac1",    "TechA",      "1"},
        {"None",      "none",  1u, "fac1",    "TechA",      "1"},
        {"None",      "disable", 1u, "fac1",  "TechA",      "1"},
        {"None", "123", 1u, "fac1", "TechA", "1"},
    };
    static const struct {
        const char *faction_file;
        const char *rules_file;
        const char *stem;
        const char *mod;
        const char *value;
    } invalid_mods[] = {
        {"fac_emp.txt", "r_fac_emp.txt", "fac_emp", "SOCIAL", ""},
        {"fac_bogus.txt", "r_fac_bogus.txt", "fac_bogus", "BOGUS", "1"},
        {"fac_bs1.txt", "r_fac_bs1.txt", "fac_bs1", "SOCIAL", "+-EFFIC"},
        {"fac_bs2.txt", "r_fac_bs2.txt", "fac_bs2", "SOCIAL", "+BAD"},
        {"fac_bint.txt", "r_fac_bint.txt", "fac_bint", "ENERGY", "nope"},
        {"f_f0.txt", "r_f0.txt", "f_f0", "FACILITY", "0"},
        {"f_f39.txt", "r_f39.txt", "f_f39", "FACILITY", "39"},
        {"f_ff.txt", "r_ff.txt", "f_ff", "FREEFAC", "99"},
        {"f_uneg.txt", "r_uneg.txt", "f_uneg", "UNIT", "-1"},
        {"f_u1.txt", "r_u1.txt", "f_u1", "UNIT", "1"},
        {"f_a1.txt", "r_a1.txt", "f_a1", "FREEABIL", "1"},
    };
    static const struct {
        const char *faction_file;
        const char *rules_file;
        const char *stem;
        const char *favored;
        const char *aversion;
    } invalid_prefs[] = {
        {"fp_cat.txt", "r_fp_cat.txt", "fp_cat", "BogusCat, Green, PLANET", "Politics, Democratic, nil"},
        {"fp_mis.txt", "r_fp_mis.txt", "fp_mis", "Economics, Democratic, PLANET", "Politics, Democratic, nil"},
        {"fp_nil.txt", "r_fp_nil.txt", "fp_nil", "Economics, Green, nil", "Politics, Democratic, nil"},
    };
    static const char suffix[] = "/smac-rules-XXXXXX";
    const char *tmp = NULL;
    char cwd[PATH_MAX];
    char *root = NULL;
    int created = 0;
    int dir = -1;
    smac_vfs *vfs = NULL;
    smac_rules base = {0};
    smac_rules expansion = {0};
    smac_rules rejected = {0};
    smac_rules reuse = {0};
    int result = 1;

#ifdef SMAC_TEST_SCRATCH_DIR
    if (!is_disallowed_tmp(SMAC_TEST_SCRATCH_DIR))
        tmp = SMAC_TEST_SCRATCH_DIR;
#endif
    if (!tmp) {
        const char *env_tmp = getenv("TMPDIR");
        if (!is_disallowed_tmp(env_tmp))
            tmp = env_tmp;
    }
    if (!tmp) {
        const char *cwd_tmp = getcwd(cwd, sizeof(cwd));
        if (!is_disallowed_tmp(cwd_tmp))
            tmp = cwd_tmp;
    }
    SCHECK(tmp != NULL);
    char *real_tmp = realpath(tmp, NULL);
    int tmp_ok = !is_disallowed_tmp(real_tmp);
    if (!tmp_ok)
        free(real_tmp);
    SCHECK(tmp_ok);
    size_t root_size = strlen(real_tmp) + sizeof(suffix);
    root = malloc(root_size);
    if (root)
        snprintf(root, root_size, "%s%s", real_tmp, suffix);
    free(real_tmp);
    SCHECK(root != NULL);
    SCHECK(mkdtemp(root) != NULL);
    created = 1;
    dir = open(root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    SCHECK(dir >= 0);

    SCHECK(write_faction(dir, "fac1.txt", "FAC1", "TechA", "1") == 0);
    SCHECK(write_faction_ex(dir, "fac2.txt", "FAC2", "TechB", "TECH", "1",
                            "SOCIAL, +EFFIC, IMMUNITY, EFFIC, "
                            "IMPUNITY, CYBERNETIC, ENERGY, 1"
                            ", FACILITY, 1, FREEFAC, 2, UNIT, 0, FREEABIL, 0", 0) == 0);
    SCHECK(write_rules(dir, "r_base.txt", "TechB", "TechB", "None",
                       1u, "fac1", 0, NULL) == 0);
    SCHECK(write_rules(dir, "r_exp.txt", "TechB", "TechB", "None",
                       1u, "fac1", 1, NULL) == 0);
    vfs = smac_vfs_open(root, NULL);
    SCHECK(vfs != NULL);
    SCHECK(smac_rules_load(vfs, "r_base.txt", &base) == 0);
    SCHECK(base.is_expansion == 0 && smac_rules_validate(&base) == 0);
    SCHECK(base.terrain_count == 20u);
    SCHECK(base.terrain[0].turns == 4 && base.terrain[0].sea_preq_idx == SMAC_PREQ_DISABLE);
    SCHECK(base.resource_count == 9u);
    SCHECK(base.resources[5].minerals == SMAC_RESOURCE_IGNORED);
    SCHECK(base.has_worldbuilder == 1);
    SCHECK(base.worldbuilder.continent_ratios[4] == 24);
    SCHECK(base.time_control_count == 6u);
    SCHECK(base.citizen_count == 10u);
    SCHECK(base.citizens[0].is_specialist == 1 && base.citizens[0].flags == 5u &&
           base.citizens[7].is_specialist == 0);
    SCHECK(base.socio_model_count == 16u);
    SCHECK(base.socio_models[5].category_idx == 1 && base.socio_models[5].slot_idx == 1 &&
           base.socio_models[5].deltas[0] == 2 && base.socio_models[5].deltas[7] == -3 &&
           base.socio_models[5].deltas[5] == -5);
    SCHECK(base.diff_levels[0][0] != '\0');
    SCHECK(base.diff_adjectives[7][0] != '\0');
    SCHECK(base.natural_landmark_count == 2u);
    SCHECK(base.proposal_count == 1u);
    base.citizens[0].preq_idx = SMAC_PREQ_NONE;
    SCHECK(smac_rules_validate(&base) != 0);
    base.citizens[0].preq_idx = 0;
    SCHECK(smac_rules_validate(&base) == 0);
    base.socio_models[5].deltas[5] = -6;
    SCHECK(smac_rules_validate(&base) != 0);
    base.socio_models[5].deltas[5] = -5;
    SCHECK(smac_rules_validate(&base) == 0);
    SCHECK(base.tech_count == 2u && smac_rules_find_tech(&base, "TechA") == 0 &&
           smac_rules_find_tech(&base, "TechB") == 1);
    SCHECK(strcmp(base.techs[0].preq1_id, "TechB") == 0 &&
           base.techs[0].preq1_idx == 1);
    SCHECK(base.rule_count == 2u &&
           base.rules[0].col_count == 1u && base.rules[0].is_num[0] == 1u &&
           base.rules[0].values[0] == 3 &&
           base.rules[1].col_count == 1u && base.rules[1].is_num[0] == 0u &&
           strcmp(base.rules[1].raw[0], "TechB") == 0);
    SCHECK(base.ability_count == 1u && base.abilities[0].abbrev[0] == '\0' &&
           base.abilities[0].flags == 5u &&
           strcmp(base.abilities[0].desc, "Option part1,part2") == 0);
    SCHECK(base.unit_count == 1u && base.units[0].preq_idx == 0);
    base.units[0].preq_idx = SMAC_PREQ_NONE;
    SCHECK(smac_rules_validate(&base) != 0);
    base.units[0].preq_idx = 0;
    base.units[0].ability_bits = 2u;
    SCHECK(smac_rules_validate(&base) != 0);
    base.units[0].ability_bits = 0u;
    char saved_ch = base.factions[0].formal_name[0];
    base.factions[0].formal_name[0] = '\0';
    SCHECK(smac_rules_validate(&base) != 0);
    base.factions[0].formal_name[0] = saved_ch;
    SCHECK(smac_rules_validate(&base) == 0);
    SCHECK(base.facility_count == 71u);
    SCHECK(base.facilities[0].is_project == 0 &&
           strcmp(base.facilities[0].desc, "First part, second part") == 0);
    SCHECK(base.facilities[1].is_project == 0 &&
           strcmp(base.facilities[1].desc, "A, 1, 2, 3, 4, 5,") == 0);
    SCHECK(base.facilities[38].is_project == 1 &&
           strcmp(base.facilities[38].desc, "Project; text") == 0);
    for (size_t i = 0; i < 5u; ++i)
        SCHECK(base.facilities[38].ai[i] == (int32_t)i + 1);
    SCHECK(base.facilities[39].is_project == 1 &&
           strcmp(base.facilities[39].desc, "p1,p2,p3,p4,p5,p6; part7") == 0);
    for (size_t i = 0; i < 5u; ++i)
        SCHECK(base.facilities[39].ai[i] == (int32_t)i + 1);
    SCHECK(base.facilities[40].is_project == 1 &&
           strcmp(base.facilities[40].desc, "p1; p2") == 0);
    for (size_t i = 0; i < 5u; ++i)
        SCHECK(base.facilities[40].ai[i] == (int32_t)i + 1);
    SCHECK(base.faction_count == 1u && base.factions[0].base_name_count == 2u &&
           base.factions[0].mod_count == 2u);
    SCHECK(strcmp(base.factions[0].mods[0].kind, "TECH") == 0 &&
           strcmp(base.factions[0].mods[0].value, "TechA") == 0 &&
           strcmp(base.factions[0].mods[1].kind, "TECH") == 0 &&
           strcmp(base.factions[0].mods[1].value, "1") == 0);
    SCHECK(strcmp(base.factions[0].favored.category, "Economics") == 0 &&
           strcmp(base.factions[0].favored.model, "Green") == 0 &&
           strcmp(base.factions[0].favored.emphasis, "PLANET") == 0);
    SCHECK(strcmp(base.factions[0].aversion.category, "Politics") == 0 &&
           strcmp(base.factions[0].aversion.model, "Democratic") == 0 &&
           strcmp(base.factions[0].aversion.emphasis, "nil") == 0);
    saved_ch = base.factions[0].favored.model[0];
    base.factions[0].favored.model[0] = 'X';
    int invalid_model_result = smac_rules_validate(&base);
    base.factions[0].favored.model[0] = saved_ch;
    SCHECK(invalid_model_result != 0);
    SCHECK(smac_rules_validate(&base) == 0);

    SCHECK(smac_rules_load(vfs, "r_exp.txt", &expansion) == 0);
    SCHECK(expansion.is_expansion == 1 && smac_rules_validate(&expansion) == 0);
    SCHECK(expansion.facility_count == 133u &&
           expansion.facilities[68].is_project == 0 &&
           expansion.facilities[69].is_project == 1 &&
           strcmp(expansion.facilities[69].desc, "Project; text") == 0);
    SCHECK(expansion.facilities[70].is_project == 1 &&
           strcmp(expansion.facilities[70].desc, "p1,p2,p3,p4,p5,p6; part7") == 0);
    SCHECK(expansion.facilities[71].is_project == 1 &&
           strcmp(expansion.facilities[71].desc, "p1; p2") == 0);
    SCHECK(expansion.faction_count == 2u &&
           strcmp(expansion.factions[1].section_key, "FAC2") == 0 &&
           expansion.factions[1].base_name_count == 2u &&
           expansion.factions[1].mod_count == 10u);
    SCHECK(smac_rules_load(vfs, "r_base.txt", &reuse) == 0);
    SCHECK(smac_rules_load(vfs, "r_exp.txt", &reuse) == 0);
    SCHECK(reuse.is_expansion == 1 && reuse.faction_count == 2u);
    SCHECK(smac_rules_load(vfs, "missing.txt", &reuse) != 0);
    SCHECK(reuse.is_expansion == 1 && reuse.faction_count == 2u &&
           smac_rules_validate(&reuse) == 0);
    smac_vfs_close(vfs);
    vfs = NULL;

    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        SCHECK(write_rules(dir, "r_base.txt", invalid[i].preq,
                           invalid[i].second_id, "None", invalid[i].unit_count,
                           invalid[i].stem, 0, NULL) == 0);
        SCHECK(write_faction(dir, "fac1.txt", "FAC1", invalid[i].mod_tech,
                             invalid[i].mod_number) == 0);
        vfs = smac_vfs_open(root, NULL);
        SCHECK(vfs != NULL);
        int load_result = smac_rules_load(vfs, "r_base.txt", &rejected);
        if (load_result == 0)
            fprintf(stderr, "Invalid fixture %zu loaded successfully\n", i + 1u);
        SCHECK(load_result != 0);
        smac_rules_free(&rejected);
        rejected = (smac_rules){0};
        smac_vfs_close(vfs);
        vfs = NULL;
    }
    SCHECK(write_faction(dir, "fac1.txt", "FAC1", "TechA", "1") == 0);
    SCHECK(write_rules(dir, "r_base.txt", "TechB", "TechB", "None",
                       1u, "fac1", 0, "#RULES\n4\n") == 0);
    SCHECK(write_rules(dir, "r_cycle.txt", "TechB", "TechB", "TechA",
                       1u, "fac1", 0, NULL) == 0);
    SCHECK(write_faction_ex(dir, "fac_24.txt", "FAC1", "TechA", "TECH", "1",
                            NULL, 1) == 0);
    SCHECK(write_rules(dir, "r_fac24.txt", "TechB", "TechB", "None",
                       1u, "fac_24", 0, NULL) == 0);
    for (size_t i = 0; i < sizeof(invalid_mods) / sizeof(invalid_mods[0]); ++i) {
        SCHECK(write_faction_ex(dir, invalid_mods[i].faction_file, "FAC1", "TechA",
                                invalid_mods[i].mod, invalid_mods[i].value, NULL, 0) == 0);
        SCHECK(write_rules(dir, invalid_mods[i].rules_file, "TechB", "TechB", "None",
                           1u, invalid_mods[i].stem, 0, NULL) == 0);
    }
    for (size_t i = 0; i < sizeof(invalid_prefs) / sizeof(invalid_prefs[0]); ++i) {
        SCHECK(write_faction_full(dir, invalid_prefs[i].faction_file, "FAC1", "TechA",
                                  "TECH", "1", NULL, invalid_prefs[i].favored,
                                  invalid_prefs[i].aversion, 0) == 0);
        SCHECK(write_rules(dir, invalid_prefs[i].rules_file, "TechB", "TechB", "None",
                           1u, invalid_prefs[i].stem, 0, NULL) == 0);
    }
    static const struct {
        const char *name;
        rules_fixture_opts opts;
    } malformed[] = {
        {"r_badp1.txt", {.project_row =
            "BadProj, 20, 0, TechB, None, Text, 1, 2, bad, 4, 5,\n"}},
        {"r_badp2.txt", {.project_row =
            "BadProj, 20, 0, TechB, None, Text, 1, 2, bad, 4, 5\n"}},
        {"r_badp3.txt", {.project_row =
            "BadProj, 20, 0, TechB, None, Text, 1, 2, bad, 4, 5, ; note, 9, 8, 7, 6, 5\n"}},
        {"r_badp4.txt", {.project_row =
            "BadProj, 20, 0, TechB, None, Text, 1, 2, bad, 4, 5, ; note, 9, 8, 7, 6, 5 ; second\n"}},
        {"r_bad_amb.txt", {.project_row =
            "BadAmb, 20, 0, TechB, None, X, 1, 2, 3, 4, 5; foo, 6, 7, 8, 9, 10,\n"}},
        {"r_bad_ws.txt", {.bad_world = "SizeBad, 24 ; note, 48\n"}},
        {"r_badf.txt", {.extra_fac = "Extra, 4, 1, TechA, None, Extra desc\n"}},
        {"r_dup_wp.txt", {.extra_weapon = "Tool2, Tl, 2, 0, 2, 0, None\n"}},
        {"r_bad_r0.txt", {.extra_rule = "999999999999\n"}},
        {"r_bad_r1.txt", {.extra_rule = "3, 999999999999\n"}},
        {"r_bad_r2.txt", {.extra_rule = "3, TechB\n"}},
        {"r_badc.txt", {.unit_chassis = "NoChassis"}},
        {"r_badw.txt", {.unit_weapon = "NoWeapon"}},
        {"r_badd.txt", {.unit_defense = "NoDefense"}},
        {"r_bad_triad_hi.txt", {.chassis_triad = "3"}},
        {"r_bad_triad_lo.txt", {.chassis_triad = "-1"}},
        {"r_dup_fac.txt", {.extra_faction = "fac1, FAC1\n"}},
        {"r_bad_ubil.txt", {.unit_bits = "0010"}},
        {"r_bad_terrain.txt", {.terrain_row = "Order0, None, Sea0, Disable, -1, Cmd0, f, F\n"}},
        {"r_bad_resource.txt", {.resource_row = "Res0, 1, bad, 3, 0\n"}},
        {"r_extra_wb.txt", {.wb_extra = "99\n"}},
        {"r_bad_citizen.txt", {.citizen_row = "Spec0, Spec0s, TechA, None, 1, 0, 0\n"}},
        {"r_bad_socio_slot.txt", {.socio_row = "Democracy, None\n"}},
        {"r_bad_socio_delta.txt", {.socio_row = "Free Market, TechA, ------POLICE\n"}},
        {"r_bad_diff.txt", {.diff_row = "   \n"}},
        {"r_bad_natural.txt", {.natural_row = "OnlyOne\n"}},
    };
    for (size_t i = 0; i < sizeof(malformed) / sizeof(malformed[0]); ++i)
        SCHECK(write_rules_ex(dir, malformed[i].name, "TechB", "TechB", "None",
                              1u, "fac1", 0, NULL, malformed[i].opts) == 0);
    vfs = smac_vfs_open(root, NULL);
    SCHECK(vfs != NULL);
    SCHECK(smac_rules_load(vfs, "r_base.txt", &rejected) != 0);
    smac_rules_free(&rejected);
    rejected = (smac_rules){0};
    SCHECK(smac_rules_load(vfs, "r_cycle.txt", &rejected) != 0);
    smac_rules_free(&rejected);
    rejected = (smac_rules){0};
    SCHECK(smac_rules_load(vfs, "r_fac24.txt", &rejected) != 0);
    smac_rules_free(&rejected);
    rejected = (smac_rules){0};
    for (size_t i = 0; i < sizeof(invalid_mods) / sizeof(invalid_mods[0]); ++i) {
        int load_result = smac_rules_load(vfs, invalid_mods[i].rules_file, &rejected);
        if (load_result == 0)
            fprintf(stderr, "Invalid fixture %s loaded successfully\n",
                    invalid_mods[i].rules_file);
        SCHECK(load_result != 0);
    }
    for (size_t i = 0; i < sizeof(invalid_prefs) / sizeof(invalid_prefs[0]); ++i) {
        SCHECK(smac_rules_load(vfs, invalid_prefs[i].rules_file, &rejected) != 0);
        smac_rules_free(&rejected);
        rejected = (smac_rules){0};
    }
    for (size_t i = 0; i < sizeof(malformed) / sizeof(malformed[0]); ++i) {
        int load_result = smac_rules_load(vfs, malformed[i].name, &rejected);
        if (load_result == 0)
            fprintf(stderr, "Invalid fixture %s loaded successfully\n", malformed[i].name);
        SCHECK(load_result != 0);
    }
    smac_vfs_close(vfs);
    vfs = NULL;
    result = 0;

cleanup:
    smac_rules_free(&reuse);
    smac_rules_free(&rejected);
    smac_rules_free(&expansion);
    smac_rules_free(&base);
    if (vfs)
        smac_vfs_close(vfs);
    if (dir >= 0) {
        if (remove_dir_contents(dir, 0u) != 0) {
            fprintf(stderr, "Could not remove contents of rules sandbox %s\n", root);
            result = 1;
        }
        close(dir);
    }
    if (created && rmdir(root) != 0) {
        fprintf(stderr, "Could not remove rules sandbox %s\n", root);
        result = 1;
    }
    free(root);
    return result;
}

static int test_rules_owner(void)
{
    const char *owner_dir = getenv("SMAC_OWNER_DIR");
    if (!owner_dir || !owner_dir[0])
        return 0;

    smac_rules base = {0};
    smac_rules expansion = {0};
    smac_vfs *vfs = smac_vfs_open(owner_dir, NULL);
    int result = 1;

    SCHECK(vfs != NULL);
    SCHECK(smac_rules_load(vfs, "alpha.txt", &base) == 0);
    SCHECK(base.is_expansion == 0 && base.rule_count == 70u &&
           base.world_size_count == 5u && base.tech_count == 89u &&
           base.chassis_count == 9u && base.reactor_count == 4u &&
           base.weapon_count == 21u && base.defense_count == 10u &&
           base.ability_count == 24u && base.unit_count == 14u &&
           base.facility_count == 71u && base.faction_count == 7u);
    SCHECK(base.terrain_count == 20u && base.resource_count == 9u &&
           base.has_worldbuilder == 1 && base.time_control_count == 6u &&
           base.citizen_count == 10u && base.socio_model_count == 16u &&
           base.natural_landmark_count == 14u && base.proposal_count == 11u);
    SCHECK(base.resources[5].minerals == SMAC_RESOURCE_IGNORED);
    SCHECK(base.socio_models[5].deltas[0] == 2 && base.socio_models[5].deltas[7] == -3 &&
           base.socio_models[5].deltas[5] == -5);
    SCHECK(base.facilities[37].is_project == 0 && base.facilities[38].is_project == 1);
    SCHECK(smac_rules_validate(&base) == 0);
    for (size_t i = 0; i < base.faction_count; ++i)
        SCHECK(base.factions[i].base_name_count > 0u);

    SCHECK(smac_rules_load(vfs, "alphax.txt", &expansion) == 0);
    SCHECK(expansion.is_expansion == 1 && expansion.rule_count == 72u &&
           expansion.world_size_count == 5u && expansion.tech_count == 89u &&
           expansion.chassis_count == 9u && expansion.reactor_count == 4u &&
           expansion.weapon_count == 26u && expansion.defense_count == 14u &&
           expansion.ability_count == 29u && expansion.unit_count == 23u &&
           expansion.facility_count == 133u && expansion.faction_count == 14u);
    SCHECK(expansion.terrain_count == 20u && expansion.resource_count == 9u &&
           expansion.has_worldbuilder == 1 && expansion.time_control_count == 6u &&
           expansion.citizen_count == 10u && expansion.socio_model_count == 16u &&
           expansion.natural_landmark_count == 16u && expansion.proposal_count == 11u);
    SCHECK(expansion.facilities[68].is_project == 0 &&
           expansion.facilities[69].is_project == 1);
    SCHECK(smac_rules_validate(&expansion) == 0);
    for (size_t i = 0; i < expansion.faction_count; ++i)
        SCHECK(expansion.factions[i].base_name_count > 0u);
    result = 0;

cleanup:
    smac_rules_free(&expansion);
    smac_rules_free(&base);
    if (vfs)
        smac_vfs_close(vfs);
    return result;
}

int main(void)
{
    int result = 1;

    SCHECK(strcmp(smac_fmt_component(), "fmt") == 0);
    SCHECK(strcmp(smac_rules_component(), "rules") == 0);
    result = test_txt_parser();
    result |= test_rules_synthetic_sandbox();
    result |= test_rules_owner();

cleanup:
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
