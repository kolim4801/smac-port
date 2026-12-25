/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

#include <inttypes.h>
#include <stdio.h>

static const char *const proposals[SMAC_PROPOSAL_COUNT] = {
    "Elect Planetary Governor", "Supreme Leader", "Salvage Unity Core",
    "Global Trade Pact", "Repeal Trade Pact", "Launch Solar Shade",
    "Increase Solar Shade", "Melt Polar Caps", "Repeal Charter",
    "Reinstate Charter"
};

enum { COUNCIL_MAX_SCROLL = SMAC_PROPOSAL_COUNT - SMAC_UI_COUNCIL_VISIBLE_ROWS };

static int council_faction_valid(const smac_world *w, uint8_t fac)
{
    return fac > 0 && fac < SMAC_SIM_MAX_FACTIONS && w->factions[fac].active;
}

static const char *council_faction_name(const smac_world *w, uint8_t fac)
{
    if (!council_faction_valid(w, fac)) return "None";
    const smac_sim_faction *f = &w->factions[fac];
    if (f->formal_name[0]) return f->formal_name;
    return f->file_stem[0] ? f->file_stem : "Unnamed faction";
}

static int council_election(const smac_council_state *s)
{
    return s->proposal_idx <= SMAC_PROPOSAL_SUPREME_LEADER;
}

static int council_button_count(const smac_council_state *s)
{
    return !s->session_active || council_election(s) ? 4 : 5;
}

static void clamp_council_list(smac_ui_state *ui)
{
    if (ui->council_cursor >= SMAC_PROPOSAL_COUNT)
        ui->council_cursor = SMAC_PROPOSAL_COUNT - 1;
    if (ui->council_scroll > COUNCIL_MAX_SCROLL)
        ui->council_scroll = COUNCIL_MAX_SCROLL;
    if (ui->council_cursor < ui->council_scroll)
        ui->council_scroll = ui->council_cursor;
    else if (ui->council_cursor >= ui->council_scroll + SMAC_UI_COUNCIL_VISIBLE_ROWS)
        ui->council_scroll = ui->council_cursor - SMAC_UI_COUNCIL_VISIBLE_ROWS + 1;
}

static void scroll_council_list(smac_ui_state *ui, int dir)
{
    int scroll = ui->council_scroll + dir;
    if (scroll < 0 || scroll > COUNCIL_MAX_SCROLL) return;
    ui->council_scroll = (uint8_t)scroll;
    if (ui->council_cursor < scroll)
        ui->council_cursor = (uint8_t)scroll;
    else if (ui->council_cursor >= scroll + SMAC_UI_COUNCIL_VISIBLE_ROWS)
        ui->council_cursor = (uint8_t)(scroll + SMAC_UI_COUNCIL_VISIBLE_ROWS - 1);
}

void smac_ui_open_council(smac_ui_state *ui, const smac_world *w)
{
    ui->screen = SMAC_UI_SCREEN_COUNCIL;
    ui->council_focus_zone = w->council.session_active ? 1 : 0;
    ui->council_cursor = ui->council_scroll = ui->council_btn_idx = 0;
}

static int close_council(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MAP;
    return 1;
}

static int council_status(smac_ui_state *ui, const char *message)
{
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", message);
    return 1;
}

static int council_action(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt)
{
    const smac_council_state *s = &w->council;
    int btn = ui->council_btn_idx;
    int was_active = s->session_active;

    if (btn == council_button_count(s) - 1) return close_council(ui);
    if (!was_active) {
        if (btn < 2) {
            scroll_council_list(ui, btn == 0 ? -1 : 1);
            return 1;
        }
        if (smac_world_convene_council(w, ui->council_cursor) != 0)
            return council_status(ui, "Cannot convene council");
    } else {
        const uint8_t votes[] = {
            council_election(s) ? s->candidate_a : 1,
            council_election(s) ? s->candidate_b : 2,
            0, 3
        };
        if (smac_world_cast_council_vote(w, votes[btn]) != 0)
            return council_status(ui, "Cannot cast vote");
    }

    if (w->victory_type && !w->game_continued) {
        smac_ui_enter_ending(ui, w, seats_opt);
        return 1;
    }
    if (s->session_active) {
        if (was_active) return council_status(ui, "Vote recorded");
        ui->council_focus_zone = 1;
        ui->council_btn_idx = 0;
        return council_status(ui, "Council convened");
    }
    clamp_council_list(ui);
    if (w->council_defied_mask) return council_status(ui, "Supreme Leader defied");
    return council_status(ui, s->last_passed ? "Proposal passed" : "Proposal defeated");
}

static int select_council_pointer(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                  const smac_ui_layout *lay, int btn_count,
                                  int32_t x, int32_t y)
{
    if (!w->council.session_active) {
        for (int row = 0; row < SMAC_UI_COUNCIL_VISIBLE_ROWS; ++row) {
            int proposal = ui->council_scroll + row;
            if (proposal >= SMAC_PROPOSAL_COUNT ||
                !smac_ui_rect_contains(&lay->council_rows[row], x, y)) continue;
            ui->council_focus_zone = 0;
            ui->council_cursor = (uint8_t)proposal;
            return 1;
        }
    }
    for (int btn = 0; btn < btn_count; ++btn) {
        if (!smac_ui_rect_contains(&lay->council_btns[btn], x, y)) continue;
        ui->council_focus_zone = 1;
        ui->council_btn_idx = (uint8_t)btn;
        return council_action(ui, w, seats_opt);
    }
    return 0;
}

static int handle_council_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                                 const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui || !w || !lay || !ev) return 0;
    if (!council_faction_valid(w, w->active_faction)) return close_council(ui);
    int active = w->council.session_active;
    int btn_count = council_button_count(&w->council);
    if (!active) clamp_council_list(ui);
    if (ui->council_btn_idx >= btn_count) ui->council_btn_idx = (uint8_t)(btn_count - 1);

    switch (ev->cmd) {
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK: case SMAC_CMD_MENU:
        return close_council(ui);
    case SMAC_CMD_CONTEXT:
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        ui->council_focus_zone ^= 1;
        return 1;
    case SMAC_CMD_ZOOM_IN: case SMAC_CMD_ZOOM_OUT:
        if (!active) scroll_council_list(ui, ev->cmd == SMAC_CMD_ZOOM_IN ? -1 : 1);
        return 1;
    case SMAC_CMD_PAN:
        if (!active && ev->dy != 0.0f)
            scroll_council_list(ui, ev->dy > 0.0f ? -1 : 1);
        return 1;
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN:
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT: {
        int vertical = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_DOWN;
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        if (ui->council_focus_zone == 0 && vertical && !active) {
            int cursor = ui->council_cursor + (ev->cmd == SMAC_CMD_CURSOR_UP ? -1 : 1);
            if (cursor >= 0 && cursor < SMAC_PROPOSAL_COUNT) {
                ui->council_cursor = (uint8_t)cursor;
                clamp_council_list(ui);
            }
        } else if (ui->council_focus_zone == 1 && !vertical) {
            int dir = ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
            ui->council_btn_idx = (uint8_t)((ui->council_btn_idx + btn_count + dir) % btn_count);
        }
        return 1;
    }
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer)
            return select_council_pointer(ui, w, seats_opt, lay, btn_count,
                                          (int32_t)ev->x, (int32_t)ev->y);
        if (ui->council_focus_zone == 0) {
            ui->council_focus_zone = 1;
            ui->council_btn_idx = active ? 0 : 2;
            return 1;
        }
        return council_action(ui, w, seats_opt);
    default:
        return 0;
    }
}

void smac_ui_render_council(const smac_ui_state *ui, const smac_world *w,
                            const smac_ui_layout *lay, smac_iso_assets *assets,
                            uint32_t *fb, unsigned vw, unsigned vh)
{
    static const char *const convene_buttons[] = {"Prev", "Next", "Convene", "Close"};
    static const char *const election_buttons[] = {"A", "B", "Abstain", "Close"};
    static const char *const policy_buttons[] = {"Yea", "Nay", "Abstain", "Veto", "Close"};
    const smac_council_state *s = &w->council;
    const char *const *buttons = !s->session_active ? convene_buttons :
        (council_election(s) ? election_buttons : policy_buttons);
    smac_ui_rect panel = lay->council_panel;
    uint8_t fac = w->active_faction;
    char label[2 * SMAC_RULES_MAX_NAME + 64];

    if (panel.w <= 0 || panel.h <= 0) return;
    smac_ui_draw_tower_chrome(assets, fb, vw, vh, panel);
    int32_t header_h = lay->council_rows[0].y - panel.y - 8;
    smac_ui_rect header = {panel.x + 20, panel.y + 3, panel.w - 40,
        smac_ui_text_height(assets, SMAC_ISO_FONT_UI, vw, vh, 16)};
    int32_t line_max = (lay->council_rows[0].y - header.y - 1) / 2;
    if (header.h > line_max) header.h = line_max;
    if (assets && header_h >= 12) {
        int32_t art_w = header_h < header.w / 6 ? header_h : header.w / 6;
        smac_ui_rect art = {header.x + header.w - art_w, panel.y + 4, art_w, header_h};
        if (assets->council_emblem.rgba) {
            smac_ui_draw_sprite_fit(fb, vw, vh, &assets->council_emblem, art);
            header.w -= art_w + 4;
            art.x -= art_w + 4;
        }
        uint8_t portrait_fac = council_faction_valid(w, s->governor_faction)
            ? s->governor_faction : fac;
        if (council_faction_valid(w, portrait_fac)) {
            const smac_iso_sprite *portrait = assets->active_portrait_flc.rgba &&
                assets->active_portrait_faction == portrait_fac
                ? &assets->active_portrait_flc : &assets->faction_art[portrait_fac].portrait_council;
            if (portrait->rgba) {
                smac_ui_draw_panel(fb, vw, vh, art, 0x09131EFFu, 0x314E2CFFu);
                smac_ui_draw_sprite_fit(fb, vw, vh, portrait,
                    (smac_ui_rect){art.x + 2, art.y + 2, art.w - 4, art.h - 4});
                header.w -= art_w + 4;
            }
        }
    }
    snprintf(label, sizeof label, "Votes %" PRId32 "  Governor: %s  Trade: %s  Charter: %s",
             smac_world_council_votes(w, fac), council_faction_name(w, s->governor_faction),
             s->global_trade_pact ? "On" : "Off", s->charter_repealed ? "Repealed" : "In force");
    smac_ui_draw_label_color(assets, fb, vw, vh, header, label, 0, 0x8EAAD8FFu);

    if (!s->session_active) {
        snprintf(label, sizeof label, "Planetary Council: Select Proposal");
    } else {
        const char *proposal = s->proposal_idx < SMAC_PROPOSAL_COUNT ?
            proposals[s->proposal_idx] : "Unknown proposal";
        if (council_election(s))
            snprintf(label, sizeof label, "%s: %s vs %s", proposal,
                     council_faction_name(w, s->candidate_a),
                     council_faction_name(w, s->candidate_b));
        else
            snprintf(label, sizeof label, "%s", proposal);
    }
    header.y += header.h;
    smac_ui_draw_label_color(assets, fb, vw, vh, header, label, 0, 0x8EAAD8FFu);

    if (!s->session_active) {
        for (int row = 0; row < SMAC_UI_COUNCIL_VISIBLE_ROWS; ++row) {
            int proposal = ui->council_scroll + row;
            if (proposal >= SMAC_PROPOSAL_COUNT) break;
            int available = smac_world_can_convene_council(w, fac, (uint8_t)proposal);
            int selected = ui->council_cursor == proposal;
            snprintf(label, sizeof label, "[%s] %s", available ? "OK" : "--", proposals[proposal]);
            smac_ui_rect rect = lay->council_rows[row];
            smac_ui_draw_panel(fb, vw, vh, rect, selected ? 0x7694CEFFu : 0x09131EFFu,
                               selected && ui->council_focus_zone == 0 ? 0xC6DCFCFFu : selected ? 0x344272FFu : 0x314E2CFFu);
            smac_ui_rect label_rect = {rect.x + 4, rect.y, rect.w - 8, rect.h};
            smac_ui_draw_label_color(assets, fb, vw, vh, label_rect, label, 0, selected ? 0x050910FFu : 0xB6D8E8FFu);
        }
    } else {
        int32_t votes[SMAC_SIM_MAX_FACTIONS] = {0};
        int64_t total_votes = 0;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS; ++f) {
            if (!(s->eligible_mask & (1u << f)) || !council_faction_valid(w, f)) continue;
            votes[f] = smac_world_council_votes(w, f);
            total_votes += votes[f];
        }
        int row = 0;
        for (uint8_t f = 1; f < SMAC_SIM_MAX_FACTIONS && row < SMAC_UI_COUNCIL_VISIBLE_ROWS; ++f) {
            unsigned bit = 1u << f;
            if (!(s->eligible_mask & bit) || !council_faction_valid(w, f)) continue;
            smac_ui_rect rect = lay->council_rows[row++];
            smac_ui_draw_panel(fb, vw, vh, rect, 0x09131EFFu, 0x314E2CFFu);
            int32_t portrait_w = rect.h > 6 ? (rect.h - 6) * 96 / 115 : 0;
            smac_ui_rect portrait = {rect.x + 4, rect.y + 3, portrait_w, rect.h - 6};
            if (assets)
                smac_ui_draw_sprite_fit(fb, vw, vh, &assets->faction_art[f].portrait_council,
                                         portrait);
            int32_t swatch_x = portrait.x + portrait_w + 3;
            uint32_t color = (smac_iso_faction_color_ex(assets, f, SMAC_ISO_COLOR_PRIMARY) << 8) | 255u;
            smac_iso_draw_rect(fb, vw, vh, swatch_x, rect.y + 3, 4, rect.h - 6, color);
            rect.w -= swatch_x + 11 - rect.x;
            rect.x = swatch_x + 11;
            /* Reserve the tally so a long faction name cannot hide vote status. */
            int32_t tally_w = rect.w / 2;
            if (tally_w > 190) tally_w = 190;
            smac_ui_rect tally = {rect.x + rect.w - tally_w, rect.y, tally_w, rect.h};
            rect.w -= tally_w + 4;
            if (total_votes > 0 && rect.w >= 144 && rect.h >= 8) {
                int32_t bar_w = rect.w / 3;
                if (bar_w > 72) bar_w = 72;
                smac_ui_rect bar = {rect.x + rect.w - bar_w, rect.y + (rect.h - 6) / 2,
                                    bar_w, 6};
                smac_ui_draw_panel(fb, vw, vh, bar, 0x162334FFu, 0x44647AFFu);
                int32_t fill = (int32_t)((int64_t)(bar.w - 2) * votes[f] / total_votes);
                if (fill == 0 && votes[f] > 0) fill = 1;
                smac_iso_draw_rect(fb, vw, vh, bar.x + 1, bar.y + 1, fill, bar.h - 2, color);
                rect.w -= bar.w + 6;
            }
            smac_ui_draw_label(assets, fb, vw, vh, rect, council_faction_name(w, f), 0);
            snprintf(label, sizeof label, "%" PRId32 " votes [%s]",
                     votes[f], (s->voted_mask & bit) ? "Voted" : "Pending");
            smac_ui_draw_label_color(assets, fb, vw, vh, tally, label, 0,
                                     (s->voted_mask & bit) ? 0xBCE4C4FFu : 0xE8CD87FFu);
        }
    }
    int btn_count = council_button_count(s);
    for (int btn = 0; btn < btn_count; ++btn)
        smac_ui_draw_button(assets, fb, vw, vh, lay->council_btns[btn], buttons[btn],
                            ui->council_focus_zone == 1 && ui->council_btn_idx == btn);
}

int smac_ui_handle_council_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
    const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui) return 0;
    const unsigned old[] = {ui->council_focus_zone, ui->council_cursor, ui->council_btn_idx};
    int result = handle_council_event(ui, w, seats_opt, lay, ev);
    if (old[0] != ui->council_focus_zone || old[1] != ui->council_cursor || old[2] != ui->council_btn_idx)
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
    return result;
}
