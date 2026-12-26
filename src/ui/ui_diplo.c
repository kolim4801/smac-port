/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum { EC_STEP_COUNT = 5, MAP_MODE_COUNT = 4, TECH_LIMIT = 128 };

static const int32_t k_ec[EC_STEP_COUNT] = {0, 25, 50, 100, 200};
static const char *const k_offers[SMAC_OFFER_COUNT] = {
    [SMAC_OFFER_TRUCE] = "Truce", [SMAC_OFFER_TREATY] = "Treaty",
    [SMAC_OFFER_PACT] = "Pact", [SMAC_OFFER_TRADE] = "Trade",
    [SMAC_OFFER_GIFT] = "Gift", [SMAC_OFFER_DEMAND] = "Demand",
    [SMAC_OFFER_DEMAND_WITHDRAW] = "Demand Withdrawal", [SMAC_OFFER_SURRENDER] = "Surrender"
};

static int faction_valid(const smac_world *w, uint8_t fac)
{
    return fac > 0 && fac < SMAC_SIM_MAX_FACTIONS && w->factions[fac].active;
}

static uint8_t collect_contacts(const smac_world *w, uint8_t fac,
                                uint8_t out[SMAC_SIM_MAX_FACTIONS])
{
    uint8_t count = 0;
    for (uint8_t other = 1; other < SMAC_SIM_MAX_FACTIONS; ++other) {
        if (other != fac && w->factions[other].active && !w->factions[other].eliminated &&
            (smac_world_diplo_flags(w, fac, other) & SMAC_DIPLO_COMMLINK))
            out[count++] = other;
    }
    return count;
}

static uint8_t clamped_cursor(uint8_t cursor, uint8_t count)
{
    if (!count) return 0;
    return cursor < count ? cursor : (uint8_t)(count - 1);
}

uint8_t smac_ui_diplo_target(const smac_ui_state *ui, const smac_world *w)
{
    uint8_t contacts[SMAC_SIM_MAX_FACTIONS];
    uint8_t count = collect_contacts(w, w->active_faction, contacts);
    return count ? contacts[clamped_cursor(ui->diplo_fac_cursor, count)] : 0;
}

static void reset_draft(smac_ui_state *ui)
{
    ui->diplo_offer_kind = SMAC_OFFER_TREATY;
    ui->diplo_give_ec_step = ui->diplo_want_ec_step = ui->diplo_maps_mode = 0;
    ui->diplo_give_tech = ui->diplo_want_tech = -1;
}

static void select_contact(smac_ui_state *ui, uint8_t cursor)
{
    if (ui->diplo_fac_cursor == cursor) return;
    ui->diplo_fac_cursor = cursor;
    reset_draft(ui);
}

static const smac_diplo_offer *find_offer(const smac_world *w, uint8_t from, uint8_t to)
{
    for (size_t i = 0; i < SMAC_SIM_MAX_OFFERS; ++i) {
        const smac_diplo_offer *o = &w->offers[i];
        if (o->active && o->from_faction == from && o->to_faction == to) return o;
    }
    return NULL;
}

void smac_ui_open_diplo(smac_ui_state *ui, const smac_world *w)
{
    if (!ui || !w || !faction_valid(w, w->active_faction)) return;
    uint8_t fac = w->active_faction;
    ui->screen = SMAC_UI_SCREEN_DIPLO;
    ui->diplo_focus_zone = ui->diplo_fac_cursor = ui->diplo_param_row = ui->diplo_btn_idx = 0;
    reset_draft(ui);

    uint8_t contacts[SMAC_SIM_MAX_FACTIONS];
    uint8_t count = collect_contacts(w, fac, contacts);
    for (uint8_t i = 0; i < count; ++i) {
        if (find_offer(w, contacts[i], fac)) {
            ui->diplo_fac_cursor = i;
            break;
        }
    }
}

static int wrap(int value, int count, int dir)
{
    return (value + count + dir) % count;
}

static uint8_t offer_kind(uint8_t kind)
{
    return kind >= SMAC_OFFER_TRUCE && kind <= SMAC_OFFER_SURRENDER ? kind : SMAC_OFFER_TREATY;
}

static uint8_t ec_step(uint8_t step)
{
    return step < EC_STEP_COUNT ? step : 0;
}

static int tech_count(const smac_world *w)
{
    size_t count = w->rules ? w->rules->tech_count : 0;
    return count < TECH_LIMIT ? (int)count : TECH_LIMIT;
}

static int16_t valid_tech(const smac_world *w, uint8_t from, uint8_t to, int16_t tech)
{
    if (tech >= 0 && tech < tech_count(w) &&
        smac_world_faction_has_tech(w, from, tech) && !smac_world_faction_has_tech(w, to, tech))
        return tech;
    return -1;
}

static int16_t cycle_tech(const smac_world *w, uint8_t from, uint8_t to, int16_t tech, int dir)
{
    int count = tech_count(w);
    if (tech < -1 || tech >= count) tech = -1;
    do {
        tech = (int16_t)(wrap(tech + 1, count + 1, dir) - 1);
    } while (tech >= 0 && valid_tech(w, from, to, tech) < 0);
    return tech;
}

static int diplo_status(smac_ui_state *ui, const char *message)
{
    if (!strncmp(message, "Cannot ", 7) || !strncmp(message, "No ", 3) ||
        !strcmp(message, "Proposal unavailable") || !strcmp(message, "Respond to incoming offer first"))
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_INVALID_CMD);
    snprintf(ui->status_msg, sizeof ui->status_msg, "%s", message);
    return 1;
}

static int cycle_param(smac_ui_state *ui, const smac_world *w, uint8_t fac,
                       uint8_t target, int dir)
{
    if (!target) return 1;
    if (find_offer(w, target, fac)) return diplo_status(ui, "Respond to incoming offer first");
    switch (ui->diplo_param_row) {
    case 0:
        ui->diplo_offer_kind = (uint8_t)(1 + wrap(offer_kind(ui->diplo_offer_kind) - 1,
                                                SMAC_OFFER_SURRENDER, dir));
        break;
    case 1: {
        int step = ec_step(ui->diplo_give_ec_step);
        do {
            step = wrap(step, EC_STEP_COUNT, dir);
        } while (step && k_ec[step] > w->factions[fac].energy_credits);
        ui->diplo_give_ec_step = (uint8_t)step;
        break;
    }
    case 2:
        ui->diplo_want_ec_step = (uint8_t)wrap(ec_step(ui->diplo_want_ec_step), EC_STEP_COUNT, dir);
        break;
    case 3:
        ui->diplo_give_tech = cycle_tech(w, fac, target, ui->diplo_give_tech, dir);
        break;
    case 4:
        ui->diplo_want_tech = cycle_tech(w, target, fac, ui->diplo_want_tech, dir);
        break;
    case 5:
        ui->diplo_maps_mode = (uint8_t)wrap(ui->diplo_maps_mode, MAP_MODE_COUNT, dir);
        break;
    }
    return 1;
}

static int close_diplo(smac_ui_state *ui)
{
    ui->screen = SMAC_UI_SCREEN_MAP;
    return 1;
}

static int check_victory(smac_ui_state *ui, const smac_world *w, smac_seats *seats_opt)
{
    if (w->victory_type && !w->game_continued) {
        smac_ui_enter_ending(ui, w, seats_opt);
        return 1;
    }
    return 0;
}

static int propose(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                   uint8_t fac, uint8_t target)
{
    if (!target) return diplo_status(ui, "Proposal unavailable");
    if (find_offer(w, target, fac)) return diplo_status(ui, "Respond to incoming offer first");
    ui->diplo_give_ec_step = ec_step(ui->diplo_give_ec_step);
    ui->diplo_want_ec_step = ec_step(ui->diplo_want_ec_step);
    ui->diplo_give_tech = valid_tech(w, fac, target, ui->diplo_give_tech);
    ui->diplo_want_tech = valid_tech(w, target, fac, ui->diplo_want_tech);

    smac_diplo_offer prop = {0};
    prop.kind = offer_kind(ui->diplo_offer_kind);
    prop.from_faction = fac;
    prop.to_faction = target;
    prop.give_maps = (ui->diplo_maps_mode & 1) != 0;
    prop.want_maps = (ui->diplo_maps_mode & 2) != 0;
    prop.give_tech = ui->diplo_give_tech;
    prop.want_tech = ui->diplo_want_tech;
    prop.give_energy = k_ec[ui->diplo_give_ec_step];
    prop.want_energy = k_ec[ui->diplo_want_ec_step];

    uint32_t oid = 0;
    int accepted = 0;
    if (smac_world_propose_diplomacy(w, &prop, &oid, &accepted) != 0)
        return diplo_status(ui, "Proposal unavailable");
    if (check_victory(ui, w, seats_opt)) return 1;
    reset_draft(ui);
    if (oid) return diplo_status(ui, "Offer queued");
    return diplo_status(ui, accepted ? "Proposal accepted" : "Proposal refused");
}

static int diplo_action(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                        uint8_t fac, uint8_t target)
{
    switch (ui->diplo_btn_idx) {
    case 0:
        return propose(ui, w, seats_opt, fac, target);
    case 1: {
        const smac_diplo_offer *o = target ? find_offer(w, target, fac) : NULL;
        if (!o) return diplo_status(ui, "No incoming offer");
        if (smac_world_respond_offer(w, o->id, 1) != 0)
            return diplo_status(ui, "Cannot accept offer");
        reset_draft(ui);
        if (check_victory(ui, w, seats_opt)) return 1;
        return diplo_status(ui, "Offer accepted");
    }
    case 2: {
        if (!target) return diplo_status(ui, "No pending offer");
        const smac_diplo_offer *o = find_offer(w, target, fac);
        if (o)
            return diplo_status(ui, smac_world_respond_offer(w, o->id, 0) == 0
                ? "Offer refused" : "Cannot refuse offer");
        o = find_offer(w, fac, target);
        if (o)
            return diplo_status(ui, smac_world_cancel_offer(w, o->id) == 0
                ? "Offer cancelled" : "Cannot cancel offer");
        return diplo_status(ui, "No pending offer");
    }
    case 3:
        if (!target || smac_world_declare_vendetta(w, target) != 0)
            return diplo_status(ui, "Cannot declare vendetta");
        if (check_victory(ui, w, seats_opt)) return 1;
        return diplo_status(ui, "Vendetta declared");
    case 4:
        return diplo_status(ui, target && smac_world_cancel_pact(w, target) == 0
            ? "Pact cancelled" : "No active pact");
    case 5:
        return close_diplo(ui);
    default:
        return 0;
    }
}

static int select_pointer(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                          const smac_ui_layout *lay, uint8_t fac, uint8_t target,
                          uint8_t count, int32_t x, int32_t y)
{
    int has_incoming = target && find_offer(w, target, fac) != NULL;
    for (uint8_t row = 0; row < count && row < SMAC_UI_DIPLO_VISIBLE_FACS; ++row) {
        if (!smac_ui_rect_contains(&lay->diplo_fac_rows[row], x, y)) continue;
        ui->diplo_focus_zone = 0;
        select_contact(ui, row);
        return 1;
    }
    for (uint8_t row = 0; !has_incoming && row < SMAC_UI_DIPLO_PARAM_COUNT; ++row) {
        int prev = smac_ui_rect_contains(&lay->diplo_param_prev[row], x, y);
        if (!prev && !smac_ui_rect_contains(&lay->diplo_param_next[row], x, y)) continue;
        ui->diplo_focus_zone = 1;
        ui->diplo_param_row = row;
        return cycle_param(ui, w, fac, target, prev ? -1 : 1);
    }
    for (uint8_t btn = 0; btn < SMAC_UI_DIPLO_BTN_COUNT; ++btn) {
        if (!smac_ui_rect_contains(&lay->diplo_btns[btn], x, y)) continue;
        ui->diplo_focus_zone = 2;
        ui->diplo_btn_idx = btn;
        return diplo_action(ui, w, seats_opt, fac, target);
    }
    return 0;
}

static int handle_diplo_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
                               const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui || !w || !lay || !ev) return 0;
    uint8_t fac = w->active_faction;
    if (!faction_valid(w, fac)) return close_diplo(ui);
    uint8_t contacts[SMAC_SIM_MAX_FACTIONS];
    uint8_t count = collect_contacts(w, fac, contacts);
    select_contact(ui, clamped_cursor(ui->diplo_fac_cursor, count));
    uint8_t target = count ? contacts[ui->diplo_fac_cursor] : 0;

    switch (ev->cmd) {
    case SMAC_CMD_CANCEL: case SMAC_CMD_NAV_BACK: case SMAC_CMD_MENU:
        return close_diplo(ui);
    case SMAC_CMD_CONTEXT:
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        ui->diplo_focus_zone = (ui->diplo_focus_zone + 1) % 3;
        return 1;
    case SMAC_CMD_CURSOR_UP: case SMAC_CMD_CURSOR_DOWN:
    case SMAC_CMD_CURSOR_LEFT: case SMAC_CMD_CURSOR_RIGHT: {
        int vertical = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_DOWN;
        int dir = ev->cmd == SMAC_CMD_CURSOR_UP || ev->cmd == SMAC_CMD_CURSOR_LEFT ? -1 : 1;
        ui->cursor_from_pointer = 0;
        ui->pointer_device = -1;
        if (ui->diplo_focus_zone == 0) {
            if (vertical && count) {
                int cursor = ui->diplo_fac_cursor + dir;
                if (cursor >= 0 && cursor < count) select_contact(ui, (uint8_t)cursor);
            }
        } else if (ui->diplo_focus_zone == 1) {
            if (vertical)
                ui->diplo_param_row = (uint8_t)wrap(ui->diplo_param_row, SMAC_UI_DIPLO_PARAM_COUNT, dir);
            else
                return cycle_param(ui, w, fac, target, dir);
        } else if (!vertical) {
            ui->diplo_btn_idx = (uint8_t)wrap(ui->diplo_btn_idx, SMAC_UI_DIPLO_BTN_COUNT, dir);
        }
        return 1;
    }
    case SMAC_CMD_SELECT:
        if (ui->cursor_from_pointer)
            return select_pointer(ui, w, seats_opt, lay, fac, target, count,
                                  (int32_t)ev->x, (int32_t)ev->y);
        if (ui->diplo_focus_zone == 1) return cycle_param(ui, w, fac, target, 1);
        if (ui->diplo_focus_zone == 2) return diplo_action(ui, w, seats_opt, fac, target);
        return 1;
    default:
        return 0;
    }
}

static const char *stance(const smac_world *w, uint8_t fac, uint8_t target)
{
    uint16_t flags = smac_world_diplo_flags(w, fac, target);
    if (flags & SMAC_DIPLO_VENDETTA) return "Vendetta";
    if (flags & SMAC_DIPLO_PACT) return "Pact";
    if (flags & SMAC_DIPLO_TREATY) return "Treaty";
    if (flags & SMAC_DIPLO_TRUCE) return "Truce";
    return "Contact";
}

static const char *tech_name(const smac_world *w, int16_t tech)
{
    return tech >= 0 && tech < tech_count(w) && w->rules->techs
        ? w->rules->techs[tech].name : "None";
}

static const char *commlink_name(const smac_world *w, uint8_t faction)
{
    if (!faction) return "";
    if (!faction_valid(w, faction)) return "?";
    const smac_sim_faction *f = &w->factions[faction];
    return f->formal_name[0] ? f->formal_name : f->file_stem;
}

static void format_incoming_offer_row(const smac_world *w, const smac_diplo_offer *o,
                                      unsigned row, char *buf, size_t size)
{
    switch (row) {
    case 0:
        snprintf(buf, size, "Incoming: %s", k_offers[offer_kind(o->kind)]);
        break;
    case 1:
        if (o->give_loan_turns)
            snprintf(buf, size, "Receive EC: %" PRId32 " (+%" PRId32 "/t x%u)",
                     o->give_energy, o->give_loan_payment, (unsigned)o->give_loan_turns);
        else
            snprintf(buf, size, "Receive EC: %" PRId32, o->give_energy);
        break;
    case 2:
        snprintf(buf, size, "Pay EC: %" PRId32, o->want_energy);
        break;
    case 3:
        snprintf(buf, size, "Receive Tech: %.48s", tech_name(w, o->give_tech));
        break;
    case 4:
        snprintf(buf, size, "Give Tech: %.48s", tech_name(w, o->want_tech));
        break;
    case 5: {
        static const char *const maps[] = {"None", "Receive", "Give", "Swap"};
        const smac_sim_base *receive = o->give_base_id ? smac_ui_find_base(w, o->give_base_id) : NULL;
        const smac_sim_base *give = o->want_base_id ? smac_ui_find_base(w, o->want_base_id) : NULL;
        snprintf(buf, size, "Maps: %s%s%.12s%s%.12s%s%.12s%s%.12s",
                 maps[!!o->give_maps + 2 * !!o->want_maps],
                 o->give_commlink ? " +Link " : "", commlink_name(w, o->give_commlink),
                 o->want_commlink ? " -Link " : "", commlink_name(w, o->want_commlink),
                 o->give_base_id ? " +Base " : "", receive ? receive->name : o->give_base_id ? "?" : "",
                 o->want_base_id ? " -Base " : "", give ? give->name : o->want_base_id ? "?" : "");
        break;
    }
    default:
        if (size) buf[0] = '\0';
        break;
    }
}

static void draw_commlink_showcase(const smac_ui_state *ui, const smac_sim_faction *f,
                                  uint8_t target, smac_iso_assets *assets,
                                  uint32_t *fb, unsigned vw, unsigned vh, smac_ui_rect showcase)
{
    const smac_iso_faction_art *art = &assets->faction_art[target];
    const smac_iso_sprite *portrait =
        assets->active_portrait_flc.rgba && assets->active_portrait_faction == target
            ? &assets->active_portrait_flc : &art->portrait_diplo;
    int32_t px = showcase.x + 6, py = showcase.y + 6, ph = showcase.h - 12;
    int32_t pw = ph < showcase.w / 4 ? ph : showcase.w / 4;
    int32_t right = showcase.x + showcase.w - 6;
    smac_ui_draw_panel(fb, vw, vh, showcase, 0x09131EFFu, 0x314E2CFFu);
    smac_ui_draw_sprite_fit(fb, vw, vh, portrait, (smac_ui_rect){px, py, pw, ph});
    if (showcase.w >= 400) {
        int32_t ew = ph / 2 < 56 ? ph / 2 : 56;
        int32_t lw = showcase.w / 5 < ph * 3 / 2 ? showcase.w / 5 : ph * 3 / 2;
        int32_t lh = ph * 3 / 5;
        smac_ui_draw_sprite_fit(fb, vw, vh, &art->council_logo,
                                (smac_ui_rect){right - ew, py + (ph - ew) / 2, ew, ew});
        right -= ew + 6 + lw;
        smac_ui_draw_sprite_fit(fb, vw, vh, &art->diplo_landscape,
                                (smac_ui_rect){right, py + (ph - lh) / 2, lw, lh});
    }

    int32_t line_h = smac_iso_font_line_height(assets, SMAC_ISO_FONT_UI) + 3;
    smac_ui_rect line = {px + pw + 8, py, right - 8 - (px + pw + 8), line_h};
    int32_t bottom = showcase.y + showcase.h - 6;
    if (line.w <= 0 || line.y + line.h > bottom) return;
    char name[2 * SMAC_RULES_MAX_NAME + 3];
    const char *faction = f->formal_name[0] ? f->formal_name : f->file_stem;
    snprintf(name, sizeof name, "%s%s%s", f->leader_name, f->leader_name[0] ? " - " : "", faction);
    smac_ui_draw_label_color(assets, fb, vw, vh, line, name, 0, 0xEACB78FFu);
    line.y += line_h;

    char flavour[sizeof ui->diplo_flavour];
    snprintf(flavour, sizeof flavour, "%s", ui->diplo_flavour);
    for (char *p = flavour; *p; ++p) {
        if (*p == '\n' || *p == '\r' || *p == '\t') *p = ' ';
    }
    for (char *p = flavour; line.y + line.h <= bottom;) {
        p += strspn(p, " ");
        if (!*p) break;
        char *end = p;
        for (char *word = p; *word;) {
            char *next = word + strcspn(word, " ");
            char saved = *next;
            *next = '\0';
            int32_t width = smac_iso_measure_text_ex(assets, SMAC_ISO_FONT_UI, p);
            *next = saved;
            if (width > line.w) break;
            end = next;
            word = next + strspn(next, " ");
        }
        /* Split an overlong word at UTF-8 character boundaries. */
        if (end == p) {
            while (*end && *end != ' ') {
                char *next = end + 1;
                while (((unsigned char)*next & 0xC0u) == 0x80u) ++next;
                char saved = *next;
                *next = '\0';
                int32_t width = smac_iso_measure_text_ex(assets, SMAC_ISO_FONT_UI, p);
                *next = saved;
                if (width > line.w) {
                    if (end == p) p = next;
                    break;
                }
                end = next;
            }
            if (end < p) continue;
        }
        char saved = *end;
        *end = '\0';
        smac_ui_draw_label_color(assets, fb, vw, vh, line, p, 0, 0xECD49AFFu);
        *end = saved;
        p = end;
        line.y += line_h;
    }
}

void smac_ui_render_diplo(const smac_ui_state *ui, const smac_world *w,
                          const smac_ui_layout *lay, smac_iso_assets *assets,
                          uint32_t *fb, unsigned vw, unsigned vh)
{
    static const char *const buttons[] = {"Propose", "Accept", "Reject", "Vendetta",
                                          "End Pact", "Close"};
    static const char *const maps[] = {"None", "Give", "Want", "Swap"};
    uint8_t fac = w->active_faction;
    smac_ui_rect panel = lay->diplo_panel;
    if (!faction_valid(w, fac) || panel.w <= 0 || panel.h <= 0) return;

    uint8_t contacts[SMAC_SIM_MAX_FACTIONS];
    uint8_t count = collect_contacts(w, fac, contacts);
    uint8_t cursor = clamped_cursor(ui->diplo_fac_cursor, count);
    uint8_t target = count ? contacts[cursor] : 0;
    smac_ui_rect last_param = lay->diplo_param_prev[SMAC_UI_DIPLO_PARAM_COUNT - 1];
    int32_t rows_bottom = last_param.y + last_param.h;
    if (count) {
        unsigned visible = count < SMAC_UI_DIPLO_VISIBLE_FACS ? count : SMAC_UI_DIPLO_VISIBLE_FACS;
        smac_ui_rect row = lay->diplo_fac_rows[visible - 1];
        if (row.y + row.h > rows_bottom) rows_bottom = row.y + row.h;
    }
    smac_ui_rect showcase = {panel.x + 20, rows_bottom + 8, panel.w - 40,
                             lay->diplo_btns[0].y - rows_bottom - 14};
    const smac_diplo_offer *incoming = target ? find_offer(w, target, fac) : NULL;
    int32_t credits = w->factions[fac].energy_credits;
    char label[128];
    smac_ui_draw_tower_chrome(assets, fb, vw, vh, panel);
    /* The comms banner ends before either fixed control column begins. */
    int32_t banner_bottom = lay->diplo_fac_rows[0].y;
    if (lay->diplo_param_prev[0].y < banner_bottom)
        banner_bottom = lay->diplo_param_prev[0].y;
    smac_ui_rect header = {panel.x + 20, panel.y + 6, panel.w - 40,
                           banner_bottom - panel.y - 10};
    if (target && assets && showcase.h < 64 && header.h > 0) {
        const smac_iso_faction_art *art = &assets->faction_art[target];
        int32_t art_w = header.w / 3;
        smac_ui_rect banner = {header.x + header.w - art_w, header.y, art_w, header.h};
        smac_ui_draw_panel(fb, vw, vh, banner, 0x09131EFFu, 0x314E2CFFu);
        smac_ui_rect image = {banner.x + 3, banner.y + 3, banner.w / 4 - 3, banner.h - 6};
        const smac_iso_sprite *portrait =
            assets->active_portrait_flc.rgba && assets->active_portrait_faction == target
                ? &assets->active_portrait_flc : &art->portrait_diplo;
        smac_ui_draw_sprite_fit(fb, vw, vh, portrait, image);
        image.x = banner.x + banner.w / 4;
        image.w = banner.w / 2;
        smac_ui_draw_sprite_fit(fb, vw, vh, &art->diplo_landscape, image);
        image.x += image.w;
        image.w = banner.w / 4 - 3;
        smac_ui_draw_sprite_fit(fb, vw, vh, &art->council_logo, image);
        header.w -= art_w + 4;
    }
    uint32_t flags = target ? smac_world_diplo_flags(w, fac, target) : 0;
    if (flags & (SMAC_DIPLO_TREATY | SMAC_DIPLO_PACT)) {
        int32_t badge_w = header.w / 4;
        if (badge_w > 64) badge_w = 64;
        for (unsigned i = 0; i < 2; ++i) {
            if (!(flags & (i ? SMAC_DIPLO_PACT : SMAC_DIPLO_TREATY))) continue;
            smac_ui_rect badge = {header.x + header.w - badge_w, header.y, badge_w, header.h};
            smac_ui_draw_panel(fb, vw, vh, badge, 0x244A3AFFu, 0xC6B778FFu);
            smac_ui_draw_label_color(assets, fb, vw, vh, badge, i ? "PACT" : "TREATY",
                                     1, 0xC4E8BEFFu);
            header.w -= badge_w + 4;
        }
    }
    if (!target)
        snprintf(label, sizeof label, "Credits %" PRId32 "  No contacts", credits);
    else if (w->factions[target].is_human)
        snprintf(label, sizeof label, "Credits %" PRId32 "  %s  Attitude --",
                 credits, stance(w, fac, target));
    else
        snprintf(label, sizeof label, "Credits %" PRId32 "  %s  Attitude %" PRId32,
                 credits, stance(w, fac, target), smac_world_faction_attitude(w, target, fac));
    if (target && assets && showcase.h >= 64) {
        draw_commlink_showcase(ui, &w->factions[target], target, assets, fb, vw, vh, showcase);
    } else if (target && ui->diplo_flavour[0]) {
        int32_t strip_h = smac_iso_font_line_height(assets, SMAC_ISO_FONT_UI) + 2;
        int32_t gap = lay->diplo_btns[0].y - rows_bottom;
        smac_ui_rect quote = {panel.x + 20, lay->diplo_btns[0].y - strip_h - 2,
                              panel.w - 40, strip_h};
        if (gap < strip_h + 4) {
            if (strip_h > header.h / 2) strip_h = header.h / 2;
            header.h -= strip_h;
            quote = (smac_ui_rect){header.x, header.y + header.h, header.w, strip_h};
        }
        if (quote.w > 8 && quote.h >= 7) {
            char flavour[sizeof ui->diplo_flavour];
            snprintf(flavour, sizeof flavour, "%s", ui->diplo_flavour);
            for (char *p = flavour; *p; ++p) {
                if (*p == '\n' || *p == '\r' || *p == '\t') *p = ' ';
            }
            smac_ui_draw_panel(fb, vw, vh, quote, 0x162334FFu, 0x314E2CFFu);
            quote.x += 4;
            quote.w -= 8;
            smac_ui_draw_label_color(assets, fb, vw, vh, quote, flavour, 0, 0xECD49AFFu);
        }
    }
    smac_ui_draw_label_color(assets, fb, vw, vh, header, label, 0, 0xC4E8BEFFu);

    for (uint8_t row = 0; row < count && row < SMAC_UI_DIPLO_VISIBLE_FACS; ++row) {
        uint8_t other = contacts[row];
        const smac_sim_faction *f = &w->factions[other];
        snprintf(label, sizeof label, "%.32s [%s]%s%s",
                 f->formal_name[0] ? f->formal_name : f->file_stem, stance(w, fac, other),
                 find_offer(w, other, fac) ? " [IN]" : "",
                 find_offer(w, fac, other) ? " [OUT]" : "");
        smac_ui_rect rect = lay->diplo_fac_rows[row];
        int selected = row == cursor;
        smac_ui_draw_panel(fb, vw, vh, rect, selected ? 0x7694CEFFu : 0x09131EFFu,
                           selected && ui->diplo_focus_zone == 0 ? 0xC6DCFCFFu : selected ? 0x344272FFu : 0x314E2CFFu);
        rect.x += 4; rect.w -= 8;
        smac_ui_draw_label_color(assets, fb, vw, vh, rect, label, 0,
                                 selected ? 0x050910FFu : 0xB6D8E8FFu);
    }

    char give_ec[16], want_ec[16];
    snprintf(give_ec, sizeof give_ec, "%" PRId32, k_ec[ec_step(ui->diplo_give_ec_step)]);
    snprintf(want_ec, sizeof want_ec, "%" PRId32, k_ec[ec_step(ui->diplo_want_ec_step)]);
    static const char *const params[] = {"Offer", "Give EC", "Want EC", "Give Tech",
                                         "Want Tech", "Maps"};
    const char *const values[] = {
        k_offers[offer_kind(ui->diplo_offer_kind)], give_ec, want_ec,
        tech_name(w, ui->diplo_give_tech), tech_name(w, ui->diplo_want_tech),
        maps[ui->diplo_maps_mode & 3]
    };
    for (unsigned row = 0; row < SMAC_UI_DIPLO_PARAM_COUNT; ++row) {
        smac_ui_rect prev = lay->diplo_param_prev[row], next = lay->diplo_param_next[row];
        if (incoming) {
            smac_ui_rect full = {prev.x, prev.y, next.x + next.w - prev.x, prev.h};
            format_incoming_offer_row(w, incoming, row, label, sizeof label);
            smac_ui_draw_panel(fb, vw, vh, full, 0x09131EFFu, 0x314E2CFFu);
            smac_ui_draw_label(assets, fb, vw, vh, full, label, 0);
            continue;
        }
        smac_ui_rect value = {prev.x + prev.w, prev.y, next.x - prev.x - prev.w, prev.h};
        int focused = ui->diplo_focus_zone == 1 && row == ui->diplo_param_row;
        snprintf(label, sizeof label, "%s: %.63s", params[row], values[row]);
        smac_ui_draw_button(assets, fb, vw, vh, prev, "<", focused);
        smac_ui_draw_label(assets, fb, vw, vh, value, label, 1);
        smac_ui_draw_button(assets, fb, vw, vh, next, ">", focused);
    }
    for (unsigned btn = 0; btn < SMAC_UI_DIPLO_BTN_COUNT; ++btn)
        smac_ui_draw_button(assets, fb, vw, vh, lay->diplo_btns[btn], buttons[btn],
                            ui->diplo_focus_zone == 2 && btn == ui->diplo_btn_idx);
}

int smac_ui_handle_diplo_event(smac_ui_state *ui, smac_world *w, smac_seats *seats_opt,
    const smac_ui_layout *lay, const smac_input_event *ev)
{
    if (!ui) return 0;
    const unsigned old[] = {ui->diplo_focus_zone, ui->diplo_fac_cursor, ui->diplo_param_row, ui->diplo_btn_idx};
    int result = handle_diplo_event(ui, w, seats_opt, lay, ev);
    if (old[0] != ui->diplo_focus_zone || old[1] != ui->diplo_fac_cursor || old[2] != ui->diplo_param_row || old[3] != ui->diplo_btn_idx)
        smac_ui_emit_audio_cue(ui, SMAC_UI_CUE_BUTTON_CHANGE);
    return result;
}
