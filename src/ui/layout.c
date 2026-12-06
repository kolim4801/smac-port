/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"

static int32_t min_i32(int32_t a, int32_t b)
{
    return a < b ? a : b;
}

static int32_t max_i32(int32_t a, int32_t b)
{
    return a > b ? a : b;
}

void smac_ui_compute_layout_for_ui(const smac_ui_state *ui, unsigned vw, unsigned vh,
                                    smac_ui_layout *out)
{
    if (!out) return;
    *out = (smac_ui_layout){0};
    if (!vw || !vh) return;

    int32_t W = (int32_t)(vw > 4096u ? 4096u : vw);
    int32_t H = (int32_t)(vh > 4096u ? 4096u : vh);
    out->top_bar = (smac_ui_rect){0, 0, W, SMAC_UI_TOP_BAR_H};
    int32_t bottom_y = max_i32(0, H - SMAC_UI_BOTTOM_BAR_H);
    out->bottom_bar = (smac_ui_rect){0, bottom_y, W, SMAC_UI_BOTTOM_BAR_H};

    const int32_t gap = 6;
    int32_t available = W - 12 - (SMAC_UI_BAR_COUNT - 1) * gap;
    int32_t bw = W >= 640 ? 84 : max_i32(0, available / SMAC_UI_BAR_COUNT);
    int32_t bx = W - 6 - SMAC_UI_BAR_COUNT * bw - (SMAC_UI_BAR_COUNT - 1) * gap;
    for (int32_t i = 0; i < SMAC_UI_BAR_COUNT; ++i) {
        out->bar_buttons[i] = (smac_ui_rect){
            bx + i * (bw + gap), bottom_y + 4, bw, SMAC_UI_BOTTOM_BAR_H - 8
        };
    }

    int32_t mw = W >= 640 ? 148 : 96;
    int32_t mh = H >= 400 ? 96 : 64;
    out->minimap = (smac_ui_rect){W - mw - 8, SMAC_UI_TOP_BAR_H + 8, mw, mh};

    int32_t pw = min_i32(W - 16, 560);
    int32_t ph = min_i32(H - 16, 360);
    int32_t px = (W - pw) / 2;
    int32_t py = (H - ph) / 2;
    out->base_panel = (smac_ui_rect){px, py, pw, ph};

    int32_t cell_w = (pw / 2 - 28) / 5;
    int32_t cell_h = max_i32(14, (ph - 104) / 5);
    for (uint8_t slot = 0; slot < SMAC_SIM_BASE_RADIUS_TILES; ++slot) {
        int32_t dx, dy;
        if (smac_world_base_radius_offset(slot, &dx, &dy) != 0) continue;
        int32_t col = (dx + dy) / 2 + 2;
        int32_t row = (dx - dy) / 2 + 2;
        out->base_slots[slot] = (smac_ui_rect){
            px + 14 + col * (cell_w + 2), py + 58 + row * (cell_h + 2),
            cell_w, cell_h
        };
    }

    int32_t rx = px + pw / 2 + 12;
    int32_t rw = pw / 2 - 24;
    int32_t row_h = max_i32(16, (ph - 110) / SMAC_UI_PROD_VISIBLE_ROWS);
    out->base_close_btn = (smac_ui_rect){px + pw - 108, py + ph - 38, 96, 30};
    for (int32_t i = 0; i < SMAC_UI_PROD_VISIBLE_ROWS; ++i) {
        int32_t row_y = py + 58 + i * row_h;
        if (row_y + row_h > out->base_close_btn.y - 4) {
            out->base_prod_rows[i] = (smac_ui_rect){0, 0, 0, 0};
        } else {
            out->base_prod_rows[i] = (smac_ui_rect){rx, row_y, rw, row_h};
        }
    }

    mw = min_i32(W - 24, 280);
    mh = min_i32(H - 24, 320);
    int32_t mx = (W - mw) / 2;
    int32_t my = (H - mh) / 2;
    out->menu_panel = (smac_ui_rect){mx, my, mw, mh};
    int32_t item_h = (mh - 48 - (SMAC_UI_MENU_COUNT - 1) * gap) / SMAC_UI_MENU_COUNT;
    item_h = max_i32(24, min_i32(36, item_h));
    int32_t menu_list_h = SMAC_UI_MENU_COUNT * (item_h + gap) - gap;
    int32_t menu_y = my + (mh - menu_list_h) / 2;
    for (int32_t i = 0; i < SMAC_UI_MENU_COUNT; ++i) {
        out->menu_items[i] = (smac_ui_rect){
            mx + 12, menu_y + i * (item_h + gap), mw - 24, item_h
        };
    }

    int32_t hw = min_i32(W - 24, 420);
    int32_t hh = min_i32(H - 24, 180);
    int32_t hx = (W - hw) / 2;
    int32_t hy = (H - hh) / 2;
    out->handover_panel = (smac_ui_rect){hx, hy, hw, hh};
    out->handover_ready_btn = (smac_ui_rect){hx + (hw - 160) / 2, hy + hh - 52, 160, 40};

    int32_t ew = min_i32(W - 24, 480);
    int32_t eh = min_i32(H - 24, 340);
    int32_t ex = (W - ew) / 2;
    int32_t ey = (H - eh) / 2;
    int32_t btn_w = min_i32((ew - 36) / 2, 160);
    out->ending_panel = (smac_ui_rect){ex, ey, ew, eh};
    out->ending_continue_btn = (smac_ui_rect){ex + 12, ey + eh - 46, btn_w, 34};
    out->ending_quit_btn = (smac_ui_rect){ex + ew - btn_w - 12, ey + eh - 46, btn_w, 34};

    if (ui && ui->console_bezel_w && ui->console_bezel_h && W >= 640 && H >= 480) {
        uint32_t bh = (uint32_t)((uint64_t)ui->console_bezel_h * (uint32_t)W / ui->console_bezel_w);
        if (bh > (uint32_t)H / 2u) bh = (uint32_t)H / 2u;
        int32_t by = H - (int32_t)bh;
        int32_t console_top = by + (int32_t)((int64_t)57 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H);
        out->has_console = 1;
        out->console_panel = (smac_ui_rect){0, by, W, (int32_t)bh};
        out->top_bar = (smac_ui_rect){0, 0, W, 0};
        out->bottom_bar = (smac_ui_rect){0, console_top, W, H - console_top};
        int32_t mx0 = (int32_t)((int64_t)788 * W / SMAC_UI_CONSOLE_REF_W);
        int32_t mx1 = (int32_t)((int64_t)1010 * W / SMAC_UI_CONSOLE_REF_W);
        int32_t my0 = by + (int32_t)((int64_t)84 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H);
        int32_t my1 = by + (int32_t)((int64_t)192 * (int32_t)bh / SMAC_UI_CONSOLE_REF_H);
        out->minimap = (smac_ui_rect){mx0, my0, mx1 - mx0, my1 - my0};
    }
}

void smac_ui_compute_layout(unsigned vw, unsigned vh, smac_ui_layout *out)
{
    smac_ui_compute_layout_for_ui(NULL, vw, vh, out);
}

int smac_ui_rect_contains(const smac_ui_rect *r, int32_t px, int32_t py)
{
    return r && r->w > 0 && r->h > 0 &&
           px >= r->x && (int64_t)px < (int64_t)r->x + r->w &&
           py >= r->y && (int64_t)py < (int64_t)r->y + r->h;
}

const smac_sim_unit *smac_ui_find_unit(const smac_world *w, uint32_t unit_id)
{
    if (!w) return NULL;
    for (size_t i = 0; i < w->unit_count; ++i) {
        if (w->units[i].alive && w->units[i].id == unit_id) return &w->units[i];
    }
    return NULL;
}

const smac_sim_base *smac_ui_find_base(const smac_world *w, uint32_t base_id)
{
    if (!w) return NULL;
    for (size_t i = 0; i < w->base_count; ++i) {
        if (w->bases[i].alive && w->bases[i].id == base_id) return &w->bases[i];
    }
    return NULL;
}

static void set_prod_item(smac_ui_prod_item *item, uint8_t is_facility,
                          uint16_t id, int32_t cost, const char *name, size_t name_size)
{
    *item = (smac_ui_prod_item){.is_facility = is_facility, .id = id, .cost_rows = cost};
    for (size_t i = 0; i < name_size && i < sizeof(item->name) - 1 && name[i]; ++i) {
        item->name[i] = name[i];
    }
}

size_t smac_ui_count_prod(const smac_world *w, uint32_t base_id)
{
    if (!w) return 0;
    size_t n = 0;
    for (size_t i = 0; i < w->proto_count; ++i) {
        if (smac_world_base_can_build(w, base_id, 0, (uint16_t)i) == 1) ++n;
    }
    if (!w->rules || !w->rules->facilities) return n;
    for (size_t i = 0; i < w->rules->facility_count && i < 128; ++i) {
        if (smac_world_base_can_build(w, base_id, 1, (uint16_t)i) == 1) ++n;
    }
    return n;
}

int smac_ui_get_prod(const smac_world *w, uint32_t base_id, size_t index,
                     smac_ui_prod_item *out)
{
    if (!w || !out) return -1;
    for (size_t i = 0; i < w->proto_count; ++i) {
        if (smac_world_base_can_build(w, base_id, 0, (uint16_t)i) != 1) continue;
        if (index-- != 0) continue;
        const smac_sim_proto *proto = &w->protos[i];
        set_prod_item(out, 0, (uint16_t)i, proto->cost, proto->name, sizeof(proto->name));
        return 0;
    }
    if (!w->rules || !w->rules->facilities) return -1;
    for (size_t i = 0; i < w->rules->facility_count && i < 128; ++i) {
        if (smac_world_base_can_build(w, base_id, 1, (uint16_t)i) != 1) continue;
        if (index-- != 0) continue;
        const smac_facility *fac = &w->rules->facilities[i];
        set_prod_item(out, 1, (uint16_t)i, fac->cost, fac->name, sizeof(fac->name));
        return 0;
    }
    return -1;
}

unsigned smac_ui_count_humans(const smac_world *w)
{
    if (!w) return 0;
    unsigned count = 0;
    for (unsigned i = 1; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        if (w->factions[i].active && !w->factions[i].eliminated &&
            w->factions[i].is_human) ++count;
    }
    return count;
}

const char *smac_ui_bar_label(unsigned idx)
{
    static const char *const labels[] = {"Next", "Found", "Base", "End Turn", "Menu"};
    return idx < SMAC_UI_BAR_COUNT ? labels[idx] : NULL;
}

const char *smac_ui_menu_label(unsigned idx)
{
    static const char *const labels[] = {"Resume", "Save", "Load", "End Turn", "Corner Market", "Retire", "Quit"};
    return idx < SMAC_UI_MENU_COUNT ? labels[idx] : NULL;
}
