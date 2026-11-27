/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_TXT_H
#define SMAC_FMT_TXT_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_TXT_MAX_FILE_BYTES = 8u * 1024u * 1024u,
    SMAC_TXT_MAX_SECTIONS = 256u,
    SMAC_TXT_MAX_SECTION_LINES = 4096u,
    SMAC_TXT_MAX_TOTAL_LINES = 16384u
};

typedef struct {
    char *name;
    char **lines;
    size_t line_count;
} smac_txt_section;

typedef struct {
    smac_txt_section *sections;
    size_t section_count;
} smac_txt_doc;

/*
 * *out must be zero-initialized ({0}) or contain a previously parsed
 * smac_txt_doc. On success, frees any allocations owned by *out before
 * installing the new document. On error, leaves *out unchanged.
 * Rejects embedded NUL, bare '\r', and input larger than 8 MiB. Strips '\r'
 * from CRLF endings.
 * A column-zero #<name> (matching [A-Za-z0-9_]+) starts a new section when
 * followed only by optional ASCII spaces/tabs and an optional ;... comment.
 * A column-zero #<name> with arguments separated from the name by an ASCII
 * space or tab is preserved as a body line in the current section (e.g.,
 * dialog/layout directives #xs and #caption) and rejected before any section.
 * Rejects malformed column-zero headers, including bare #, #!BAD, and a
 * #<name> immediately followed by anything other than ASCII space/tab or
 * ';' (e.g., #BAD!NAME). Treats lines starting at column zero with "# ",
 * "##", or "#;" as comments. Ignores lines whose first non-space/tab
 * character is ';'.
 * Preserves mid-line ';' in descriptions.
 * Enforces the section and line caps above.
 */
int smac_txt_parse(const uint8_t *buf, size_t len, smac_txt_doc *out);

void smac_txt_free(smac_txt_doc *doc);

/* Looks up a section by name using ASCII case-insensitive comparison. */
const smac_txt_section *smac_txt_find_section(const smac_txt_doc *doc,
                                             const char *name);

/*
 * Splits on ',' into fields stored in scratch, preserving empty fields and
 * trimming leading and trailing ASCII spaces and tabs from each field.
 * Returns the field count, or 0 for invalid arguments or insufficient capacity.
 */
size_t smac_txt_split_csv(const char *line, char *scratch, size_t scratch_cap,
                          const char **fields, size_t max_fields);

/*
 * Strips an optional trailing '; ...' inline comment from the numeric field.
 * Rejects empty, non-integer, and out-of-range values.
 */
int smac_txt_parse_i32(const char *field, int32_t *out);

/* Parses 1 to 32 '0' or '1' characters MSB-first into *out. */
int smac_txt_parse_bin_u32(const char *field, uint32_t *out);

/* Tests ASCII case-insensitive string equality. */
int smac_txt_ieq(const char *a, const char *b);

#endif
