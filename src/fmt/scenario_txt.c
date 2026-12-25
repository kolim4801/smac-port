/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/scenario_txt.h"
#include "fmt/txt.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int is_blank(unsigned char c)
{
    return c == ' ' || c == '\t';
}

static unsigned char ascii_lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + ('a' - 'A')) : c;
}

static int is_key_char(unsigned char c)
{
    c = ascii_lower(c);
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

static int matches(const char *start, const char *end, const char *word)
{
    while (*word != '\0') {
        if (start == end || ascii_lower((unsigned char)*start) !=
                            (unsigned char)*word)
            return 0;
        ++start;
        ++word;
    }
    return 1;
}

static int is_ignored_directive(const char *start, const char *end)
{
    static const char *const words[] = {
        "itemlist", "x", "y", "default", "width", "height",
        "bold", "wave", "flick", "end"
    };
    for (size_t i = 0; i < sizeof words / sizeof words[0]; ++i) {
        if (matches(start, end, words[i])) {
            const char *tail = start + strlen(words[i]);
            if (tail == end || is_blank((unsigned char)*tail) || *tail == ':')
                return 1;
        }
    }
    return 0;
}

static void copy_trimmed(char *out, size_t cap, const char *start,
                         const char *end)
{
    while (start < end && is_blank((unsigned char)*start))
        ++start;
    while (end > start && is_blank((unsigned char)end[-1]))
        --end;
    size_t n = (size_t)(end - start);
    if (n >= cap)
        n = cap - 1u;
    memcpy(out, start, n);
    out[n] = '\0';
}

static int parse_width(const char *start, const char *end, int32_t *out)
{
    while (start < end && is_blank((unsigned char)*start))
        ++start;
    if (start == end || !((*start >= '0' && *start <= '9') ||
                          *start == '+' || *start == '-'))
        return -1;
    size_t n = (size_t)(end - start);
    char *text = malloc(n + 1u);
    if (text == NULL)
        return -1;
    memcpy(text, start, n);
    text[n] = '\0';
    char *tail;
    errno = 0;
    long value = strtol(text, &tail, 10);
    int valid = tail != text && errno != ERANGE &&
                value >= INT32_MIN && value <= INT32_MAX;
    while (is_blank((unsigned char)*tail))
        ++tail;
    valid = valid && (*tail == '\0' || *tail == ';');
    free(text);
    if (!valid)
        return -1;
    *out = (int32_t)value;
    return 0;
}

static int append_body(smac_dialog_entry *entry, const char *start,
                        const char *end)
{
    char text[SMAC_DIALOG_BODY_MAX_BYTES + 1];
    size_t n = entry->body_len;
    if (n > 0u)
        memcpy(text, entry->body, n);
    char separator = '\0';
    if (*start == '^') {
        ++start;
        if (n > 0u)
            separator = '\n';
    } else if (n > 0u && text[n - 1u] != '\n' && text[n - 1u] != ' ') {
        separator = ' ';
    }
    if (separator != '\0') {
        if (n == SMAC_DIALOG_BODY_MAX_BYTES)
            return -1;
        text[n++] = separator;
    }
    while (start < end) {
        char c = *start++;
        if (c == '^') {
            if (n == 0u)
                continue;
            c = '\n';
        }
        if (n == SMAC_DIALOG_BODY_MAX_BYTES)
            return -1;
        text[n++] = c;
    }
    text[n] = '\0';
    char *body = realloc(entry->body, n + 1u);
    if (body == NULL)
        return -1;
    memcpy(body, text, n + 1u);
    entry->body = body;
    entry->body_len = n;
    return 0;
}

void smac_dialog_script_free(smac_dialog_script *script)
{
    if (script == NULL)
        return;
    for (size_t i = 0; i < script->entry_count; ++i)
        free(script->entries[i].body);
    free(script->entries);
    memset(script, 0, sizeof *script);
}

int smac_dialog_script_parse(const uint8_t *data, size_t len,
                             smac_dialog_script *out)
{
    if (out == NULL || len > SMAC_TXT_MAX_FILE_BYTES ||
        (len > 0u && (data == NULL || memchr(data, '\0', len) != NULL)))
        return -1;
    smac_dialog_script tmp = {0};
    size_t offset = 0;
    size_t cur_idx = SIZE_MAX;
    size_t capacity = 0;
    while (offset < len) {
        const char *start = (const char *)data + offset;
        const char *end = memchr(start, '\n', len - offset);
        if (end != NULL) {
            offset += (size_t)(end - start) + 1u;
            if (end > start && end[-1] == '\r')
                --end;
        } else {
            end = (const char *)data + len;
            offset = len;
        }
        if (start == end)
            continue;
        if (*start == '#') {
            const char *p = start + 1;
            if (p < end && *p == '#')
                continue;
            while (p < end && is_blank((unsigned char)*p))
                ++p;
            if (p < end && *p == ';')
                break;
            if (is_ignored_directive(p, end))
                continue;
            if (matches(p, end, "xs") && end - p > 2 &&
                is_blank((unsigned char)p[2])) {
                if (cur_idx != SIZE_MAX &&
                    parse_width(p + 2, end, &tmp.entries[cur_idx].width_hint) != 0)
                    goto fail;
                continue;
            }
            if (matches(p, end, "caption") &&
                (end - p == 7 || is_blank((unsigned char)p[7]))) {
                if (cur_idx != SIZE_MAX)
                    copy_trimmed(tmp.entries[cur_idx].caption,
                                 SMAC_DIALOG_CAPTION_BYTES, p + 7, end);
                continue;
            }
            if (matches(p, end, "button") && end - p > 6 &&
                is_blank((unsigned char)p[6])) {
                if (cur_idx != SIZE_MAX) {
                    smac_dialog_entry *entry = &tmp.entries[cur_idx];
                    if (entry->button_count < SMAC_DIALOG_MAX_BUTTONS)
                        copy_trimmed(entry->buttons[entry->button_count++],
                                     SMAC_DIALOG_BUTTON_BYTES, p + 6, end);
                }
                continue;
            }
            p = start + 1;
            const char *key = p;
            while (p < end && is_key_char((unsigned char)*p))
                ++p;
            size_t key_len = (size_t)(p - key);
            while (p < end && is_blank((unsigned char)*p))
                ++p;
            if (key_len == 0u || (p < end && *p != ';'))
                continue;
            if (key_len >= SMAC_DIALOG_KEY_BYTES ||
                tmp.entry_count >= SMAC_DIALOG_MAX_SECTIONS)
                goto fail;
            if (tmp.entry_count == capacity) {
                size_t next = capacity == 0u ? 8u : capacity * 2u;
                smac_dialog_entry *entries =
                    realloc(tmp.entries, next * sizeof *entries);
                if (entries == NULL)
                    goto fail;
                tmp.entries = entries;
                capacity = next;
            }
            cur_idx = tmp.entry_count++;
            smac_dialog_entry *entry = &tmp.entries[cur_idx];
            memset(entry, 0, sizeof *entry);
            memcpy(entry->key, key, key_len);
            continue;
        }
        if (cur_idx == SIZE_MAX || *start == ';')
            continue;
        if (append_body(&tmp.entries[cur_idx], start, end) != 0)
            goto fail;
    }
    smac_dialog_script_free(out);
    *out = tmp;
    return 0;

fail:
    smac_dialog_script_free(&tmp);
    return -1;
}

const smac_dialog_entry *smac_dialog_script_find(const smac_dialog_script *script,
                                                 const char *key)
{
    if (script == NULL || key == NULL)
        return NULL;
    for (size_t i = 0; i < script->entry_count; ++i)
        if (smac_txt_ieq(script->entries[i].key, key))
            return &script->entries[i];
    return NULL;
}

const smac_dialog_entry *smac_dialog_script_find_scenario_msg(
    const smac_dialog_script *script, smac_scenario_msg_kind kind)
{
    static const char *const keys[SMAC_SCEN_MSG_COUNT] = {
        "INTRO", "OBJECTIVES", "SCENARIOWARNING", "SCENTIMELIMIT",
        "SCENTIMEWIN", "SCENTIMELOSS", "SUDDENDEATH", "SUDDENDEATH0"
    };
    if ((unsigned int)kind >= SMAC_SCEN_MSG_COUNT)
        return NULL;
    return smac_dialog_script_find(script, keys[kind]);
}

int smac_dialog_format_text(const char *tmpl, const smac_dialog_vars *vars,
                            char *out, size_t out_cap)
{
    static const char *const names[] = {
        "title", "name", "faction", "date", "year", "num"
    };
    static const unsigned int limits[] = {4, 4, 4, 5, 4, 5};
    if (tmpl == NULL || out == NULL || out_cap == 0u)
        return -1;
    const char *end = tmpl + strlen(tmpl);
    size_t used = 0;
    while (tmpl < end) {
        const char *replacement = NULL;
        char number[32];
        size_t consumed = 1;
        if (*tmpl == '$') {
            for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i) {
                size_t n = strlen(names[i]);
                const char *p = tmpl + 1;
                if (!matches(p, end, names[i]) || (size_t)(end - p) <= n)
                    continue;
                p += n;
                if (*p < '0' || *p > '9' ||
                    (unsigned int)(*p - '0') >= limits[i] ||
                    is_key_char((unsigned char)p[1]))
                    continue;
                size_t index = (size_t)(*p - '0');
                consumed = n + 2u;
                replacement = "";
                if (i >= 4u) {
                    int32_t value = vars == NULL ? 0 :
                        (i == 4u ? vars->year[index] : vars->num[index]);
                    (void)snprintf(number, sizeof number, "%d", (int)value);
                    replacement = number;
                } else if (vars != NULL) {
                    switch (i) {
                    case 0: replacement = vars->title[index]; break;
                    case 1: replacement = vars->name[index]; break;
                    case 2: replacement = vars->faction[index]; break;
                    case 3: replacement = vars->date[index]; break;
                    default: break;
                    }
                    if (replacement == NULL)
                        replacement = "";
                }
                break;
            }
        }
        if (replacement != NULL) {
            while (*replacement != '\0' && used < out_cap - 1u)
                out[used++] = *replacement++;
        } else if (used < out_cap - 1u) {
            out[used++] = *tmpl;
        }
        tmpl += consumed;
    }
    out[used] = '\0';
    return 0;
}
