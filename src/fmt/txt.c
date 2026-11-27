/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "txt.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

static int is_blank(unsigned char ch)
{
    return ch == ' ' || ch == '\t';
}

static int is_digit(unsigned char ch)
{
    return ch >= '0' && ch <= '9';
}

static unsigned char ascii_lower(unsigned char ch)
{
    if (ch >= 'A' && ch <= 'Z')
        return (unsigned char)(ch + ('a' - 'A'));
    return ch;
}

static int is_name_char(unsigned char ch)
{
    unsigned char lower = ascii_lower(ch);
    return (lower >= 'a' && lower <= 'z') || is_digit(ch) || ch == '_';
}

static void trim_blanks(const char **start, const char **end)
{
    while (*start < *end && is_blank((unsigned char)**start))
        ++*start;
    while (*end > *start && is_blank((unsigned char)(*end)[-1]))
        --*end;
}

static char *copy_text(const char *start, size_t len)
{
    char *copy = malloc(len + 1u);
    if (copy != NULL) {
        memcpy(copy, start, len);
        copy[len] = '\0';
    }
    return copy;
}

int smac_txt_ieq(const char *a, const char *b)
{
    if (a == NULL || b == NULL)
        return 0;
    while (*a != '\0' && ascii_lower((unsigned char)*a) ==
                         ascii_lower((unsigned char)*b)) {
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

void smac_txt_free(smac_txt_doc *doc)
{
    if (doc == NULL)
        return;
    for (size_t i = 0; i < doc->section_count; ++i) {
        smac_txt_section *section = &doc->sections[i];
        for (size_t j = 0; j < section->line_count; ++j)
            free(section->lines[j]);
        free(section->lines);
        free(section->name);
    }
    free(doc->sections);
    memset(doc, 0, sizeof *doc);
}

int smac_txt_parse(const uint8_t *buf, size_t len, smac_txt_doc *out)
{
    size_t sec_caps[SMAC_TXT_MAX_SECTIONS] = {0};
    size_t sections_cap = 0;
    size_t total_lines = 0;
    size_t offset = 0;

    if (out == NULL || len > SMAC_TXT_MAX_FILE_BYTES ||
        (len > 0u && (buf == NULL || memchr(buf, '\0', len) != NULL)))
        return -1;

    smac_txt_doc tmp = {0};

    while (offset < len) {
        const char *start = (const char *)buf + offset;
        const char *end = memchr(start, '\n', len - offset);
        int has_lf = end != NULL;
        if (end != NULL)
            offset += (size_t)(end - start) + 1u;
        else {
            end = start + (len - offset);
            offset = len;
        }
        if (has_lf && end > start && end[-1] == '\r')
            --end;
        if (end > start && memchr(start, '\r', (size_t)(end - start)) != NULL)
            goto error;

        if (start < end && *start == '#') {
            const char *name = start + 1;
            const char *name_end = name;
            const char *tail;

            while (name_end < end && is_name_char((unsigned char)*name_end))
                ++name_end;
            if (name_end == name) {
                if (name < end &&
                    (*name == '#' || *name == ';' || is_blank((unsigned char)*name)))
                    continue;
                goto error;
            }
            tail = name_end;
            while (tail < end && is_blank((unsigned char)*tail))
                ++tail;
            if (tail == end || *tail == ';') {
                if (tmp.section_count >= SMAC_TXT_MAX_SECTIONS)
                    goto error;

                if (tmp.section_count == sections_cap) {
                    size_t cap = sections_cap ? sections_cap * 2u : 8u;
                    smac_txt_section *sections =
                        realloc(tmp.sections, cap * sizeof *sections);
                    if (sections == NULL)
                        goto error;
                    tmp.sections = sections;
                    sections_cap = cap;
                }
                smac_txt_section *section = &tmp.sections[tmp.section_count++];
                *section = (smac_txt_section){0};
                section->name = copy_text(name, (size_t)(name_end - name));
                if (section->name == NULL)
                    goto error;
                continue;
            }
            if (tail == name_end)
                goto error;
        }

        trim_blanks(&start, &end);
        if (start == end || *start == ';')
            continue;
        if (tmp.section_count == 0u || total_lines >= SMAC_TXT_MAX_TOTAL_LINES)
            goto error;

        size_t index = tmp.section_count - 1u;
        smac_txt_section *section = &tmp.sections[index];
        if (section->line_count >= SMAC_TXT_MAX_SECTION_LINES)
            goto error;
        if (section->line_count == sec_caps[index]) {
            size_t cap = sec_caps[index] ? sec_caps[index] * 2u : 8u;
            char **lines = realloc(section->lines, cap * sizeof *lines);
            if (lines == NULL)
                goto error;
            section->lines = lines;
            sec_caps[index] = cap;
        }
        char *line = copy_text(start, (size_t)(end - start));
        if (line == NULL)
            goto error;
        section->lines[section->line_count++] = line;
        ++total_lines;
    }
    smac_txt_free(out);
    *out = tmp;
    return 0;

error:
    smac_txt_free(&tmp);
    return -1;
}

const smac_txt_section *smac_txt_find_section(const smac_txt_doc *doc,
                                             const char *name)
{
    if (doc == NULL || doc->sections == NULL || name == NULL)
        return NULL;
    for (size_t i = 0; i < doc->section_count; ++i) {
        if (smac_txt_ieq(doc->sections[i].name, name))
            return &doc->sections[i];
    }
    return NULL;
}

size_t smac_txt_split_csv(const char *line, char *scratch, size_t scratch_cap,
                          const char **fields, size_t max_fields)
{
    size_t count = 0;
    size_t len;
    char *next;

    if (line == NULL || scratch == NULL || fields == NULL || max_fields == 0u)
        return 0;
    len = strlen(line);
    if (len >= scratch_cap)
        return 0;
    memmove(scratch, line, len + 1u);
    next = scratch;
    do {
        char *comma = strchr(next, ',');
        const char *start = next;
        const char *end = comma != NULL ? comma : scratch + len;

        if (count == max_fields)
            return 0;
        trim_blanks(&start, &end);
        scratch[end - scratch] = '\0';
        fields[count++] = start;
        next = comma != NULL ? comma + 1 : NULL;
    } while (next != NULL);
    return count;
}

static const char *numeric_end(const char *field)
{
    const char *comment = strchr(field, ';');
    return comment != NULL ? comment : field + strlen(field);
}

int smac_txt_parse_i32(const char *field, int32_t *out)
{
    char tmp[64];
    char *parsed_end;
    const char *end;
    const char *digit;
    size_t len;
    long value;

    if (field == NULL || out == NULL)
        return -1;
    end = numeric_end(field);
    trim_blanks(&field, &end);
    len = (size_t)(end - field);
    if (len == 0u || len >= sizeof tmp)
        return -1;
    digit = field;
    if (*digit == '+' || *digit == '-')
        ++digit;
    if (digit == end)
        return -1;
    for (; digit < end; ++digit) {
        if (!is_digit((unsigned char)*digit))
            return -1;
    }
    memcpy(tmp, field, len);
    tmp[len] = '\0';
    errno = 0;
    value = strtol(tmp, &parsed_end, 10);
    if (errno != 0 || parsed_end == tmp || *parsed_end != '\0' ||
        value < INT32_MIN || value > INT32_MAX)
        return -1;
    *out = (int32_t)value;
    return 0;
}

int smac_txt_parse_bin_u32(const char *field, uint32_t *out)
{
    const char *end;
    uint32_t value = 0;

    if (field == NULL || out == NULL)
        return -1;
    end = numeric_end(field);
    trim_blanks(&field, &end);
    if (end == field || end - field > 32)
        return -1;
    for (; field < end; ++field) {
        if (*field != '0' && *field != '1')
            return -1;
        value = (value << 1) | (uint32_t)(*field - '0');
    }
    *out = value;
    return 0;
}
