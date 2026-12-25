/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_SCENARIO_TXT_H
#define SMAC_FMT_SCENARIO_TXT_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_DIALOG_MAX_SECTIONS = 2048,
    SMAC_DIALOG_MAX_BUTTONS = 8,
    SMAC_DIALOG_KEY_BYTES = 48,
    SMAC_DIALOG_CAPTION_BYTES = 96,
    SMAC_DIALOG_BUTTON_BYTES = 64,
    SMAC_DIALOG_BODY_MAX_BYTES = 8192
};

typedef enum smac_scenario_msg_kind {
    SMAC_SCEN_MSG_INTRO = 0,
    SMAC_SCEN_MSG_OBJECTIVES,
    SMAC_SCEN_MSG_WARNING,
    SMAC_SCEN_MSG_TIME_LIMIT,
    SMAC_SCEN_MSG_TIME_WIN,
    SMAC_SCEN_MSG_TIME_LOSS,
    SMAC_SCEN_MSG_SUDDEN_DEATH,
    SMAC_SCEN_MSG_SUDDEN_DEATH_ALT,
    SMAC_SCEN_MSG_COUNT
} smac_scenario_msg_kind;

typedef struct {
    char key[SMAC_DIALOG_KEY_BYTES];
    int32_t width_hint;
    char caption[SMAC_DIALOG_CAPTION_BYTES];
    char buttons[SMAC_DIALOG_MAX_BUTTONS][SMAC_DIALOG_BUTTON_BYTES];
    size_t button_count;
    char *body;
    size_t body_len;
} smac_dialog_entry;

typedef struct {
    smac_dialog_entry *entries;
    size_t entry_count;
} smac_dialog_script;

typedef struct {
    const char *title[4];
    const char *name[4];
    const char *faction[4];
    const char *date[5];
    int32_t year[4];
    int32_t num[5];
} smac_dialog_vars;

/* Initialize *out to zero or a previously parsed script. Errors preserve *out. */
int smac_dialog_script_parse(const uint8_t *data, size_t len,
                             smac_dialog_script *out);
void smac_dialog_script_free(smac_dialog_script *script);
const smac_dialog_entry *smac_dialog_script_find(const smac_dialog_script *script,
                                                 const char *key);
const smac_dialog_entry *smac_dialog_script_find_scenario_msg(
    const smac_dialog_script *script, smac_scenario_msg_kind kind);
int smac_dialog_format_text(const char *tmpl, const smac_dialog_vars *vars,
                            char *out, size_t out_cap);

#endif
