/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui/internal.h"
#include "sim/internal.h"
#include "render/postfx.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t steel = 0x101822FFu, edge = 0x3A5872FFu;
static const uint32_t focus = 0x48D0F0FFu, ink = 0xEDF4FFFFu;
static const uint32_t button_bg = 0x1C2A3AFFu;
static const uint32_t sea = 0x163A64FFu, land = 0x3A6838FFu;

typedef struct {
    smac_iso_assets *assets;
    uint32_t *fb;
    unsigned vw, vh;
} canvas;

static uint32_t scale_rgba(uint32_t rgba, unsigned pct)
{
    uint32_t r = (((rgba >> 24) & 0xFFu) * pct) / 100u;
    uint32_t g = (((rgba >> 16) & 0xFFu) * pct) / 100u;
    uint32_t b = (((rgba >> 8) & 0xFFu) * pct) / 100u;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    return (r << 24) | (g << 16) | (b << 8) | (rgba & 0xFFu);
}

void smac_ui_apply_shader_fb(uint32_t *fb, unsigned vw, unsigned vh, uint8_t shader_mode)
{
    static int shader_lut_ready;
    static uint8_t s1_lut[256], s78_lut[256], s94_lut[256];
    if (!fb || !vw || !vh || shader_mode == 0u) return;
    if (!shader_lut_ready) {
        for (unsigned v = 0; v < 256u; ++v) {
            s1_lut[v] = (uint8_t)(v < 128u ? v * 90u / 100u : v + (255u - v) * 10u / 100u);
            s78_lut[v] = (uint8_t)(v * 78u / 100u);
            s94_lut[v] = (uint8_t)(v * 94u / 100u);
        }
        shader_lut_ready = 1;
    }
    if (shader_mode == 1u) {
        for (size_t i = 0; i < (size_t)vw * vh; ++i) {
            uint32_t c = fb[i];
            uint32_t r = (c >> 24) & 0xFFu;
            uint32_t g = (c >> 16) & 0xFFu;
            uint32_t b = (c >> 8) & 0xFFu;
            r = s1_lut[r];
            g = s1_lut[g];
            b = s1_lut[b];
            fb[i] = (r << 24) | (g << 16) | (b << 8) | 0xFFu;
        }
    } else if (shader_mode == 2u) {
        for (unsigned y = 0; y < vh; ++y) {
            unsigned mod3 = 0u;
            for (unsigned x = 0; x < vw; ++x) {
                uint32_t *px = &fb[(size_t)y * vw + x];
                const uint8_t *lut = (y & 1u) ? s78_lut : (mod3 == 0u ? s94_lut : NULL);
                if (lut) {
                    uint32_t c = *px;
                    *px = ((uint32_t)lut[(c >> 24) & 255u] << 24) |
                          ((uint32_t)lut[(c >> 16) & 255u] << 16) |
                          ((uint32_t)lut[(c >> 8) & 255u] << 8);
                }
                *px = (*px & 0xFFFFFF00u) | 0xFFu;
                if (++mod3 == 3u) mod3 = 0u;
            }
        }
    }
}

void smac_ui_record_move_fx(smac_ui_state *ui, uint32_t unit_id, int32_t fx, int32_t fy, int32_t tx, int32_t ty)
{
    if (!ui) return;
    ui->anim_unit_id = unit_id;
    ui->anim_from_x = fx;
    ui->anim_from_y = fy;
    ui->anim_to_x = tx;
    ui->anim_to_y = ty;
    ui->anim_progress_ms = 0;
    ui->anim_prev_progress_ms = 0;
    ui->anim_duration_ms = 180;
}

void smac_ui_record_combat_fx_ex(smac_ui_state *ui, int32_t fx, int32_t fy, int32_t tx, int32_t ty, int is_psi, uint8_t weapon_kind, const char *banner)
{
    if (!ui) return;
    ui->fx_active = 1;
    ui->fx_is_psi = is_psi ? 1 : 0;
    ui->fx_weapon_kind = weapon_kind;
    ui->fx_ticks_left = (uint8_t)(weapon_kind == 4u ? 22u : 16u);
    ui->fx_shake_ticks = (uint8_t)(weapon_kind == 4u ? 14u : (weapon_kind >= 2u ? 6u : 3u));
    ui->fx_from_x = fx;
    ui->fx_from_y = fy;
    ui->fx_to_x = tx;
    ui->fx_to_y = ty;
    snprintf(ui->fx_banner, sizeof(ui->fx_banner), "%s", banner ? banner : "");
}

void smac_ui_record_combat_fx(smac_ui_state *ui, int32_t fx, int32_t fy, int32_t tx, int32_t ty, int is_psi, const char *banner)
{
    smac_ui_record_combat_fx_ex(ui, fx, fy, tx, ty, is_psi, is_psi ? 3u : 0u, banner);
}

void smac_ui_draw_panel(uint32_t *fb, unsigned vw, unsigned vh, smac_ui_rect r,
                       uint32_t bg_rgba, uint32_t border_rgba)
{
    if (!fb || r.w <= 0 || r.h <= 0) return;
    int is_default = (bg_rgba == steel || bg_rgba == button_bg || bg_rgba == 0x202836FFu ||
                      bg_rgba == 0x141F2CFFu || bg_rgba == 0x182634FFu) &&
                     (border_rgba == edge || border_rgba == 0x586579FFu);
    if (r.w >= 12 && r.h >= 12) {
        int64_t left = r.x + 3 < 0 ? 0 : (int64_t)r.x + 3;
        int64_t top = r.y + 3 < 0 ? 0 : (int64_t)r.y + 3;
        int64_t right = (int64_t)r.x + r.w - 3;
        int64_t bottom = (int64_t)r.y + r.h - 3;
        if (right > (int64_t)vw) right = (int64_t)vw;
        if (bottom > (int64_t)vh) bottom = (int64_t)vh;

        if (is_default) {
            uint32_t even_rgba = 0x0D1724FFu, odd_rgba = 0x02060BFFu;
            for (int64_t y = top; y < bottom; ++y)
                for (int64_t x = left; x < right; ++x)
                    fb[(size_t)y * vw + (size_t)x] = (y & 1) ? odd_rgba : even_rgba;

            smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, 1, 0x040A08FFu);
            smac_iso_draw_rect(fb, vw, vh, r.x, r.y, 1, r.h, 0x040A08FFu);
            smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 1, r.w, 1, 0x040A08FFu);
            smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 1, r.y, 1, r.h, 0x040A08FFu);

            smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, r.w - 2, 1, 0x314E2CFFu);
            smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, 1, r.h - 2, 0x314E2CFFu);
            smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + r.h - 2, r.w - 2, 1, 0x314E2CFFu);
            smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 2, r.y + 1, 1, r.h - 2, 0x314E2CFFu);

            smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + 2, r.w - 4, 1, 0x1E3422FFu);
            smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + 2, 1, r.h - 4, 0x1E3422FFu);
            smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + r.h - 3, r.w - 4, 1, 0x1E3422FFu);
            smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 3, r.y + 2, 1, r.h - 4, 0x1E3422FFu);
        } else {
            uint32_t odd_bg = scale_rgba(bg_rgba, 82u);
            for (int64_t y = top; y < bottom; ++y)
                for (int64_t x = left; x < right; ++x)
                    fb[(size_t)y * vw + (size_t)x] = (y & 1) ? odd_bg : bg_rgba;

            uint32_t hi = scale_rgba(border_rgba, 115u);
            uint32_t lo = 0x040A08FFu;
            uint32_t mid = scale_rgba(bg_rgba, 75u);

            smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, 1, hi);
            smac_iso_draw_rect(fb, vw, vh, r.x, r.y, 1, r.h, hi);
            smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 1, r.w, 1, lo);
            smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 1, r.y, 1, r.h, lo);

            smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, r.w - 2, 1, mid);
            smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, 1, r.h - 2, mid);
            smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + r.h - 2, r.w - 2, 1, mid);
            smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 2, r.y + 1, 1, r.h - 2, mid);

            smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + 2, r.w - 4, 1, border_rgba);
            smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + 2, 1, r.h - 4, border_rgba);
            smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + r.h - 3, r.w - 4, 1, border_rgba);
            smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 3, r.y + 2, 1, r.h - 4, border_rgba);
        }
        return;
    }
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, r.h, bg_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, 1, border_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 1, r.w, 1, border_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, 1, r.h, border_rgba);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 1, r.y, 1, r.h, border_rgba);
}

static void panel(canvas c, smac_ui_rect r, uint32_t bg, uint32_t border)
{
    smac_ui_draw_panel(c.fb, c.vw, c.vh, r, bg, border);
}

static void draw_scanline_panel(uint32_t *fb, unsigned vw, unsigned vh, smac_ui_rect r,
                                uint32_t even_rgba, uint32_t odd_rgba)
{
    if (!fb || r.w <= 0 || r.h <= 0) return;
    int64_t left = r.x < 0 ? 0 : r.x;
    int64_t top = r.y < 0 ? 0 : r.y;
    int64_t right = (int64_t)r.x + r.w, bottom = (int64_t)r.y + r.h;
    if (right > vw) right = vw;
    if (bottom > vh) bottom = vh;
    for (int64_t y = top; y < bottom; ++y)
        for (int64_t x = left; x < right; ++x)
            fb[(size_t)y * vw + (size_t)x] = (y & 1) ? odd_rgba : even_rgba;
}

static void draw_label_ex(smac_iso_assets *assets, int font_role, uint32_t *fb,
                          unsigned vw, unsigned vh, smac_ui_rect r, const char *s,
                          int center, uint32_t rgba)
{
    int32_t height = 7;
    if (assets) {
        if (font_role == SMAC_ISO_FONT_TITLE && assets->has_title_font)
            height = assets->title_font.pixel_size;
        else if ((font_role == SMAC_ISO_FONT_TITLE || font_role == SMAC_ISO_FONT_BOLD) &&
                 assets->has_bold_font)
            height = assets->bold_font.pixel_size;
        else if (assets->has_font)
            height = assets->font.pixel_size;
    }
    if (height > r.h) { assets = NULL; height = 7; }
    if (r.w <= 0 || r.h < height || !s || !*s) return;
    char buf[192];
    size_t len = 0;
    while (len < sizeof buf - 1 && s[len]) ++len;
    while (len && ((unsigned char)s[len] & 0xC0) == 0x80) --len;
    memcpy(buf, s, len);
    buf[len] = '\0';
    if (smac_iso_measure_text_ex(assets, font_role, buf) > r.w || s[len]) {
        const int32_t dots = smac_iso_measure_text_ex(assets, font_role, "...");
        while (len && (len > sizeof buf - 4 ||
                       smac_iso_measure_text_ex(assets, font_role, buf) > r.w - dots)) {
            do { --len; } while (len && ((unsigned char)buf[len] & 0xC0) == 0x80);
            buf[len] = '\0';
        }
        if (dots <= r.w) memcpy(buf + len, "...", 4);
    }
    int32_t width = smac_iso_measure_text_ex(assets, font_role, buf);
    smac_iso_draw_text_ex(assets, font_role, fb, vw, vh,
                          r.x + (center ? (r.w - width) / 2 : 0),
                          r.y + (r.h - height) / 2, buf, rgba);
}

int32_t smac_ui_text_height(const smac_iso_assets *assets, int role,
                            unsigned vw, unsigned vh, int32_t reference)
{
    if (vw <= 1024u && vh <= 768u) return reference;
    int32_t h = smac_iso_font_line_height(assets, role) + 2;
    if (h < 14) h = 14;
    return h > reference ? h : reference;
}

static int32_t text_height(canvas c, int role, int32_t reference)
{
    return smac_ui_text_height(c.assets, role, c.vw, c.vh, reference);
}

void smac_ui_draw_label_color(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                              smac_ui_rect r, const char *s, int center, uint32_t rgba)
{
    draw_label_ex(assets, SMAC_ISO_FONT_UI, fb, vw, vh, r, s, center, rgba);
}

/* Atlas crops retain the source stride without copying or allocating per frame. */
void smac_ui_draw_crop(uint32_t *fb, unsigned vw, unsigned vh, const smac_iso_sprite *sp,
                       smac_ui_rect src, smac_ui_rect dst)
{
    if (!sp || !sp->rgba || src.x < 0 || src.y < 0 || src.w <= 0 || src.h <= 0 ||
        (int64_t)src.x + src.w > sp->w || (int64_t)src.y + src.h > sp->h ||
        dst.w <= 0 || dst.h <= 0) return;
    for (int32_t y = 0; y < dst.h; ++y) {
        int32_t sy = src.y + (int32_t)((int64_t)y * src.h / dst.h);
        smac_iso_sprite line = {.rgba = sp->rgba + (size_t)sy * sp->w + src.x,
                                .w = (uint16_t)src.w, .h = 1};
        smac_iso_blit_sprite(fb, vw, vh, &line, dst.x, dst.y + y, (uint32_t)dst.w, 1);
    }
}

void smac_ui_draw_sprite_fit(uint32_t *fb, unsigned vw, unsigned vh,
                             const smac_iso_sprite *sprite, smac_ui_rect dest)
{
    if (!sprite || !sprite->rgba || !sprite->w || !sprite->h ||
        dest.w <= 0 || dest.h <= 0) return;
    int32_t w = dest.w, h = (int32_t)((int64_t)w * sprite->h / sprite->w);
    if (h > dest.h) {
        h = dest.h;
        w = (int32_t)((int64_t)h * sprite->w / sprite->h);
    }
    if (w <= 0 || h <= 0) return;
    smac_iso_blit_sprite(fb, vw, vh, sprite, dest.x + (dest.w - w) / 2,
                         dest.y + (dest.h - h) / 2, (uint32_t)w, (uint32_t)h);
}

void smac_ui_draw_label(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                        smac_ui_rect r, const char *s, int center)
{
    int32_t height = assets && assets->has_font ? assets->font.pixel_size : 7;
    if (r.w <= 0 || r.h < height || !s || !*s) return;
    char buf[192];
    size_t len = 0;
    while (len < sizeof buf - 1 && s[len]) ++len;
    while (len && ((unsigned char)s[len] & 0xC0) == 0x80) --len;
    memcpy(buf, s, len);
    buf[len] = '\0';
    while (buf[0] != '\0' && smac_iso_measure_text(assets, buf) > r.w) {
        do { --len; } while (len && ((unsigned char)buf[len] & 0xC0) == 0x80);
        buf[len] = '\0';
    }
    int32_t width = smac_iso_measure_text(assets, buf);
    smac_iso_draw_text(assets, fb, vw, vh, r.x + (center ? (r.w - width) / 2 : 0),
                       r.y + (r.h - height) / 2, buf, ink);
}

static void label(canvas c, smac_ui_rect r, const char *s, int center)
{
    smac_ui_draw_label(c.assets, c.fb, c.vw, c.vh, r, s, center);
}

void smac_ui_draw_lavender_btn_ex(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                                 smac_ui_rect r, const char *s, int active, uint32_t text_rgba)
{
    if (!fb || r.w <= 0 || r.h <= 0) return;
    uint32_t even_bg = active ? 0x88ACE0FFu : 0x5F6EB0FFu;
    uint32_t odd_bg  = active ? 0x7094CCFFu : 0x45568CFFu;
    uint32_t hi      = active ? 0xC6DCFCFFu : 0x90A6DCFFu;
    uint32_t lo      = active ? 0x283C64FFu : 0x1E2646FFu;
    uint32_t rim     = active ? 0x5678B2FFu : 0x344272FFu;

    int64_t left = r.x + 1 < 0 ? 0 : (int64_t)r.x + 1;
    int64_t top = r.y + 1 < 0 ? 0 : (int64_t)r.y + 1;
    int64_t right = (int64_t)r.x + r.w - 1;
    int64_t bottom = (int64_t)r.y + r.h - 1;
    if (right > (int64_t)vw) right = (int64_t)vw;
    if (bottom > (int64_t)vh) bottom = (int64_t)vh;
    for (int64_t y = top; y < bottom; ++y)
        for (int64_t x = left; x < right; ++x)
            fb[(size_t)y * vw + (size_t)x] = (y & 1) ? odd_bg : even_bg;

    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, 1, hi);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, 1, r.h, hi);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 1, r.w, 1, lo);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 1, r.y, 1, r.h, lo);
    if (r.w >= 6 && r.h >= 6) {
        smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, r.w - 2, 1, rim);
        smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + r.h - 2, r.w - 2, 1, rim);
        smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, 1, r.h - 2, rim);
        smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 2, r.y + 1, 1, r.h - 2, rim);
    }
    draw_label_ex(assets, SMAC_ISO_FONT_BOLD, fb, vw, vh, r, s, 1, text_rgba ? text_rgba : 0x050910FFu);
}

void smac_ui_draw_button(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                         smac_ui_rect r, const char *s, int selected)
{
    smac_ui_draw_lavender_btn_ex(assets, fb, vw, vh, r, s, selected, 0x050910FFu);
}

void smac_ui_draw_tower_chrome(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                               smac_ui_rect r)
{
    if (!fb || r.w < 8 || r.h < 8) return;
    draw_scanline_panel(fb, vw, vh, r, 0x09131EFFu, 0x02060BFFu);

    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, 1, 0x8A98A6FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + 1, r.w, 1, 0x566472FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + 2, r.w, 1, 0x3C4652FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + 3, r.w, 1, 0x1C242CFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 2, r.w, 1, 0x1C242CFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 1, r.w, 1, 0x040A08FFu);

    int32_t pw = r.w >= 40 ? 15 : 0;
    if (pw > 0) {
        if (assets && assets->pillar_left.rgba && assets->pillar_left.w && assets->pillar_left.h) {
            int32_t pl_w = (int32_t)assets->pillar_left.w;
            int32_t pl_h = (int32_t)assets->pillar_left.h;
            int32_t pr_w = (int32_t)assets->pillar_right.w;
            int32_t pr_h = (int32_t)assets->pillar_right.h;
            for (int32_t dy = 0; dy < r.h; dy += pl_h) {
                int32_t ch_l = r.h - dy < pl_h ? r.h - dy : pl_h;
                smac_ui_draw_crop(fb, vw, vh, &assets->pillar_left,
                                  (smac_ui_rect){0, 0, pl_w, ch_l},
                                  (smac_ui_rect){r.x, r.y + dy, pl_w, ch_l});
                if (assets->pillar_right.rgba && pr_w && pr_h) {
                    int32_t ch_r = ch_l < pr_h ? ch_l : pr_h;
                    smac_ui_draw_crop(fb, vw, vh, &assets->pillar_right,
                                      (smac_ui_rect){0, 0, pr_w, ch_r},
                                      (smac_ui_rect){r.x + r.w - pr_w, r.y + dy, pr_w, ch_r});
                }
            }
        } else {
            int32_t p_xs[2] = { r.x, r.x + r.w - 15 };
            for (int p = 0; p < 2; ++p) {
                int32_t px = p_xs[p];
                smac_iso_draw_rect(fb, vw, vh, px, r.y, 15, r.h, 0x485460FFu);
                smac_iso_draw_rect(fb, vw, vh, px, r.y, 1, r.h, 0x6C7884FFu);
                smac_iso_draw_rect(fb, vw, vh, px + 14, r.y, 1, r.h, 0x28323CFFu);
                smac_iso_draw_rect(fb, vw, vh, px + 2, r.y, 1, r.h, 0x8A98A6FFu);
                for (int32_t my = r.y; my < r.y + r.h; my += 32) {
                    smac_iso_draw_rect(fb, vw, vh, px, my, 15, 1, 0x28323CFFu);
                }
            }
        }
    }

    int32_t ix = r.x + pw;
    int32_t iw = r.w - 2 * pw;
    int32_t iy = r.y + 4;
    int32_t ih = r.h - 6;
    if (iw > 0 && ih > 0) {
        smac_iso_draw_rect(fb, vw, vh, ix, iy, iw, 1, 0x345430FFu);
        smac_iso_draw_rect(fb, vw, vh, ix, iy + ih - 1, iw, 1, 0x345430FFu);
        smac_iso_draw_rect(fb, vw, vh, ix, iy, 1, ih, 0x345430FFu);
        smac_iso_draw_rect(fb, vw, vh, ix + iw - 1, iy, 1, ih, 0x345430FFu);
        if (iw >= 4 && ih >= 4) {
            smac_iso_draw_rect(fb, vw, vh, ix + 1, iy + 1, iw - 2, 1, 0x1C301EFFu);
            smac_iso_draw_rect(fb, vw, vh, ix + 1, iy + ih - 2, iw - 2, 1, 0x1C301EFFu);
            smac_iso_draw_rect(fb, vw, vh, ix + 1, iy + 1, 1, ih - 2, 0x1C301EFFu);
            smac_iso_draw_rect(fb, vw, vh, ix + iw - 2, iy + 1, 1, ih - 2, 0x1C301EFFu);
        }
    }
}

void smac_ui_draw_popup_chrome(smac_iso_assets *assets, uint32_t *fb, unsigned vw, unsigned vh,
                               smac_ui_rect r)
{
    (void)assets;
    if (!fb || r.w < 12 || r.h < 12) return;
    draw_scanline_panel(fb, vw, vh, r, 0x09131EFFu, 0x02060BFFu);

    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, r.w, 1, 0x8E9AA6FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y, 1, r.h, 0x8E9AA6FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x, r.y + r.h - 1, r.w, 1, 0x182028FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 1, r.y, 1, r.h, 0x182028FFu);

    smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, r.w - 2, 1, 0x586470FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + 1, 1, r.h - 2, 0x586470FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + 1, r.y + r.h - 2, r.w - 2, 1, 0x2C3640FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 2, r.y + 1, 1, r.h - 2, 0x2C3640FFu);

    smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + 2, r.w - 4, 1, 0x3C4650FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + r.h - 3, r.w - 4, 1, 0x3C4650FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + 2, r.y + 2, 1, r.h - 4, 0x3C4650FFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 3, r.y + 2, 1, r.h - 4, 0x3C4650FFu);

    smac_iso_draw_rect(fb, vw, vh, r.x + 3, r.y + 3, r.w - 6, 1, 0x1C242CFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + 3, r.y + r.h - 4, r.w - 6, 1, 0x1C242CFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + 3, r.y + 3, 1, r.h - 6, 0x1C242CFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 4, r.y + 3, 1, r.h - 6, 0x1C242CFFu);

    int32_t cx[4] = { r.x, r.x + r.w - 4, r.x, r.x + r.w - 4 };
    int32_t cy[4] = { r.y, r.y, r.y + r.h - 4, r.y + r.h - 4 };
    for (int i = 0; i < 4; ++i) {
        smac_iso_draw_rect(fb, vw, vh, cx[i], cy[i], 4, 4, 0x6C7884FFu);
        smac_iso_draw_rect(fb, vw, vh, cx[i] + 1, cy[i] + 1, 2, 2, 0xB4C0CCFFu);
    }

    smac_iso_draw_rect(fb, vw, vh, r.x + 5, r.y + 5, r.w - 10, 1, 0x314E2CFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + 5, r.y + r.h - 6, r.w - 10, 1, 0x314E2CFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + 5, r.y + 5, 1, r.h - 10, 0x314E2CFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 6, r.y + 5, 1, r.h - 10, 0x314E2CFFu);

    smac_iso_draw_rect(fb, vw, vh, r.x + 6, r.y + 6, r.w - 12, 1, 0x1C301EFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + 6, r.y + r.h - 7, r.w - 12, 1, 0x1C301EFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + 6, r.y + 6, 1, r.h - 12, 0x1C301EFFu);
    smac_iso_draw_rect(fb, vw, vh, r.x + r.w - 7, r.y + 6, 1, r.h - 12, 0x1C301EFFu);
}

static void button(canvas c, smac_ui_rect r, const char *s, int selected)
{
    smac_ui_draw_button(c.assets, c.fb, c.vw, c.vh, r, s, selected);
}

static uint32_t faction_color(canvas c, uint8_t faction)
{
    return (smac_iso_faction_color_ex(c.assets, faction, SMAC_ISO_COLOR_PRIMARY) << 8) | 0xFFu;
}

static void draw_minimap_interior(canvas c, smac_ui_rect r, const smac_world *w, uint8_t f,
                                  uint32_t border_rgba)
{
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, r.h, 0x060A10FFu);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, 1, border_rgba);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y + r.h - 1, r.w, 1, border_rgba);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, 1, r.h, border_rgba);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + r.w - 1, r.y, 1, r.h, border_rgba);
    int32_t width = r.w - 2, height = r.h - 2;
    uint32_t cols = w->axis_x / 2u, rows = w->axis_y;
    if (!cols || !rows || width <= 0 || height <= 0) return;
    int32_t x_start = r.x + 1 < 0 ? -(r.x + 1) : 0;
    int32_t x_end = (int64_t)r.x + 1 + width > (int64_t)c.vw ? (int32_t)c.vw - (r.x + 1) : width;
    int32_t y_start = r.y + 1 < 0 ? -(r.y + 1) : 0;
    int32_t y_end = (int64_t)r.y + 1 + height > (int64_t)c.vh ? (int32_t)c.vh - (r.y + 1) : height;
    uint64_t whash = (c.assets && c.assets->terrain_cache_valid && c.assets->cache_viewer == f) ?
        c.assets->terrain_world_hash : smac_iso_world_terrain_hash(w, f);
    int cached = 0;
    int build_cache = 0;
    if (c.assets && c.assets->scratch_enabled &&
        (size_t)height <= SIZE_MAX / sizeof(uint32_t) / (size_t)width) {
        cached = c.assets->minimap_valid && c.assets->minimap_cache &&
            c.assets->minimap_world_hash == whash && c.assets->minimap_viewer == f &&
            c.assets->minimap_w == (unsigned)width && c.assets->minimap_h == (unsigned)height;
        if (!cached) {
            size_t need = (size_t)width * (size_t)height;
            if (need > c.assets->minimap_cap) {
                uint32_t *pixels = realloc(c.assets->minimap_cache, need * sizeof(*pixels));
                if (pixels) {
                    c.assets->minimap_cache = pixels;
                    c.assets->minimap_cap = need;
                }
            }
            build_cache = c.assets->minimap_cache && need <= c.assets->minimap_cap;
        }
    }
    const uint8_t *sight = (f && c.assets) ? smac_iso_get_sight_map(w, c.assets, f) : NULL;
    for (int32_t y = build_cache ? 0 : y_start; !cached && y < (build_cache ? height : y_end); ++y) {
        int32_t ty = (int32_t)((uint64_t)y * rows / height);
        int32_t odd = ty & 1;
        size_t row_off = build_cache ? (size_t)y * (size_t)width :
            (size_t)(r.y + 1 + y) * c.vw + (size_t)(r.x + 1);
        for (int32_t x = build_cache ? 0 : x_start; x < (build_cache ? width : x_end); ++x) {
            int32_t tx = (int32_t)(2 * ((uint64_t)x * cols / width)) + odd;
            uint32_t color = 0x06080CFFu;
            if (!f || smac_world_tile_visible(w, tx, ty, f)) {
                const smac_sim_tile *t = smac_world_tile_at_const(w, tx, ty);
                size_t tile_idx;
                int in_sight = !f || (sight ?
                    (!smac_world_tile_index(w, tx, ty, &tile_idx) && sight[tile_idx]) :
                    smac_world_tile_in_sight(w, tx, ty, f));
                color = t->altitude_level <= 1 ? 0x122646FFu :
                        t->altitude_level == 2 ? 0x1B395EFFu :
                        (in_sight && (t->items & SMAC_ITEM_FUNGUS)) ? 0x6E2C36FFu :
                        ((in_sight && (t->items & SMAC_ITEM_FOREST)) || (t->landmarks & SMAC_LM_JUNGLE)) ?
                        0x4C5E3CFFu : 0x6E563EFFu;
            }
            if (build_cache) c.assets->minimap_cache[row_off + (size_t)x] = color;
            else c.fb[row_off + (size_t)x] = color;
        }
    }
    if (build_cache) {
        c.assets->minimap_world_hash = whash;
        c.assets->minimap_viewer = f;
        c.assets->minimap_w = (unsigned)width;
        c.assets->minimap_h = (unsigned)height;
        c.assets->minimap_valid = 1;
        cached = 1;
    }
    if (cached && x_end > x_start) {
        for (int32_t y = y_start; y < y_end; ++y) {
            size_t row_off = (size_t)(r.y + 1 + y) * c.vw + (size_t)(r.x + 1);
            memcpy(c.fb + row_off + (size_t)x_start,
                   c.assets->minimap_cache + (size_t)y * (size_t)width + (size_t)x_start,
                   (size_t)(x_end - x_start) * sizeof(uint32_t));
        }
    }
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (!b->alive || b->x < 0 || (uint32_t)b->x >= w->axis_x ||
            (f && (!smac_world_tile_visible(w, b->x, b->y, f) ||
                   !smac_world_tile_in_sight(w, b->x, b->y, f)))) continue;
        /* Invert the pixel-to-tile sampling intervals to paint sampled bases. */
        int32_t x0 = (int32_t)(((uint64_t)(b->x / 2) * width + cols - 1) / cols);
        int32_t x1 = (int32_t)(((uint64_t)(b->x / 2 + 1) * width + cols - 1) / cols);
        int32_t y0 = (int32_t)(((uint64_t)b->y * height + rows - 1) / rows);
        int32_t y1 = (int32_t)(((uint64_t)(b->y + 1) * height + rows - 1) / rows);
        int32_t bw = 3, bh = 3;
        x0 = (x0 + x1 - bw) / 2;
        y0 = (y0 + y1 - bh) / 2;
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + x0, r.y + y0,
                           bw + 2, bh + 2, 0x04080EFFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x0, r.y + 1 + y0,
                           bw, bh, faction_color(c, b->faction_id));
    }
}

static void draw_minimap_footprint(canvas c, smac_ui_rect r, const smac_world *w,
                                   const smac_iso_camera *cam, unsigned map_vh)
{
    int32_t width = r.w - 2, height = r.h - 2;
    uint32_t cols = w->axis_x / 2u, rows = w->axis_y;
    if (!cols || !rows || width <= 0 || height <= 0) return;
    int32_t tw = cam->tile_w ? cam->tile_w : SMAC_ISO_DEFAULT_TILE_W;
    int32_t th = cam->tile_h ? cam->tile_h : SMAC_ISO_DEFAULT_TILE_H;
    int32_t hw = tw / 2, hh = th / 2;
    if (hw <= 0 || hh <= 0) return;
    /* Project the flat camera footprint; split its edges at the world seam. */
    int64_t world_px = (int64_t)w->axis_x * hw;
    int64_t left_px = (int64_t)cam->center_x * hw + cam->pan_px_x - c.vw / 2;
    left_px = (left_px % world_px + world_px) % world_px;
    int32_t x0 = (int32_t)(left_px * width / world_px);
    int64_t footprint_w = ((int64_t)c.vw * width + world_px - 1) / world_px;
    if (footprint_w < 1) footprint_w = 1;
    if (footprint_w >= width) { footprint_w = width; x0 = 0; }
    int32_t box_w = (int32_t)footprint_w;
    int64_t world_py = (int64_t)rows * hh;
    int64_t top_px = (int64_t)cam->center_y * hh + cam->pan_px_y - map_vh / 2;
    int64_t bottom_px = top_px + map_vh;
    if (top_px < 0) top_px = 0;
    if (top_px >= world_py) top_px = world_py - 1;
    if (bottom_px < 0) bottom_px = 0;
    if (bottom_px >= world_py) bottom_px = world_py - 1;
    int32_t y0 = (int32_t)(top_px * height / world_py);
    int32_t y1 = (int32_t)(bottom_px * height / world_py);
    if (y1 < y0) y1 = y0;
    for (int32_t i = 0; i < box_w; ++i) {
        int32_t x = (x0 + i) % width;
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x, r.y + 1 + y0, 1, 1, 0xE8F4FFFFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x, r.y + 1 + y1, 1, 1, 0xE8F4FFFFu);
    }
    int32_t x1 = (x0 + box_w - 1) % width;
    for (int32_t y = y0; y <= y1; ++y) {
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x0, r.y + 1 + y, 1, 1, 0xE8F4FFFFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 1 + x1, r.y + 1 + y, 1, 1, 0xE8F4FFFFu);
    }
}

static void draw_minimap(canvas c, smac_ui_rect r, const smac_world *w, uint8_t f,
                         const smac_iso_camera *cam, unsigned map_vh, uint32_t border_rgba)
{
    draw_minimap_interior(c, r, w, f, border_rgba);
    draw_minimap_footprint(c, r, w, cam, map_vh);
}

static void draw_bars(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                      const smac_world *w, const smac_sim_faction *f)
{
    char s[192];
    smac_ui_rect top = lay->top_bar, bottom = lay->bottom_bar;
    panel(c, top, steel, edge);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, top.x + 1, top.y + 1,
                       top.w >= 8 ? 6 : top.w - 2, top.h - 2, faction_color(c, ui->viewer_faction));
    snprintf(s, sizeof s, "%s  MY %" PRIu32 "  E:%" PRId32 "  T:%" PRIu32,
             f && f->formal_name[0] ? f->formal_name : "Player", w->year,
             f ? f->energy_credits : 0, f ? f->tech_count : 0);
    label(c, (smac_ui_rect){top.x + 12, top.y + 1, top.w - 18, top.h - 2}, s, 0);
    const char *status = ui->editor_paint_mode && !ui->status_msg[0] ? "PAINT" : ui->status_msg;
    int32_t status_w = smac_iso_measure_text(c.assets, status);
    if (status_w && status_w + smac_iso_measure_text(c.assets, s) + 24 <= top.w)
        label(c, (smac_ui_rect){top.x + top.w - status_w - 6, top.y + 1,
                               status_w, top.h - 2}, status, 0);

    panel(c, bottom, steel, edge);
    const smac_sim_unit *u = smac_ui_find_unit(w, ui->selected_unit_id);
    int32_t x = ui->cursor_x, y = ui->cursor_y;
    smac_tile_yield yield;
    if (u && u->faction_id == ui->viewer_faction) {
        snprintf(s, sizeof s, "%s HP:%d/%d MV:%d",
                 u->proto_id < w->proto_count ? w->protos[u->proto_id].name : "Unit",
                 u->hp, u->max_hp, u->moves_thirds / 3);
    } else if (smac_world_tile_in_sight(w, x, y, ui->viewer_faction) &&
               smac_world_tile_yield(w, x, y, ui->viewer_faction, &yield) == 0) {
        snprintf(s, sizeof s, "Tile (%" PRId32 ",%" PRId32 ") N:%" PRId32
                 " M:%" PRId32 " E:%" PRId32, x, y, yield.nutrients, yield.minerals, yield.energy);
    } else if (smac_world_tile_visible(w, x, y, ui->viewer_faction)) {
        snprintf(s, sizeof s, "Tile (%" PRId32 ",%" PRId32 ") Explored", x, y);
    } else {
        strcpy(s, "Unexplored");
    }
    label(c, (smac_ui_rect){bottom.x + 6, bottom.y + 1,
                          lay->bar_buttons[0].x - bottom.x - 12, bottom.h - 2}, s, 0);
    for (unsigned i = 0; i < SMAC_UI_BAR_COUNT; ++i) {
        const char *bar_label = i == SMAC_UI_BAR_END_TURN && ui->confirm_end_turn
            ? "End Turn?" : smac_ui_bar_label(i);
        button(c, lay->bar_buttons[i], bar_label, ui->bar_focus && ui->bar_index == i);
    }
}

typedef struct {
    int32_t width, height, top;
    int32_t bezel_width, bezel_height;
} console_scale;

static int32_t console_x(console_scale scale, int32_t x)
{
    return (int32_t)((int64_t)x * scale.width / scale.bezel_width);
}

static int32_t console_y(console_scale scale, int32_t y)
{
    return scale.top + (int32_t)((int64_t)y * scale.height / scale.bezel_height);
}

static smac_ui_rect console_rect(console_scale scale, int32_t x, int32_t y,
                                int32_t right, int32_t bottom)
{
    int32_t left = console_x(scale, x), top = console_y(scale, y);
    return (smac_ui_rect){left, top, console_x(scale, right) - left,
                          console_y(scale, bottom) - top};
}

static void console_label_colored(canvas c, console_scale scale, int32_t x, int32_t y,
                                  int32_t right, int32_t bottom, const char *s,
                                  int font_role, uint32_t rgba, int center)
{
    smac_ui_rect r = console_rect(scale, x, y, right, bottom);
    draw_label_ex(c.assets, font_role, c.fb, c.vw, c.vh, r, s, center, rgba);
}

static void console_label(canvas c, console_scale scale, int32_t x, int32_t y,
                          int32_t right, int32_t bottom, const char *s)
{
    console_label_colored(c, scale, x, y, right, bottom, s,
                          SMAC_ISO_FONT_UI, 0x68CC6AFFu, 0);
}

/* Keep chassis selection in sync with smac_iso_resolve_proto_voxel. */
static unsigned console_chassis_slot(const smac_world *w, const smac_sim_proto *p,
                                     uint8_t faction_id)
{
    unsigned triad = p ? p->triad : 0u;
    if (!faction_id || (p && p->is_psi_weapon))
        return triad == 1u ? 13u : triad == 2u ? 14u : 12u;
    if (!p) return 0u;
    if (p->plan == 8u) return 10u;
    if (p->plan == 9u) return 9u;
    if (p->plan == 11u) return 11u;

    enum { HOVERTANK = 2, CRUISER = 4, COPTER = 6, GRAVSHIP = 7, MISSILE = 8 };
    if (triad == 2u) {
        const smac_rules *r = w->rules;
        const smac_chassis *ch = r && r->chassis && p->chassis_id < r->chassis_count ?
            &r->chassis[p->chassis_id] : NULL;
        if (ch ? ch->missile : p->chassis_id == MISSILE) return 18u;
        if (ch ? ch->range == 1 : p->chassis_id == COPTER) return 6u;
        if (ch ? ch->range == 0 : p->chassis_id == GRAVSHIP) return 7u;
        return 5u;
    }
    if (triad == 1u) return p->chassis_id == CRUISER ? 4u : 3u;
    if (p->chassis_id == HOVERTANK) return 2u;
    return p->speed >= 2u ? 1u : 0u;
}

static uint32_t console_unit_frame(const smac_world *w, const smac_iso_assets *a,
                                   const smac_ui_state *ui, const smac_sim_proto *p,
                                   const smac_sim_unit *u, int *has_ui_anim)
{
    unsigned c_slot = console_chassis_slot(w, p, u->faction_id);
    uint32_t fc;
    if (a->has_chassis_cvr[c_slot]) {
        fc = a->chassis_cvrs[c_slot].frame_count;
    } else {
        unsigned slot = SMAC_ISO_MODEL_INFANTRY;
        if (p && p->plan == 8u) slot = SMAC_ISO_MODEL_COLONY;
        else if (p && p->plan == 9u) slot = SMAC_ISO_MODEL_FORMER;
        else if (!u->faction_id || (p && p->is_psi_weapon)) slot = SMAC_ISO_MODEL_NATIVE;
        else if (p && p->triad == 2u) slot = SMAC_ISO_MODEL_AIR;
        else if (p && p->triad == 1u) slot = SMAC_ISO_MODEL_FOIL;
        else if (p && p->speed >= 2u) slot = SMAC_ISO_MODEL_ROVER;
        fc = a->has_model[slot] ? a->models[slot].frame_count : 0u;
    }
    if (fc > 1u) *has_ui_anim = 1;
    return (ui && ui->anim_tick > 0u && fc > 1u) ?
        ((ui->anim_tick / 6u + u->id) % fc) : 0u;
}

static const smac_voxel_sprite *console_unit_voxel(const smac_world *w, smac_iso_assets *a,
                                                  const smac_ui_state *ui,
                                                  const smac_sim_proto *p,
                                                  const smac_sim_unit *u,
                                                  uint16_t uw, uint16_t uh)
{
    if (!a) return NULL;
    int has_ui_anim = 0;
    uint32_t frame_idx = console_unit_frame(w, a, ui, p, u, &has_ui_anim);
    if (has_ui_anim) a->last_frame_has_ui_anim = 1u;
    uint32_t rgb = smac_iso_faction_color_ex(a, u->faction_id, SMAC_ISO_COLOR_VEHICLE);
    /* UI previews use their own cache and must be ready for the current draw. */
    uint8_t bake_budget = a->voxel_bake_budget;
    a->voxel_bake_budget = 0;
    const smac_voxel_sprite *s = smac_iso_resolve_proto_voxel(
        w, a, &a->ui_voxel_cache, p, u->faction_id, frame_idx, 1, rgb, uw, uh, 1);
    a->voxel_bake_budget = bake_budget;
    return s;
}

static void draw_console_unit(canvas c, smac_ui_rect r, const smac_ui_state *ui, const smac_world *w,
                              const smac_sim_unit *u, const smac_sim_proto *p)
{
    const smac_voxel_sprite *s = console_unit_voxel(w, c.assets, ui, p, u, 56, 42);
    if (!s) return;
    smac_iso_sprite sprite = {.rgba = s->rgba, .w = s->width, .h = s->height};
    if (r.w <= 0 || r.h <= 0) return;
    int32_t sw = s->width, sh = s->height;
    if (sw > r.w) { sh = sh * r.w / sw; sw = r.w; }
    if (sh > r.h) { sw = sw * r.h / sh; sh = r.h; }
    if (sw <= 0 || sh <= 0) return;
    smac_iso_blit_sprite(c.fb, c.vw, c.vh, &sprite,
                         r.x + (r.w - sw) / 2, r.y + (r.h - sh) / 2,
                         (uint32_t)sw, (uint32_t)sh);
}

static const char *tile_terrain_desc(const smac_sim_tile *t)
{
    if (!t) return "";
    if (t->altitude_level <= 1) return "Ocean";
    if (t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX) return "Shelf";
    if (t->rockiness >= 2)
        return t->rainfall_raw >= 0x80u ? "Rocky & Rainy" :
               t->rainfall_raw >= 0x40u ? "Rocky & Moist" : "Rocky & Arid";
    if (t->rockiness == 1)
        return t->rainfall_raw >= 0x80u ? "Roll & Rainy" :
               t->rainfall_raw >= 0x40u ? "Roll & Moist" : "Roll & Arid";
    return t->rainfall_raw >= 0x80u ? "Flat & Rainy" :
           t->rainfall_raw >= 0x40u ? "Flat & Moist" : "Flat & Arid";
}

static const char *unit_morale_name(uint8_t morale)
{
    static const char *const names[] = {
        "Very Green", "Green", "Disciplined", "Hardened",
        "Veteran", "Commando", "Elite"
    };
    return names[morale < 7 ? morale : 6];
}

static const char *unit_order_desc(const smac_sim_unit *u)
{
    if (!u) return "";
    if (u->order >= SMAC_ORDER_TERRAFORM_BASE) return "Terraforming";
    switch (u->order) {
    case SMAC_ORDER_HOLD: return "Hold";
    case SMAC_ORDER_SENTRY: return "Sentry";
    case SMAC_ORDER_CONVOY_NUTRIENTS: return "Convoy N";
    case SMAC_ORDER_CONVOY_MINERALS: return "Convoy M";
    case SMAC_ORDER_CONVOY_ENERGY: return "Convoy E";
    case SMAC_ORDER_NONE: return "No Orders";
    default: return "Ready";
    }
}

static const char *tile_special_desc(const smac_sim_tile *t)
{
    if (!t) return NULL;
    if (t->items & SMAC_ITEM_BOREHOLE) return "Thermal Borehole";
    if (t->items & SMAC_ITEM_MONOLITH) return "Monolith";
    if (t->items & SMAC_ITEM_SUPPLY_POD) return "Unity Pod";
    if (t->items & SMAC_ITEM_FUNGUS) return "Xenofungus";
    if (t->items & SMAC_ITEM_SOLAR) return "Solar Collector";
    if (t->items & SMAC_ITEM_MINE) return "Mine";
    if (t->items & SMAC_ITEM_ENRICHER) return "Soil Enricher";
    if (t->items & SMAC_ITEM_FARM) return "Farm";
    if (t->items & SMAC_ITEM_FOREST) return "Forest";
    if (t->items & SMAC_ITEM_MAGTUBE) return "Mag Tube";
    if (t->items & SMAC_ITEM_ROAD) return "Road";
    if (t->items & SMAC_ITEM_RIVER) return "River";
    return NULL;
}

static void draw_crt_outline(canvas c, smac_ui_rect r, uint32_t border)
{
    if (r.w <= 1 || r.h <= 1) return;
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, 1, border);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y + r.h - 1, r.w, 1, border);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, 1, r.h, border);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + r.w - 1, r.y, 1, r.h, border);
}

static void draw_lavender_btn_ex(canvas c, smac_ui_rect r, const char *s, int active)
{
    smac_ui_draw_lavender_btn_ex(c.assets, c.fb, c.vw, c.vh, r, s, active, 0x050910FFu);
}

static void draw_lavender_btn(canvas c, smac_ui_rect r, const char *s)
{
    draw_lavender_btn_ex(c, r, s, 0);
}

static void draw_console_left(canvas c, console_scale scale, const smac_ui_layout *lay,
                              const smac_ui_state *ui, const smac_world *w, uint8_t id)
{
    char s[192];
    int32_t x = ui->cursor_x, y = ui->cursor_y;
    const smac_sim_unit *u = smac_ui_find_unit(w, ui->selected_unit_id);
    const smac_sim_tile *tile = smac_world_tile_at_const(w, x, y);
    int explored = tile && (!id || smac_world_tile_visible(w, x, y, id));
    int in_sight = explored && (!id || smac_world_tile_in_sight(w, x, y, id));
    smac_tile_yield yield;
    draw_crt_outline(c, console_rect(scale, 9, 64, 125, 242), 0x2E4B32FFu);
    draw_crt_outline(c, console_rect(scale, 129, 64, 240, 242), 0x2E4B32FFu);

    if (u && (!id || u->faction_id == id)) {
        const smac_sim_proto *p = u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
        draw_console_unit(c, console_rect(scale, 24, 66, 122, 128), ui, w, u, p);
        smac_ui_rect hp = console_rect(scale, 13, 68, 18, 108);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, hp.x, hp.y, hp.w, hp.h, 0x080C10FFu);
        if (hp.w > 2 && hp.h > 2) {
            int32_t hp_h = u->max_hp > 0 ? (int32_t)((int64_t)(hp.h - 2) * u->hp / u->max_hp) : 0;
            if (hp_h < 0) hp_h = 0;
            if (hp_h > hp.h - 2) hp_h = hp.h - 2;
            smac_iso_draw_rect(c.fb, c.vw, c.vh, hp.x + 1, hp.y + 1,
                               hp.w - 2, hp.h - 2, 0x18301AFFu);
            smac_iso_draw_rect(c.fb, c.vw, c.vh, hp.x + 1, hp.y + hp.h - 1 - hp_h,
                               hp.w - 2, hp_h, 0x94EE96FFu);
        }
        const char *order = u->order >= SMAC_ORDER_TERRAFORM_BASE ? "f" :
                            u->order == SMAC_ORDER_HOLD ? "H" :
                            u->order == SMAC_ORDER_SENTRY ? "L" :
                            (u->order >= SMAC_ORDER_CONVOY_NUTRIENTS &&
                             u->order <= SMAC_ORDER_CONVOY_ENERGY) ? "C" : "-";
        smac_ui_rect ob = console_rect(scale, 20, 68, 33, 82);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, ob.x, ob.y, ob.w, ob.h, 0x080C10FFu);
        if (ob.w > 2 && ob.h > 2)
            smac_iso_draw_rect(c.fb, c.vw, c.vh, ob.x + 1, ob.y + 1,
                               ob.w - 2, ob.h - 2, faction_color(c, u->faction_id));
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, ob, order, 1, 0xF5FAFFFFu);

        console_label_colored(c, scale, 12, 132, 124, 148, p ? p->name : "Unit",
                              SMAC_ISO_FONT_UI, 0x8CD662FFu, 1);
        if (p) {
            snprintf(s, sizeof s, "(%d-%d-%u)", p->offense, p->defense, (unsigned)p->speed);
            console_label_colored(c, scale, 12, 148, 124, 164, s,
                                  SMAC_ISO_FONT_UI, 0x8CD662FFu, 1);
        }
        console_label_colored(c, scale, 12, 164, 124, 180, unit_morale_name(u->morale),
                              SMAC_ISO_FONT_UI, 0xDCA850FFu, 0);
        const char *home = (u->home_base_id >= 0 && (size_t)u->home_base_id < w->base_count &&
                            w->bases[u->home_base_id].alive)
                           ? w->bases[u->home_base_id].name : "Independent";
        console_label(c, scale, 12, 180, 124, 196, home);
        if (u->moves_thirds % 3)
            snprintf(s, sizeof s, "Moves: %d %d/3", u->moves_thirds / 3, u->moves_thirds % 3);
        else
            snprintf(s, sizeof s, "Moves: %d", u->moves_thirds / 3);
        console_label(c, scale, 12, 196, 124, 212, s);
        console_label_colored(c, scale, 12, 212, 124, 228, unit_order_desc(u),
                              SMAC_ISO_FONT_UI, 0x7CD8C8FFu, 0);
    } else {
        console_label_colored(c, scale, 12, 82, 124, 98, "No Active Unit",
                              SMAC_ISO_FONT_UI, 0x78A898FFu, 1);
        console_label(c, scale, 12, 102, 124, 118, "Select unit or");
        console_label(c, scale, 12, 118, 124, 134, "click map tile");
    }

    if (explored) {
        smac_ui_rect pv = lay->console_tile_preview;
        smac_iso_draw_tile_preview(w, c.assets, x, y, id, c.fb, c.vw, c.vh,
                                   pv.x + pv.w / 2, pv.y + pv.h / 2,
                                   pv.w / 2 - 6, pv.h / 2 - 4);
        int32_t elev_m = tile->contour ? ((int32_t)tile->contour - 60) * 50 :
                                       ((int32_t)tile->altitude_level - 3) * 1000;
        snprintf(s, sizeof s, "Elev: %" PRId32 "m", elev_m);
        console_label(c, scale, 134, 138, 236, 152, s);
        console_label_colored(c, scale, 134, 154, 236, 170, tile_terrain_desc(tile),
                              SMAC_ISO_FONT_UI, 0x94EE96FFu, 0);
        if (in_sight && smac_world_tile_yield(w, x, y, id, &yield) == 0) {
            snprintf(s, sizeof s, "N:%" PRId32 " M:%" PRId32 " E:%" PRId32,
                     yield.nutrients, yield.minerals, yield.energy);
            console_label(c, scale, 134, 170, 236, 186, s);
        } else {
            console_label(c, scale, 134, 170, 236, 186, "Fog of war");
        }
        const char *spec = tile_special_desc(tile);
        if (spec)
            console_label_colored(c, scale, 134, 186, 236, 202, spec,
                                  SMAC_ISO_FONT_UI, 0xDCA850FFu, 0);
        snprintf(s, sizeof s, "(%" PRId32 ",%" PRId32 ")", x, y);
        smac_ui_rect rect = console_rect(scale, 134, 222, 236, 238);
        int32_t tw = smac_iso_measure_text_ex(c.assets, SMAC_ISO_FONT_UI, s);
        int32_t draw_x = rect.x + rect.w - tw;
        if (draw_x < rect.x) draw_x = rect.x;
        int32_t lh = smac_iso_font_line_height(c.assets, SMAC_ISO_FONT_UI);
        int32_t draw_y = rect.y + (rect.h - lh) / 2;
        smac_iso_draw_text_ex(c.assets, SMAC_ISO_FONT_UI, c.fb, c.vw, c.vh, draw_x, draw_y, s, 0x94EE96FFu);
    } else {
        console_label_colored(c, scale, 134, 96, 236, 114, "Unexplored",
                              SMAC_ISO_FONT_UI, 0x78A898FFu, 1);
    }
}

static uint32_t gather_tile_stack(const smac_world *w, int32_t x, int32_t y,
                                  uint8_t viewer_faction, uint8_t map_viewer,
                                  const smac_sim_base **out_base,
                                  const smac_sim_unit **out_units, size_t max_units)
{
    *out_base = NULL;
    uint32_t count = 0;
    if (!w || (map_viewer && !smac_world_tile_visible(w, x, y, map_viewer))) return 0;
    int in_sight = !map_viewer || smac_world_tile_in_sight(w, x, y, map_viewer);
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        if (b->alive && b->x == x && b->y == y &&
            (!viewer_faction || b->faction_id == viewer_faction || in_sight)) {
            *out_base = b;
            break;
        }
    }
    for (size_t i = 0; i < w->unit_count && count < max_units; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->x != x || u->y != y) continue;
        if (viewer_faction && u->faction_id != viewer_faction && !in_sight) continue;
        out_units[count++] = u;
    }
    return count;
}

static void draw_stack_card(canvas c, smac_ui_rect r, const smac_ui_state *ui,
                            const smac_world *w, const smac_sim_base *b,
                            const smac_sim_unit *u, int is_colony_action, int focused)
{
    if (!b && !u && !is_colony_action && !focused) return;
    uint32_t bg = (u && u->id == ui->selected_unit_id) ? 0x132638FFu : 0x0A1520FFu;
    uint32_t rim = focused ? focus : (u && u->id == ui->selected_unit_id) ? 0xDCA850FFu : 0x2E4B32FFu;
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, r.h, bg);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, r.w, 1, rim);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y + r.h - 1, r.w, 1, rim);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, 1, r.h, rim);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + r.w - 1, r.y, 1, r.h, rim);

    if (b) {
        unsigned tier = (unsigned)(b->pop_size / 3u);
        if (tier > 5u) tier = 5u;
        const smac_iso_sprite *bsp = (b->faction_id < 8 && c.assets)
            ? &c.assets->faction_art[b->faction_id].base_sprites[tier][0] : NULL;
        int32_t area_h = r.h - 15;
        if (bsp && bsp->rgba && bsp->w && bsp->h && area_h > 8) {
            uint32_t dw = (uint32_t)(r.w - 12);
            uint32_t dh = (uint32_t)(area_h - 4);
            smac_iso_blit_sprite(c.fb, c.vw, c.vh, bsp,
                                 r.x + (r.w - (int32_t)dw) / 2,
                                 r.y + 2 + (area_h - (int32_t)dh) / 2, dw, dh);
        } else {
            smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x + 12, r.y + 8, r.w - 24, area_h - 12,
                               faction_color(c, b->faction_id));
        }
        char pop[16];
        snprintf(pop, sizeof pop, "%u", (unsigned)b->pop_size);
        smac_ui_rect pb = {r.x + 3, r.y + 3, 14, 12};
        smac_iso_draw_rect(c.fb, c.vw, c.vh, pb.x, pb.y, pb.w, pb.h, faction_color(c, b->faction_id));
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, pb, pop, 1, 0xFFFFFFFFu);
        draw_label_ex(c.assets, SMAC_ISO_FONT_UI, c.fb, c.vw, c.vh,
                      (smac_ui_rect){r.x + 2, r.y + r.h - 14, r.w - 4, 13},
                      b->name, 1, 0x94EE96FFu);
    } else if (u) {
        const smac_sim_proto *p = u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
        const smac_voxel_sprite *vs = console_unit_voxel(w, c.assets, ui, p, u, 38, 28);
        if (vs) {
            smac_iso_sprite sp = {.rgba = vs->rgba, .w = vs->width, .h = vs->height};
            smac_iso_blit_sprite(c.fb, c.vw, c.vh, &sp,
                                 r.x + (r.w - (int32_t)vs->width) / 2,
                                 r.y + ((r.h - 15) - (int32_t)vs->height) / 2,
                                 vs->width, vs->height);
        }
        smac_ui_rect hp = {r.x + 3, r.y + 4, 3, r.h - 20};
        if (hp.h > 4) {
            int32_t fill_h = u->max_hp > 0 ? (int32_t)((int64_t)hp.h * u->hp / u->max_hp) : 0;
            if (fill_h > hp.h) fill_h = hp.h;
            smac_iso_draw_rect(c.fb, c.vw, c.vh, hp.x, hp.y, hp.w, hp.h, 0x1A2E20FFu);
            smac_iso_draw_rect(c.fb, c.vw, c.vh, hp.x, hp.y + hp.h - fill_h, hp.w, fill_h, 0x94EE96FFu);
        }
        draw_label_ex(c.assets, SMAC_ISO_FONT_UI, c.fb, c.vw, c.vh,
                      (smac_ui_rect){r.x + 2, r.y + r.h - 14, r.w - 4, 13},
                      p ? p->name : "Unit", 1,
                      u->id == ui->selected_unit_id ? 0xFFFFFFFFu : 0x68CC6AFFu);
    } else if (is_colony_action) {
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                      (smac_ui_rect){r.x + 4, r.y + 8, r.w - 8, 18},
                      "FOUND", 1, 0xDCA850FFu);
        draw_label_ex(c.assets, SMAC_ISO_FONT_UI, c.fb, c.vw, c.vh,
                      (smac_ui_rect){r.x + 4, r.y + 28, r.w - 8, 18},
                      "BASE", 1, 0x94EE96FFu);
    }
}

static void draw_console_contents(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                                  const smac_world *w, const smac_sim_faction *f, uint8_t id,
                                  uint8_t map_viewer, int draw_footprint)
{
    int32_t by = lay->console_panel.y;
    uint32_t bh = (uint32_t)lay->console_panel.h;
    console_scale scale = {(int32_t)c.vw, (int32_t)bh, by, SMAC_UI_CONSOLE_REF_W, SMAC_UI_CONSOLE_REF_H};
    const smac_ui_rect backings[] = {
        console_rect(scale, 5, 57, 243, 250),
        console_rect(scale, 244, 67, 779, 250),
        console_rect(scale, 780, 57, 1018, 250)
    };
    for (size_t i = 0; i < sizeof backings / sizeof backings[0]; ++i) {
        smac_ui_rect r = backings[i];
        draw_scanline_panel(c.fb, c.vw, c.vh, r, 0x060C14FFu, 0x0A1420FFu);
    }
    smac_iso_blit_console_bezel(c.assets, c.fb, c.vw, c.vh, by, c.vw, bh);
    draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                  lay->bar_buttons[SMAC_UI_BAR_MENU], "MENU", 1,
                  (ui->bar_focus && ui->bar_index == SMAC_UI_BAR_MENU) ? 0x48D0F0FFu : 0xDCA850FFu);
    draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                  lay->console_commlink_btn, "COMMLINK", 1, 0xDCA850FFu);

    draw_console_left(c, scale, lay, ui, w, id);

    draw_crt_outline(c, console_rect(scale, 258, 72, 496, 168), 0x2E4B32FFu);
    draw_crt_outline(c, console_rect(scale, 502, 72, 728, 168), 0x2E4B32FFu);
    char s[192];
    int32_t credits = f ? f->energy_credits : 0;
    snprintf(s, sizeof s, "M.Y. %" PRIu32 "  %s", w->year,
             f && f->formal_name[0] ? f->formal_name : "Player");
    console_label_colored(c, scale, 264, 76, 492, 92, s,
                          SMAC_ISO_FONT_UI, 0x94EE96FFu, 0);
    uint8_t ae = f ? f->alloc_econ : 50u;
    uint8_t ap = f ? f->alloc_psych : 0u;
    uint8_t al = f ? f->alloc_labs : 50u;
    if (ap > 0u)
        snprintf(s, sizeof s, "Econ: %u%%  Psych: %u%%  Labs: %u%%",
                 (unsigned)ae, (unsigned)ap, (unsigned)al);
    else
        snprintf(s, sizeof s, "Econ: %u%%  Labs: %u%%",
                 (unsigned)ae, (unsigned)al);
    console_label(c, scale, 264, 96, 492, 114, s);
    snprintf(s, sizeof s, "Energy: %" PRId32 " EC   Techs: %" PRIu32,
             credits, f ? f->tech_count : 0);
    console_label(c, scale, 264, 116, 492, 134, s);

    int has_movable = 0;
    size_t fac_bases = 0, fac_units = 0;
    for (size_t i = 0; i < w->base_count; ++i)
        if (w->bases[i].alive && w->bases[i].faction_id == id) ++fac_bases;
    for (size_t i = 0; i < w->unit_count; ++i) {
        if (w->units[i].alive && w->units[i].faction_id == id) {
            ++fac_units;
            if (w->units[i].moves_thirds > 0 && w->units[i].order == SMAC_ORDER_NONE)
                has_movable = 1;
        }
    }
    snprintf(s, sizeof s, "Bases: %zu   Active Units: %zu", fac_bases, fac_units);
    console_label(c, scale, 264, 136, 492, 154, s);

    if (ui->status_msg[0]) {
        console_label_colored(c, scale, 508, 78, 724, 102, ui->status_msg,
                              SMAC_ISO_FONT_UI, 0x94EE96FFu, 0);
    } else if (ui->editor_paint_mode) {
        console_label_colored(c, scale, 508, 78, 724, 102, "EDITOR PAINT MODE",
                              SMAC_ISO_FONT_BOLD, 0xDCA850FFu, 0);
    } else {
        console_label(c, scale, 508, 78, 724, 98,
                      has_movable ? "Awaiting unit orders" : "All units ordered");
        if (f && f->research_target >= 0 && w->rules && w->rules->techs &&
            (uint32_t)f->research_target < w->rules->tech_count) {
            snprintf(s, sizeof s, "Research: %s", w->rules->techs[f->research_target].name);
            console_label_colored(c, scale, 508, 100, 724, 120, s,
                                  SMAC_ISO_FONT_UI, 0x7CD8C8FFu, 0);
        }
    }
    draw_lavender_btn(c, lay->console_m_btn, "M");
    draw_lavender_btn(c, lay->console_i_btn, "I");

    smac_ui_rect hdiv = console_rect(scale, 250, 176, 774, 178);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, hdiv.x, hdiv.y, hdiv.w, hdiv.h > 0 ? hdiv.h : 1, 0x2E4B32FFu);

    const smac_sim_base *tile_base = NULL;
    const smac_sim_unit *stack_units[6] = {0};
    uint32_t stack_cnt = gather_tile_stack(w, ui->cursor_x, ui->cursor_y, id, map_viewer,
                                           &tile_base, stack_units, 6);
    const smac_sim_unit *sel_u = smac_ui_find_unit(w, ui->selected_unit_id);
    const smac_sim_proto *sel_p = (sel_u && sel_u->faction_id == id && sel_u->proto_id < w->proto_count)
                                  ? &w->protos[sel_u->proto_id] : NULL;
    draw_crt_outline(c, console_rect(scale, 254, 184, 770, 248), 0x2E4B32FFu);
    for (unsigned k = 0; k < 6u; ++k) {
        const smac_sim_base *cb = (k == 0u) ? tile_base : NULL;
        const smac_sim_unit *cu = NULL;
        if (!cb) {
            uint32_t uidx = tile_base ? (k - 1u) : k;
            if (uidx < stack_cnt) cu = stack_units[uidx];
        }
        int colony_btn = (!tile_base && k == 1u && !cu && sel_p && sel_p->plan == 8);
        int is_focused = ui->bar_focus &&
            ((k == 0u && ui->bar_index == SMAC_UI_BAR_OPEN_BASE) ||
             (k == 1u && ui->bar_index == SMAC_UI_BAR_FOUND_BASE));
        draw_stack_card(c, lay->console_stack_cards[k], ui, w, cb, cu, colony_btn, is_focused);
    }

    smac_ui_rect et_r = lay->bar_buttons[SMAC_UI_BAR_END_TURN];
    int et_lit = ui->confirm_end_turn || !has_movable ||
                 (ui->bar_focus && ui->bar_index == SMAC_UI_BAR_END_TURN);
    const smac_iso_sprite *et_sp = et_lit && c.assets->btn_turn_lit.rgba ? &c.assets->btn_turn_lit :
                                   c.assets->btn_turn_dim.rgba ? &c.assets->btn_turn_dim : NULL;
    if (et_sp) {
        smac_iso_blit_sprite(c.fb, c.vw, c.vh, et_sp, et_r.x, et_r.y,
                             (uint32_t)et_r.w, (uint32_t)et_r.h);
        if (ui->confirm_end_turn) {
            smac_ui_draw_panel(c.fb, c.vw, c.vh, et_r, 0x381C08FFu, 0xFFD848FFu);
            draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                          et_r, "END TURN?", 1, 0xFFD848FFu);
        } else {
            draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                          et_r, "TURN COMPLETE", 1, et_lit ? 0xFFE070FFu : 0xDCA850FFu);
            if (ui->bar_focus && ui->bar_index == SMAC_UI_BAR_END_TURN) {
                smac_iso_draw_rect(c.fb, c.vw, c.vh, et_r.x, et_r.y, et_r.w, 1, focus);
                smac_iso_draw_rect(c.fb, c.vw, c.vh, et_r.x, et_r.y + et_r.h - 1, et_r.w, 1, focus);
            }
        }
    } else {
        button(c, et_r, ui->confirm_end_turn ? "End Turn?" : "TURN COMPLETE", et_lit);
    }

    if (ui->show_minimap) {
        draw_minimap_interior(c, lay->minimap, w, map_viewer, 0xCCD8E4FFu);
        if (draw_footprint)
            draw_minimap_footprint(c, lay->minimap, w, &ui->cam,
                                   lay->bottom_bar.y > 0 ? (unsigned)lay->bottom_bar.y : c.vh);
    } else
        draw_crt_outline(c, lay->minimap, 0x2E4B32FFu);

    smac_ui_rect rdiv = console_rect(scale, 786, 207, 1012, 208);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, rdiv.x, rdiv.y, rdiv.w, rdiv.h > 0 ? rdiv.h : 1, 0x284C54FFu);

    snprintf(s, sizeof s, "Mission Year %" PRIu32, w->year);
    console_label_colored(c, scale, 786, 211, 900, 227, s,
                          SMAC_ISO_FONT_UI, 0x94EE96FFu, 0);
    snprintf(s, sizeof s, "Energy: %" PRId32, credits);
    console_label_colored(c, scale, 786, 227, 900, 243, s,
                          SMAC_ISO_FONT_UI, 0x68CC6AFFu, 0);

    const smac_iso_sprite *gl_sp = &c.assets->btn_globe[ui->show_minimap ? 1 : 0];
    if (gl_sp->rgba && gl_sp->w && gl_sp->h)
        smac_iso_blit_sprite(c.fb, c.vw, c.vh, gl_sp, lay->console_globe_btn.x,
                             lay->console_globe_btn.y,
                             (uint32_t)lay->console_globe_btn.w,
                             (uint32_t)lay->console_globe_btn.h);
    else
        button(c, lay->console_globe_btn, "G", ui->show_minimap);

    const smac_iso_sprite *gr_sp = &c.assets->btn_grid[ui->prefs.show_grid ? 1 : 0];
    if (gr_sp->rgba && gr_sp->w && gr_sp->h)
        smac_iso_blit_sprite(c.fb, c.vw, c.vh, gr_sp, lay->console_grid_btn.x,
                             lay->console_grid_btn.y,
                             (uint32_t)lay->console_grid_btn.w,
                             (uint32_t)lay->console_grid_btn.h);
    else
        button(c, lay->console_grid_btn, "#", ui->prefs.show_grid);
}

static uint64_t mix_u64(uint64_t h, uint64_t v)
{
    h ^= v + UINT64_C(0x9e3779b97f4a7c15) + (h << 6) + (h >> 2);
    return h;
}

static uint64_t mix_str(uint64_t h, const char *s)
{
    while (*s) h = mix_u64(h, (unsigned char)*s++);
    return mix_u64(h, 0);
}

static uint64_t mix_console_unit(uint64_t h, const smac_world *w,
                                 const smac_iso_assets *a, const smac_ui_state *ui,
                                 const smac_sim_unit *u, int *has_ui_anim)
{
    h = mix_u64(h, u != NULL);
    if (!u) return h;
#define MIX_UNIT(field) h = mix_u64(h, (uint64_t)u->field)
    MIX_UNIT(id); MIX_UNIT(proto_id); MIX_UNIT(hp); MIX_UNIT(max_hp);
    MIX_UNIT(moves_thirds); MIX_UNIT(order); MIX_UNIT(morale);
    MIX_UNIT(faction_id); MIX_UNIT(home_base_id);
#undef MIX_UNIT
    if (u->home_base_id >= 0 && (size_t)u->home_base_id < w->base_count) {
        const smac_sim_base *b = &w->bases[u->home_base_id];
        h = mix_u64(h, b->alive);
        if (b->alive) h = mix_str(h, b->name);
    }
    const smac_sim_proto *p = u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
    if (p) {
        h = mix_str(h, p->name);
        h = mix_u64(h, (uint64_t)p->offense); h = mix_u64(h, (uint64_t)p->defense);
        h = mix_u64(h, p->speed); h = mix_u64(h, p->plan);
        h = mix_u64(h, p->triad); h = mix_u64(h, p->is_psi_weapon);
        h = mix_u64(h, p->chassis_id); h = mix_u64(h, p->weapon_id);
        h = mix_u64(h, p->ability_flags);
    }
    return mix_u64(h, console_unit_frame(w, a, ui, p, u, has_ui_anim));
}

static void draw_console(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                         const smac_world *w, const smac_sim_faction *f, uint8_t id,
                         uint8_t map_viewer)
{
    int has_ui_anim = 0;
    int32_t by = lay->console_panel.y;
    int32_t height = lay->console_panel.h;
    if (!c.assets || !c.assets->scratch_enabled || by < 0 || height <= 0 ||
        (uint64_t)(unsigned)by + (unsigned)height > c.vh ||
        c.vw > SIZE_MAX / sizeof(uint32_t) / (unsigned)height) {
        draw_console_contents(c, lay, ui, w, f, id, map_viewer, 1);
        return;
    }
    unsigned bh = (unsigned)height;
    uint64_t key = UINT64_C(0xcbf29ce484222325);
#define MIX(v) (key = mix_u64(key, (uint64_t)(v)))
    MIX(c.vw); MIX(bh); MIX(by); MIX(id); MIX(map_viewer);
    MIX(w->year); MIX(w->base_count); MIX(w->unit_count);
    MIX(f != NULL);
    if (f) {
        MIX(f->energy_credits); MIX(f->alloc_econ); MIX(f->alloc_psych); MIX(f->alloc_labs);
        MIX(f->tech_count); MIX(f->research_target); key = mix_str(key, f->formal_name);
        if (f->research_target >= 0 && w->rules && w->rules->techs &&
            (uint32_t)f->research_target < w->rules->tech_count)
            key = mix_str(key, w->rules->techs[f->research_target].name);
    }
    MIX(ui->cursor_x); MIX(ui->cursor_y); MIX(ui->selected_unit_id);
    MIX(ui->bar_focus); MIX(ui->bar_index); MIX(ui->confirm_end_turn);
    MIX(ui->show_minimap); MIX(ui->prefs.show_grid); MIX(ui->editor_paint_mode);
    key = mix_str(key, ui->status_msg);
    MIX(c.assets->console_assets_gen); MIX(c.assets->faction_assets_gen);
    MIX(c.assets->terrain_assets_gen); MIX(c.assets->has_font); MIX(c.assets->has_bold_font);
    MIX(c.assets->terrain_cache_valid && c.assets->cache_viewer == map_viewer ?
        c.assets->terrain_world_hash : smac_iso_world_terrain_hash(w, map_viewer));
    const smac_sim_base *tile_base = NULL;
    const smac_sim_unit *stack_units[6] = {0};
    uint32_t stack_cnt = gather_tile_stack(w, ui->cursor_x, ui->cursor_y, id, map_viewer,
                                           &tile_base, stack_units, 6);
    size_t fac_bases = 0, fac_units = 0;
    int has_movable = 0;
    for (size_t i = 0; i < w->base_count; ++i) {
        const smac_sim_base *b = &w->bases[i];
        MIX(b->alive);
        if (!b->alive) continue;
        MIX(b->id); MIX(b->faction_id); MIX(b->x); MIX(b->y);
        if (b->faction_id == id) ++fac_bases;
        if (b == tile_base || b->faction_id == id) {
            key = mix_str(key, b->name); MIX(b->pop_size);
        }
    }
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->faction_id == id) {
            ++fac_units;
            if (u->moves_thirds > 0 && u->order == SMAC_ORDER_NONE) has_movable = 1;
        }
    }
    MIX(fac_bases); MIX(fac_units); MIX(has_movable);
    const smac_sim_tile *tile = smac_world_tile_at_const(w, ui->cursor_x, ui->cursor_y);
    MIX(tile != NULL);
    if (tile) {
        MIX(tile->altitude_level); MIX(tile->contour); MIX(tile->region);
        MIX(tile->rockiness); MIX(tile->rainfall_raw); MIX(tile->sav_climate);
        MIX(tile->items); MIX(tile->landmarks); MIX(tile->visibility_mask); MIX(tile->owner);
        MIX(smac_world_tile_visible(w, ui->cursor_x, ui->cursor_y, id));
        MIX(smac_world_tile_in_sight(w, ui->cursor_x, ui->cursor_y, id));
        smac_tile_yield yield;
        int result = smac_world_tile_yield(w, ui->cursor_x, ui->cursor_y, id, &yield);
        MIX(result);
        if (result == 0) { MIX(yield.nutrients); MIX(yield.minerals); MIX(yield.energy); }
    }
    const smac_sim_unit *selected = smac_ui_find_unit(w, ui->selected_unit_id);
    if (selected && id && selected->faction_id != id) selected = NULL;
    key = mix_console_unit(key, w, c.assets, ui, selected, &has_ui_anim);
    MIX(stack_cnt);
    unsigned unit_cards = tile_base ? 5u : 6u;
    for (uint32_t i = 0; i < stack_cnt && i < unit_cards; ++i)
        key = mix_console_unit(key, w, c.assets, ui, stack_units[i], &has_ui_anim);
    MIX(tile_base != NULL);
    if (tile_base) {
        MIX(tile_base->id); key = mix_str(key, tile_base->name);
        MIX(tile_base->pop_size); MIX(tile_base->faction_id);
    }
#undef MIX
    smac_iso_assets *a = c.assets;
    if (has_ui_anim) a->last_frame_has_ui_anim = 1u;
    if (!(a->console_surface_valid && a->console_surface_rgba &&
          (!ui->show_minimap || (a->minimap_valid && a->minimap_cache)) &&
          a->console_surface_w == c.vw && a->console_surface_h == bh &&
          a->console_surface_y == by && a->console_surface_key == key)) {
        size_t need = (size_t)c.vw * bh;
        if (need > a->console_surface_cap) {
            uint32_t *pixels = realloc(a->console_surface_rgba, need * sizeof *pixels);
            if (!pixels) {
                draw_console_contents(c, lay, ui, w, f, id, map_viewer, 1);
                return;
            }
            a->console_surface_rgba = pixels;
            a->console_surface_cap = need;
        }
        uint32_t *surf = a->console_surface_rgba;
        if (!surf) {
            draw_console_contents(c, lay, ui, w, f, id, map_viewer, 1);
            return;
        }
        memset(surf, 0, need * sizeof *surf);
        smac_ui_layout slay = *lay;
        slay.console_panel.y -= by; slay.minimap.y -= by;
        slay.console_tile_preview.y -= by;
        for (unsigned i = 0; i < SMAC_UI_BAR_COUNT; ++i) slay.bar_buttons[i].y -= by;
        slay.console_commlink_btn.y -= by; slay.console_m_btn.y -= by;
        slay.console_i_btn.y -= by; slay.console_globe_btn.y -= by;
        slay.console_grid_btn.y -= by;
        for (unsigned i = 0; i < 6u; ++i) slay.console_stack_cards[i].y -= by;
        canvas sc = {a, surf, c.vw, bh};
        draw_console_contents(sc, &slay, ui, w, f, id, map_viewer, 0);
        a->console_surface_w = c.vw; a->console_surface_h = bh;
        a->console_surface_y = by; a->console_surface_key = key;
        a->console_surface_valid = 1;
    }
    const uint32_t *surf = a->console_surface_rgba;
    unsigned opaque_y = (a->console_scaled_rgba && a->console_scaled_w == c.vw &&
                         a->console_scaled_h == bh) ? a->console_opaque_y : bh;
    if (opaque_y > bh) opaque_y = bh;
    for (unsigned y = 0; y < opaque_y; ++y)
        for (unsigned x = 0; x < c.vw; ++x) {
            uint32_t px = surf[(size_t)y * c.vw + x];
            if (px & 0xFFu) c.fb[((size_t)by + y) * c.vw + x] = px;
        }
    for (unsigned y = opaque_y; y < bh; ++y)
        memcpy(c.fb + ((size_t)by + y) * c.vw, surf + (size_t)y * c.vw,
               (size_t)c.vw * sizeof(uint32_t));
    if (ui->show_minimap)
        draw_minimap_footprint(c, lay->minimap, w, &ui->cam,
                               lay->bottom_bar.y > 0 ? (unsigned)lay->bottom_bar.y : c.vh);
}

static void prod_row(canvas c, smac_ui_rect r, const char *s, int selected)
{
    panel(c, r, button_bg, selected ? focus : edge);
    label(c, (smac_ui_rect){r.x + 4, r.y + 1, r.w - 8, r.h - 2}, s, 0);
}

static void draw_base_info(canvas c, smac_ui_rect r, const smac_world *w,
                           const smac_sim_base *b)
{
    if (r.h < 12) return;
    size_t present = 0, supported = 0, facilities = 0, projects = 0;
    size_t base_idx = (size_t)(b - w->bases);
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != b->faction_id) continue;
        if (u->x == b->x && u->y == b->y) ++present;
        if (u->home_base_id >= 0 && (size_t)u->home_base_id == base_idx) ++supported;
    }
    for (size_t id = 0; id < 64 * (sizeof b->facilities_mask / sizeof b->facilities_mask[0]); ++id) {
        if (!(b->facilities_mask[id / 64] & (UINT64_C(1) << (id % 64)))) continue;
        if (w->rules && w->rules->facilities && id < w->rules->facility_count &&
            w->rules->facilities[id].is_project) ++projects;
        else ++facilities;
    }
    int32_t commerce = smac_world_base_commerce(w, b->id);
    int32_t text_h = text_height(c, SMAC_ISO_FONT_UI,
        c.assets && c.assets->has_font ? c.assets->font.pixel_size : 7);
    char s[160];
    if (r.h >= 2 * text_h) {
        snprintf(s, sizeof s, "Commerce:%" PRId32 " Ineff:%" PRId32 " Eco:%" PRId32 " Spec:%u",
                 commerce, b->energy_ineff, b->eco_damage, (unsigned)b->specialist_count);
        label(c, (smac_ui_rect){r.x, r.y, r.w, text_h}, s, 0);
        r.y += text_h;
        r.h = text_h;
        snprintf(s, sizeof s, "Present:%zu Supported:%zu Fac/Proj:%zu/%zu",
                 present, supported, facilities, projects);
    } else {
        snprintf(s, sizeof s, "Com:%" PRId32 " Ineff:%" PRId32 " Eco:%" PRId32
                 " Sp:%u P/S:%zu/%zu F/P:%zu/%zu", commerce, b->energy_ineff, b->eco_damage,
                 (unsigned)b->specialist_count, present, supported, facilities, projects);
    }
    label(c, r, s, 0);
}

static void draw_base_aerial(canvas c, smac_ui_rect box, const smac_world *w,
                             const smac_sim_base *b);
static void draw_base_psych(canvas c, smac_ui_rect box, const smac_world *w,
                            const smac_sim_base *b);

static void append_base_status(char *s, size_t size, const smac_world *w,
                               const smac_sim_base *b)
{
    size_t len = strlen(s);
    if (b->nerve_staple_turns > 0 && len < size)
        snprintf(s + len, size - len, " STAPLED");
    const smac_sim_faction *f = b->faction_id < SMAC_SIM_MAX_FACTIONS
        ? &w->factions[b->faction_id] : NULL;
    len = strlen(s);
    if (f && (f->sat_hydro || f->sat_nessus || f->sat_power || f->sat_defense) && len < size)
        snprintf(s + len, size - len, " SAT %u/%u/%u/%u", (unsigned)f->sat_hydro,
                 (unsigned)f->sat_nessus, (unsigned)f->sat_power, (unsigned)f->sat_defense);
}

static void draw_base_compact(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                      const smac_world *w, const smac_sim_base *b)
{
    char s[192];
    smac_ui_rect p = lay->base_panel;
    panel(c, p, 0x121B28FFu, 0x5288B0FFu);
    snprintf(s, sizeof s, "%s  Pop:%u  N:%" PRId32 "(%" PRId32 ") M:%" PRId32
             "(%" PRId32 ") E:%" PRId32 " Ec:%" PRId32 " Lb:%" PRId32
             " Ps:%" PRId32 " Drones:%u Talents:%u%s%s",
             b->name, (unsigned)b->pop_size, b->nutrients_net, b->nutrients_stored,
             b->minerals_net, b->minerals_stored, b->energy_net, b->economy_out, b->labs_out,
             b->psych_out, (unsigned)b->drones, (unsigned)b->talents,
             b->state_flags & SMAC_BASE_FLAG_RIOT ? " RIOT" : "",
             b->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE ? " GA" : "");
    append_base_status(s, sizeof s, w, b);
    label(c, (smac_ui_rect){p.x + 10, p.y + 4, p.w - 20, 42}, s, 0);
    if (ui->base_view_mode != 0) {
        int32_t y = p.y + 52;
        int32_t bottom = lay->base_info_box.y - 2;
        if (bottom > lay->base_close_btn.y - 2) bottom = lay->base_close_btn.y - 2;
        smac_ui_rect box = {p.x + 14, y, p.w / 2 - 20, bottom - y};
        if (box.w > 0 && box.h > 0) {
            if (ui->base_view_mode == 1) draw_base_aerial(c, box, w, b);
            else draw_base_psych(c, box, w, b);
        }
    }
    for (uint8_t i = 0; ui->base_view_mode == 0 && i < SMAC_SIM_BASE_RADIUS_TILES; ++i) {
        int32_t dx, dy;
        if (smac_world_base_radius_offset(i, &dx, &dy) != 0) continue;
        int32_t x = b->x + dx, y = b->y + dy;
        const smac_sim_tile *t = smac_world_tile_at_const(w, x, y);
        uint32_t bg = !t ? 0x080C12FFu : t->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ? sea :
                      t->rockiness == 2 ? 0x695032FFu : land;
        uint32_t border = i == 0 || (b->worked_mask & (1u << i)) ? 0xF0C840FFu : edge;
        if (ui->base_focus_zone == 0 && ui->base_radius_slot == i) border = 0x50E8FFFFu;
        smac_ui_rect r = lay->base_slots[i];
        panel(c, r, bg, border);
        smac_tile_yield yield;
        if (t && smac_world_tile_yield(w, x, y, b->faction_id, &yield) == 0) {
            snprintf(s, sizeof s, "%s%" PRId32 "/%" PRId32 "/%" PRId32,
                     i == 0 ? "B " : "", yield.nutrients, yield.minerals, yield.energy);
            label(c, r, s, 1);
        }
    }
    size_t nprod = smac_ui_count_prod(w, b->id);
    for (unsigned row = 0; row < SMAC_UI_PROD_VISIBLE_ROWS; ++row) {
        size_t idx = (size_t)ui->base_prod_scroll + row;
        if (idx >= nprod) break;
        if (lay->base_prod_rows[row].h <= 0) continue;
        smac_ui_prod_item item;
        if (smac_ui_get_prod(w, b->id, idx, &item) != 0) continue;
        int active = item.is_facility == b->prod_is_facility && item.id == b->prod_id;
        snprintf(s, sizeof s, "%s%s (%" PRId32 ")", active ? "> " : "", item.name, item.cost_rows);
        prod_row(c, lay->base_prod_rows[row], s, ui->base_focus_zone == 1 && ui->base_prod_cursor == idx);
    }
    draw_base_info(c, lay->base_info_box, w, b);
    static const char *const actions[SMAC_UI_BASE_ACT_COUNT] = {
        "Close", "Hurry", "Spec", "Slot", "Gov", "Prev Base", "Next Base", "Sell Fac", "Staple"
    };
    for (unsigned i = 0; i < SMAC_UI_BASE_ACT_COUNT; ++i) {
        const char *name = actions[i];
        if (i == SMAC_UI_BASE_ACT_SELL_FAC && ui->base_confirm_sell) name = "Sell?";
        if (i == SMAC_UI_BASE_ACT_STAPLE && ui->base_confirm_staple) name = "Staple?";
        int32_t hcost;
        if (i == SMAC_UI_BASE_ACT_HURRY && smac_world_hurry_cost(w, b->id, &hcost) == 0) {
            snprintf(s, sizeof s, "Hurry (%" PRId32 ")", hcost);
            name = s;
        } else if (i == SMAC_UI_BASE_ACT_SPEC_SLOT && b->specialist_count > 0) {
            uint8_t sc = b->specialist_count < (uint8_t)(sizeof b->specialist_types)
                ? b->specialist_count : (uint8_t)(sizeof b->specialist_types);
            uint8_t slot = ui->base_spec_slot < sc ? ui->base_spec_slot : 0;
            snprintf(s, sizeof s, "Slot %u/%u", (unsigned)slot + 1u, (unsigned)sc);
            name = s;
        }
        button(c, lay->base_actions[i], name, ui->base_focus_zone == 2 && ui->base_action_idx == i);
    }
}

static void base_text(canvas c, smac_ui_rect r, const char *s, uint32_t color, int center)
{
    draw_label_ex(c.assets, SMAC_ISO_FONT_UI, c.fb, c.vw, c.vh, r, s, center, color);
}

static void base_crt(canvas c, smac_ui_rect r)
{
    draw_scanline_panel(c.fb, c.vw, c.vh, r, 0x071410FFu, 0x030907FFu);
    draw_crt_outline(c, r, 0x435533FFu);
}

static void base_diamond(canvas c, int32_t x, int32_t y, int32_t tw, int32_t th,
                          uint32_t color, int filled)
{
    int32_t hh = th / 2;
    if (hh <= 0) return;
    for (int32_t dy = -hh; dy <= hh; ++dy) {
        int32_t half_w = (tw / 2) * (hh - abs(dy)) / hh;
        if (filled)
            smac_iso_draw_rect(c.fb, c.vw, c.vh, x - half_w, y + dy, 2 * half_w + 1, 1, color);
        else {
            smac_iso_draw_rect(c.fb, c.vw, c.vh, x - half_w, y + dy, 1, 1, color);
            smac_iso_draw_rect(c.fb, c.vw, c.vh, x + half_w, y + dy, 1, 1, color);
        }
    }
}

static const smac_iso_sprite *facility_thumb(smac_iso_assets *assets, const smac_rules *rules, int id)
{
    if (!assets || id < 0) return NULL;
    char path[40];
    if (rules && rules->facilities && (size_t)id < rules->facility_count &&
        rules->facilities[id].is_project) {
        int first = 0;
        while (first < id && !rules->facilities[first].is_project) ++first;
        snprintf(path, sizeof path, "projs/proj%03d.pcx", id - first);
        const smac_iso_sprite *project = smac_iso_assets_get_thumb_pcx(assets, NULL, path);
        if (project) return project;
    }
    snprintf(path, sizeof path, "facs/fac%03d.pcx", id);
    return smac_iso_assets_get_thumb_pcx(assets, NULL, path);
}

static void aerial_block(canvas c, int32_t x, int32_t y, int32_t rx, int32_t ry,
                          int32_t depth, uint32_t top, uint32_t rim)
{
    uint32_t left = scale_rgba(top, 65), right = scale_rgba(top, 42);
    base_diamond(c, x, y, 2 * rx, 2 * ry, top, 1);
    for (int32_t dx = -rx; dx <= rx; ++dx) {
        int32_t front = y + ry * (rx - abs(dx)) / rx;
        smac_iso_draw_rect(c.fb, c.vw, c.vh, x + dx, front + 1, 1, depth,
                           dx < 0 ? left : right);
    }
    base_diamond(c, x, y, 2 * rx, 2 * ry, rim, 0);
}

static void draw_base_aerial(canvas c, smac_ui_rect box, const smac_world *w,
                             const smac_sim_base *b)
{
    /* The first four pads form the inner ring. Coordinates are in screen-space steps. */
    static const int8_t pads[16][2] = {
        {0, -2}, {-2, 0}, {2, 0}, {0, 2},
        {0, -4}, {-2, -3}, {2, -3}, {-4, -2}, {4, -2}, {-6, 0},
        {6, 0}, {-4, 2}, {4, 2}, {-2, 3}, {2, 3}, {0, 4}
    };
    const smac_rules *rules = w->rules;
    uint16_t ids[sizeof pads / sizeof pads[0]];
    unsigned built = 0;
    if (rules && rules->facilities) {
        for (uint16_t id = 0; id < 128 && id < rules->facility_count; ++id) {
            if (!smac_sim_base_has_facility(b, id)) continue;
            if (built < sizeof ids / sizeof ids[0]) ids[built] = id;
            ++built;
        }
    }
    const smac_sim_tile *tile = smac_world_tile_at_const(w, b->x, b->y);
    int sea_base = tile && tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX;
    int perimeter = smac_sim_base_has_facility_named(w, b, "Perimeter Defense");
    int tachyon = smac_sim_base_has_facility_named(w, b, "Tachyon Field");
    uint32_t deck = sea_base ? 0x385566FFu : tile && tile->rockiness == 2 ? 0x65533FFFu : 0x455A37FFu;
    uint32_t rim = tachyon ? 0xA1B8EEFFu : perimeter ? 0x75C6AAFFu : scale_rgba(deck, 145);
    panel(c, box, sea_base ? 0x10232FFFu : 0x171F16FFu, scale_rgba(deck, 85));
    int32_t heading = text_height(c, SMAC_ISO_FONT_UI, 14);
    if (heading > box.h - 2) heading = box.h - 2;
    smac_ui_rect banner = {box.x + 1, box.y + 1, box.w - 2, heading};
    char title[40];
    snprintf(title, sizeof title, "AERIAL VIEW  (%u BUILT)", built);
    panel(c, banner, scale_rgba(deck, 52), scale_rgba(deck, 105));
    base_text(c, banner, title, ink, 1);

    int32_t sx = (box.w - 6) / 14, sy = (box.h - heading - 4) / 10;
    if (sx < 4 || sy < 6) return;
    int32_t cx = box.x + box.w / 2, cy = box.y + heading + 2 + 5 * sy;
    int32_t depth = sy / 3;
    aerial_block(c, cx, cy, 7 * sx, 5 * sy - depth - 1, depth, deck, rim);
    base_diamond(c, cx, cy, 10 * sx, 7 * sy, scale_rgba(deck, 115), 0);

    uint32_t faction = faction_color(c, b->faction_id);
    int row = (sea_base ? 3 : 0) + (tachyon ? 2 : perimeter ? 1 : 0);
    int col = b->pop_size >= 13 ? 3 : b->pop_size >= 8 ? 2 : b->pop_size >= 4 ? 1 : 0;
    const smac_iso_sprite *core = c.assets && b->faction_id < 8
        ? &c.assets->faction_art[b->faction_id].base_sprites[row][col] : NULL;
    aerial_block(c, cx, cy, sx, sy / 2, depth, scale_rgba(deck, 130), faction);
    if (core && core->rgba && core->w && core->h) {
        smac_ui_draw_sprite_fit(c.fb, c.vw, c.vh, core,
                               (smac_ui_rect){cx - sx, cy - 2 * sy + 1, 2 * sx, 3 * sy - 1});
    } else {
        aerial_block(c, cx, cy - sy, sx / 2, sy / 3, sy, faction, scale_rgba(faction, 145));
    }

    for (unsigned i = 0; i < built && i < sizeof ids / sizeof ids[0]; ++i) {
        int32_t x = cx + pads[i][0] * sx, y = cy + pads[i][1] * sy;
        uint16_t id = ids[i];
        const smac_facility *fac = &rules->facilities[id];
        uint32_t accent = fac->is_project ? 0xD6B674FFu : faction;
        aerial_block(c, x, y, sx - 1, sy / 2, depth, scale_rgba(deck, 75), accent);
        const smac_iso_sprite *thumb = facility_thumb(c.assets, rules, id);
        if (thumb) {
            smac_ui_rect card = {x - sx / 2, y - sy - 1, sx, sy + 3};
            panel(c, card, steel, accent);
            smac_ui_draw_sprite_fit(c.fb, c.vw, c.vh, thumb,
                                   (smac_ui_rect){card.x + 1, card.y + 1, card.w - 2, card.h - 2});
        } else {
            aerial_block(c, x, y - sy / 2, sx / 3, sy / 3, sy / 2, accent, scale_rgba(accent, 140));
        }
        smac_ui_rect name = {x - sx + 1, y + 2, 2 * sx - 2, sy > 10 ? sy : 10};
        panel(c, name, 0x101A1DFFu, scale_rgba(deck, 125));
        base_text(c, name, fac->name, ink, 1);
    }
}

static void draw_base_psych(canvas c, smac_ui_rect box, const smac_world *w,
                            const smac_sim_base *b)
{
    base_crt(c, box);
    int32_t h = (box.h - 4) / 6;
    if (h < 7 || box.w < 16) return;
    smac_ui_rect row = {box.x + 4, box.y + 2, box.w - 8, h};
    base_text(c, row, "BASE PSYCH & ORDER", 0xA1A4DDFFu, 1);

    int workers = b->pop_size - b->talents - b->drones - b->specialist_count;
    const unsigned counts[] = {b->pop_size, b->talents, workers > 0 ? (unsigned)workers : 0u,
                               b->drones, b->specialist_count};
    static const char *const labels[] = {"Population", "Talents", "Workers", "Drones", "Specialists"};
    char s[48];
    for (int i = 0; i < 5; ++i) {
        int tallies_row = i < 3 ? 1 : 2;
        int col = i < 3 ? i : i - 3;
        int cols = i < 3 ? 3 : 2;
        int32_t x = row.w * col / cols;
        smac_ui_rect cell = {row.x + x, row.y + tallies_row * h, row.w * (col + 1) / cols - x, h};
        snprintf(s, sizeof s, "%s %u", labels[i], counts[i]);
        base_text(c, cell, s, i == 3 && counts[i] ? 0xDD8A78FFu : ink, 1);
    }
    int riot = (b->state_flags & SMAC_BASE_FLAG_RIOT) != 0;
    int golden = (b->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE) != 0;
    base_text(c, (smac_ui_rect){row.x, row.y + 3 * h, row.w, h},
              riot && golden ? "RIOT / GOLDEN AGE" : riot ? "RIOT" : golden ? "GOLDEN AGE" : "STABLE",
              riot ? 0xDD8A78FFu : golden ? 0xEAC64BFFu : 0x97C3A6FFu, 1);

    static const char *const meters[] = {"Efficiency", "Police", "Support"};
    static const smac_socio_stat stats[] = {SMAC_SOCIO_EFFIC, SMAC_SOCIO_POLICE, SMAC_SOCIO_SUPPORT};
    for (int i = 0; i < 3; ++i) {
        int32_t value = smac_world_faction_social(w, b->faction_id, stats[i]);
        int32_t level = value < -6 ? -6 : value > 6 ? 6 : value;
        int32_t width = row.w / 3;
        smac_ui_rect cell = {row.x + width * i, row.y + 4 * h, width, h};
        snprintf(s, sizeof s, "%s %+" PRId32, meters[i], value);
        base_text(c, cell, s, 0xA4CEECFFu, 1);
        smac_ui_rect track = {cell.x + 3, cell.y + h + 1, cell.w - 6, h - 2};
        if (track.w < 3) continue;
        panel(c, track, 0x182028FFu, 0x435533FFu);
        int32_t middle = track.x + track.w / 2, fill = (track.w / 2 - 1) * level / 6;
        smac_iso_draw_rect(c.fb, c.vw, c.vh, fill < 0 ? middle + fill : middle, track.y + 1,
                           abs(fill), track.h - 2, fill < 0 ? 0xDD8A78FFu : 0x76BEA0FFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, middle, track.y + 1, 1, track.h - 2, ink);
    }
}

static void draw_base_map(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                           const smac_world *w, const smac_sim_base *b)
{
    smac_ui_rect box = lay->base_map_box;
    if (ui->base_view_mode == 1) {
        draw_base_aerial(c, box, w, b);
        return;
    }
    if (ui->base_view_mode == 2) {
        draw_base_psych(c, box, w, b);
        return;
    }
    unsigned mw = (unsigned)box.w, mh = (unsigned)box.h;
    smac_iso_camera mcam = smac_ui_base_map_camera(lay, b);
    mcam.anim_tick = ui->anim_tick;
    int32_t tw = mcam.tile_w, th = mcam.tile_h;
    smac_iso_draw_rect(c.fb, c.vw, c.vh, box.x, box.y, box.w, box.h, 0x020704FFu);
    size_t need = (size_t)mw * mh;
    uint32_t *mini_fb = NULL;
    if (c.assets) {
        if (need > c.assets->mini_fb_cap) {
            uint32_t *pixels = realloc(c.assets->mini_fb, need * sizeof *pixels);
            if (pixels) {
                c.assets->mini_fb = pixels;
                c.assets->mini_fb_cap = need;
            }
        }
        if (need <= c.assets->mini_fb_cap) mini_fb = c.assets->mini_fb;
    } else {
        mini_fb = malloc(need * sizeof *mini_fb);
    }
    int rendered = mini_fb && !smac_iso_render_world(w, c.assets, &mcam, b->faction_id,
                                                    b->x, b->y, mini_fb, mw, mh);
    if (rendered) {
        /* Copy only the 21-tile footprint, clipped to both map box and framebuffer. */
        for (int32_t row = 0; row < box.h; ++row) {
            int32_t dst_y = box.y + row, left = box.w, right = -1;
            if (dst_y < 0 || (unsigned)dst_y >= c.vh) continue;
            for (unsigned i = 0; i < SMAC_SIM_BASE_RADIUS_TILES; ++i) {
                smac_ui_rect r = lay->base_slots[i];
                int32_t dy = abs(box.y + row - (r.y + r.h / 2));
                if (dy > th / 2) continue;
                int32_t half_w = (tw / 2) * (th / 2 - dy) / (th / 2);
                int32_t cx = r.x + r.w / 2 - box.x;
                if (cx - half_w < left) left = cx - half_w;
                if (cx + half_w > right) right = cx + half_w;
            }
            if (left < 0) left = 0;
            if (left < -box.x) left = -box.x;
            if (right >= box.w) right = box.w - 1;
            if ((int64_t)box.x + right >= c.vw) right = (int32_t)c.vw - box.x - 1;
            if (left <= right)
                memcpy(c.fb + (size_t)dst_y * c.vw + (size_t)(box.x + left),
                       mini_fb + (size_t)row * mw + (size_t)left,
                       (size_t)(right - left + 1) * sizeof *mini_fb);
        }
    }
    if (!c.assets) free(mini_fb);
    for (uint8_t i = 0; i < SMAC_SIM_BASE_RADIUS_TILES; ++i) {
        smac_ui_rect r = lay->base_slots[i];
        int32_t cx = r.x + r.w / 2, cy = r.y + r.h / 2, dx, dy;
        if (smac_world_base_radius_offset(i, &dx, &dy)) continue;
        const smac_sim_tile *tile = smac_world_tile_at_const(w, b->x + dx, b->y + dy);
        if (!rendered) {
            uint32_t bg = !tile ? 0x080C12FFu :
                tile->altitude_level <= SMAC_MAP_SEA_LEVEL_MAX ? sea : land;
            base_diamond(c, cx, cy, tw, th, bg, 1);
            base_diamond(c, cx, cy, tw, th, edge, 0);
        }
        if (b->worked_mask & (1u << i)) {
            base_diamond(c, cx, cy, tw, th, 0xDDB74FFFu, 0);
            smac_tile_yield yield;
            if (!smac_world_tile_yield(w, b->x + dx, b->y + dy, b->faction_id, &yield)) {
                const int32_t values[3] = {yield.nutrients, yield.minerals, yield.energy};
                const uint32_t colors[3] = {0xC7DF54FFu, 0x8EC9F2FFu, 0xE9B34DFFu};
                int32_t bw = (tw - 8) / 3;
                if (bw > 12) bw = 12;
                for (int j = 0; j < 3; ++j) {
                    char s[16];
                    snprintf(s, sizeof s, "%" PRId32, values[j]);
                    smac_ui_rect badge = {cx - 3 * bw / 2 + j * bw, cy - 4, bw - 1, 9};
                    smac_iso_draw_rect(c.fb, c.vw, c.vh, badge.x, badge.y, badge.w, badge.h, 0x071018FFu);
                    /* Bitmap digits keep all three yields legible at this tile scale. */
                    draw_label_ex(NULL, SMAC_ISO_FONT_UI, c.fb, c.vw, c.vh, badge, s, 1, colors[j]);
                }
            }
        }
        if (ui->base_focus_zone == 0 && ui->base_radius_slot == i)
            base_diamond(c, cx, cy, tw - 4, th - 2, focus, 0);
    }
}

static void draw_base_storage(canvas c, const smac_ui_layout *lay, const smac_world *w,
                               const smac_sim_base *b)
{
    smac_ui_rect r = lay->base_nutrient_box;
    int32_t line_h = text_height(c, SMAC_ISO_FONT_UI, 14);
    int32_t heading_h = line_h + 6;
    base_crt(c, r);
    base_text(c, (smac_ui_rect){r.x + 2, r.y + 2, r.w - 4, line_h}, "NUTRIENTS", 0xA1A4DDFFu, 1);
    int32_t growth = smac_world_faction_social(w, b->faction_id, SMAC_SOCIO_GROWTH) +
        ((w->rules && w->rules->facility_count > 1 && smac_sim_base_has_facility(b, 1)) ? 2 : 0) +
        ((b->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE) ? 2 : 0);
    int64_t capacity = (b->pop_size + INT64_C(1)) * smac_sim_growth_row_mult(w, growth);
    int32_t limit, limit_mid;
    smac_sim_base_pop_limits(w, b->faction_id, &limit, &limit_mid);
    if (smac_sim_base_has_facility(b, 24)) limit = UINT8_MAX;
    else if (smac_sim_base_has_facility(b, 23)) limit = limit_mid;
    smac_ui_rect grid = {r.x + 6, r.y + heading_h, r.w - 12, r.h - 2 * heading_h};
    enum { COLS = 8, ROWS = 10 };
    for (int col = 0; col < COLS; ++col) {
        for (int row = 0; row < ROWS; ++row) {
            int cell = col * ROWS + row;
            uint32_t color = (int64_t)cell * capacity < (int64_t)b->nutrients_stored * COLS * ROWS
                ? 0xDCE078FFu : 0x657D2FFFu;
            smac_iso_draw_rect(c.fb, c.vw, c.vh,
                grid.x + col * grid.w / COLS, grid.y + (ROWS - 1 - row) * grid.h / ROWS,
                grid.w / COLS - 1, grid.h / ROWS - 1, color);
        }
    }
    char s[80];
    if (b->nutrients_net < 0) snprintf(s, sizeof s, "STARVING");
    else if (b->pop_size >= limit || growth <= -3 || b->nutrients_net == 0 ||
             (b->state_flags & SMAC_BASE_FLAG_RIOT)) snprintf(s, sizeof s, "FULL");
    else {
        int64_t need = capacity - b->nutrients_stored;
        int64_t turns = need > 0 ? (need + b->nutrients_net - 1) / b->nutrients_net : 1;
        if (growth >= 6 && b->nutrients_net >= 2) turns = 1;
        snprintf(s, sizeof s, "Growth: %" PRId64 " turns", turns);
    }
    base_text(c, (smac_ui_rect){r.x + 3, r.y + r.h - line_h - 3, r.w - 6, line_h}, s, 0x9EB6DFFFu, 1);
    r = lay->base_commerce_box;
    base_crt(c, r);
    base_text(c, (smac_ui_rect){r.x + 2, r.y + 2, r.w - 4, line_h}, "COMMERCE", 0xA1A4DDFFu, 1);
    int32_t commerce = smac_world_base_commerce(w, b->id);
    if (commerce) snprintf(s, sizeof s, "%" PRId32 " ENERGY", commerce);
    else snprintf(s, sizeof s, "NONE");
    base_text(c, (smac_ui_rect){r.x + 3, r.y + line_h + 4, r.w - 6, r.h - line_h - 8}, s, 0x86B4DFFFu, 1);
    r = lay->base_info_box;
    base_crt(c, r);
    int32_t credits = b->faction_id < SMAC_SIM_MAX_FACTIONS ? w->factions[b->faction_id].energy_credits : 0;
    const uint32_t colors[3] = {0x91AECEFFu, 0x91AECEFFu, 0x9DC84DFFu};
    for (int i = 0; i < 3; ++i) {
        if (i == 0) snprintf(s, sizeof s, "M.Y. %" PRIu32, w->year);
        else if (i == 1) snprintf(s, sizeof s, "Energy: %" PRId32, credits);
        else snprintf(s, sizeof s, "Eco-Damage: %" PRId32, b->eco_damage);
        base_text(c, (smac_ui_rect){r.x + 4, r.y + 3 + i * 14, r.w - 8, 14}, s, colors[i], 0);
    }
}

static void draw_base_resources(canvas c, const smac_ui_layout *lay, const smac_world *w,
                                 const smac_sim_base *b)
{
    static const char *const tabs[3] = {"RESOURCE", "SUPPORT", "PSYCH"};
    for (int i = 0; i < 3; ++i) draw_lavender_btn_ex(c, lay->base_tab_btns[i], tabs[i], i == 0);
    smac_ui_rect r = lay->base_res_box;
    base_crt(c, r);
    int64_t support = 0;
    size_t base_idx = (size_t)(b - w->bases);
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (u->alive && u->faction_id == b->faction_id && u->home_base_id >= 0 &&
            (size_t)u->home_base_id == base_idx && smac_sim_unit_needs_support(w, u)) ++support;
    }
    support -= smac_sim_base_free_support(w, b->faction_id);
    if (support < 0) support = 0;
    const int64_t consumption[3] = {
        (int64_t)b->pop_size * smac_sim_rule_i32(w->rules, 1, 0, 2), support, b->energy_ineff
    };
    const int64_t intake[3] = {b->nutrients_net + consumption[0],
                               b->minerals_net + consumption[1], b->energy_net};
    static const char *const names[3] = {"NUTRIENTS", "MINERALS", "ENERGY"};
    const uint32_t colors[3] = {0xB9D34FFFu, 0xA4CEECFFu, 0xEDC94FFFu};
    int32_t footer_h = text_height(c, SMAC_ISO_FONT_UI, 14);
    int32_t row_h = (r.h - footer_h - 4) / 3, name_w = r.w / 4, num_w = (r.w - name_w) / 2;
    char s[96];
    for (int i = 0; i < 3; ++i) {
        int32_t y = r.y + 2 + i * row_h;
        base_text(c, (smac_ui_rect){r.x + 3, y, name_w - 6, row_h}, names[i], colors[i], 1);
        snprintf(s, sizeof s, "%" PRId64 " - %" PRId64 " = %+" PRId64,
                 intake[i], consumption[i], intake[i] - consumption[i]);
        base_text(c, (smac_ui_rect){r.x + name_w, y, num_w, row_h}, s, colors[i], 0);
        int32_t start_x = r.x + name_w + num_w + 3;
        int32_t count = (r.x + r.w - 4 - start_x) / 4;
        for (int32_t j = 0; j < count; ++j) {
            uint32_t color = j < intake[i] ? (j < consumption[i] ? 0x7B9651FFu : colors[i]) : 0x3B4267FFu;
            smac_iso_draw_rect(c.fb, c.vw, c.vh, start_x + j * 4, y + 2, 3,
                               row_h > 5 ? row_h - 4 : 1, color);
        }
    }
    base_text(c, (smac_ui_rect){r.x + 3, r.y + r.h - footer_h - 2, r.w - 6, footer_h},
              "INTAKE - CONSUMPTION = SURPLUS", 0x599B9FFFu, 1);
    r = lay->base_energy_box;
    base_crt(c, r);
    int32_t header_h = text_height(c, SMAC_ISO_FONT_UI, r.h >= 60 ? 16 : 10);
    base_text(c, (smac_ui_rect){r.x + 2, r.y + 1, r.w - 4, header_h},
              "ENERGY ALLOCATION", 0xEAC64BFFu, 1);
    const smac_sim_faction *f = b->faction_id < SMAC_SIM_MAX_FACTIONS ? &w->factions[b->faction_id] : NULL;
    int valid_alloc = f && f->alloc_econ + f->alloc_labs + f->alloc_psych == 100;
    const unsigned pct[3] = {valid_alloc ? f->alloc_econ : 50u,
                              valid_alloc ? f->alloc_labs : 50u, valid_alloc ? f->alloc_psych : 0u};
    const int32_t output[3] = {b->economy_out, b->labs_out, b->psych_out};
    static const char *const allocation[3] = {"ECONOMY", "LABS", "PSYCH"};
    row_h = (r.h - header_h - 3) / 3;
    for (int i = 0; i < 3; ++i) {
        smac_ui_rect row = {r.x + 3, r.y + header_h + i * row_h, r.w - 6, row_h};
        draw_crt_outline(c, row, 0x263A24FFu);
        base_text(c, (smac_ui_rect){row.x + 2, row.y, row.w / 3 - 4, row.h},
                  allocation[i], 0xB7CAD5FFu, 1);
        snprintf(s, sizeof s, "%u%%   %" PRId32 " ENERGY", pct[i], output[i]);
        base_text(c, (smac_ui_rect){row.x + row.w / 3, row.y, row.w * 2 / 3 - 2, row.h},
                  s, 0x8EC4D4FFu, 1);
    }
}

static void draw_base_dock(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                            const smac_world *w, const smac_sim_base *b)
{
    smac_ui_rect dock = lay->base_dock_rect;
    if (dock.w <= 0 || dock.h <= 0) return;
    const int full_base = lay->hi_res || (c.vw >= 1024u && c.vh >= 768u);
    console_scale scale = {dock.w, dock.h, dock.y,
                           SMAC_UI_CONSOLE_REF_W, SMAC_UI_CONSOLE_REF_H};
    /* The console coordinate helpers use a viewport-wide, left-aligned dock. */
    panel(c, dock, 0x182028FFu, 0x87949FFFu);
    /* Bound all CRT backings and their contents to the three console apertures.
       Text is width-clamped and unit previews fit their destination rectangles. */
    smac_ui_rect left = full_base ? console_rect(scale, 8, 62, 240, 242) :
                                    console_rect(scale, 5, 67, 243, 250);
    smac_ui_rect center = console_rect(scale, 244, 67, 779, 250);
    smac_ui_rect right = console_rect(scale, 780, 67, 1018, 250);
    base_crt(c, left);
    base_crt(c, center);
    base_crt(c, right);

    char s[192];
    int32_t prod_right = full_base ? 125 : 232;
    if (full_base) {
        draw_crt_outline(c, console_rect(scale, 8, 64, 125, 240), 0x2E4B32FFu);
        draw_crt_outline(c, console_rect(scale, 128, 64, 236, 240), 0x2E4B32FFu);
    }
    const char *prod_name = "NONE";
    int64_t cost = 0;
    if (b->prod_is_facility) {
        if (w->rules && w->rules->facilities && b->prod_id < w->rules->facility_count) {
            const smac_facility *fac = &w->rules->facilities[b->prod_id];
            prod_name = fac->name;
            cost = (int64_t)fac->cost * smac_sim_prod_row_mult(w, b->faction_id);
        }
    } else if (b->prod_id < w->proto_count) {
        const smac_sim_proto *proto = &w->protos[b->prod_id];
        prod_name = proto->name;
        cost = (int64_t)smac_sim_base_unit_raw_cost(w, b, b->prod_id) *
               smac_sim_prod_row_mult(w, b->faction_id);
        smac_sim_unit preview = {.faction_id = b->faction_id};
        draw_console_unit(c, console_rect(scale, full_base ? 12 : 24, 110,
                                         full_base ? 122 : 226, 188), ui, w, &preview, proto);
    }
    console_label_colored(c, scale, 18, 72, prod_right, 90, "PRODUCTION",
                          SMAC_ISO_FONT_BOLD, 0xA1A4DDFFu, 1);
    console_label_colored(c, scale, 18, 92, prod_right, 110, prod_name,
                          SMAC_ISO_FONT_UI, 0xA4CEECFFu, 1);
    if (b->prod_is_facility)
        console_label_colored(c, scale, 24, 126, full_base ? 122 : 226, 166, "FACILITY / PROJECT",
                              SMAC_ISO_FONT_UI, 0x91AECEFFu, 1);
    snprintf(s, sizeof s, "%" PRId32 " / %" PRId64 " MINERALS", b->minerals_stored, cost);
    console_label_colored(c, scale, 18, 190, prod_right, 210, s,
                          SMAC_ISO_FONT_UI, 0xA4CEECFFu, 1);
    if (cost > 0 && b->minerals_net > 0) {
        int64_t remaining = cost - b->minerals_stored;
        int64_t turns = remaining > 0 ? (remaining + b->minerals_net - 1) / b->minerals_net : 1;
        snprintf(s, sizeof s, "%" PRId64 " TURNS", turns);
    } else snprintf(s, sizeof s, "-- TURNS");
    console_label_colored(c, scale, 18, 214, prod_right, 234, s,
                          SMAC_ISO_FONT_UI, 0x91AECEFFu, 1);

    if (full_base) {
        console_label_colored(c, scale, 132, 72, 232, 90, "QUEUE",
                              SMAC_ISO_FONT_BOLD, 0xA1A4DDFFu, 1);
        snprintf(s, sizeof s, "1. %s", prod_name);
        console_label_colored(c, scale, 132, 100, 232, 124, s,
                              SMAC_ISO_FONT_UI, 0xA4CEECFFu, 0);
        console_label_colored(c, scale, 132, 132, 232, 156, "2. Empty Slot",
                              SMAC_ISO_FONT_UI, 0x91AECEFFu, 0);
        console_label_colored(c, scale, 132, 164, 232, 188, "3. Empty Slot",
                              SMAC_ISO_FONT_UI, 0x91AECEFFu, 0);
        smac_ui_rect prev = console_rect(scale, 258, 68, 284, 94);
        smac_ui_rect next = console_rect(scale, 744, 68, 770, 94);
        draw_lavender_btn(c, prev, "<");
        draw_lavender_btn(c, next, ">");
        panel(c, console_rect(scale, 288, 68, 740, 94), 0x3D527EFFu, 0x90A8DCFFu);
        console_label_colored(c, scale, 288, 68, 740, 94, b->name,
                              SMAC_ISO_FONT_TITLE, 0xD8ECFFFFu, 1);
    } else {
        snprintf(s, sizeof s, "< %s >", b->name);
        console_label_colored(c, scale, 266, 78, 758, 104, s,
                              SMAC_ISO_FONT_TITLE, 0xEAC64BFFu, 1);
    }
    unsigned talents = b->talents < b->pop_size ? b->talents : b->pop_size;
    unsigned drones = b->drones < b->pop_size - talents ? b->drones : b->pop_size - talents;
    unsigned workers = b->pop_size - talents - drones;
    smac_ui_rect strip = console_rect(scale, 268, 114, 756, 172);
    if (b->pop_size && strip.w > 0 && strip.h > 0) {
        int32_t face_h = full_base ? strip.h * 78 / 100 : strip.h < 48 ? strip.h : 48;
        if (face_h * 38 / 48 > strip.w) face_h = strip.w * 48 / 38;
        int32_t face_w = face_h * 38 / 48;
        int32_t step = strip.w / b->pop_size;
        if (step > face_w) step = face_w;
        if (step < 1) step = 1;
        if ((b->pop_size - 1) * step + face_w > strip.w && b->pop_size > 1)
            step = (strip.w - face_w) / (b->pop_size - 1);
        int32_t x = strip.x + (strip.w - ((b->pop_size - 1) * step + face_w)) / 2;
        for (unsigned i = 0; i < b->pop_size; ++i) {
            unsigned mood = i < talents ? 0u : i < talents + workers ? 1u : 2u;
            const smac_iso_sprite *face = c.assets ? &c.assets->citizen_faces[mood] : NULL;
            smac_ui_rect r = {x + (int32_t)i * step, strip.y + (strip.h - face_h) / 2,
                              face_w, face_h};
            if (face && face->rgba && face->w && face->h)
                smac_iso_blit_sprite(c.fb, c.vw, c.vh, face, r.x, r.y,
                                     (uint32_t)r.w, (uint32_t)r.h);
            else {
                const uint32_t colors[3] = {0xEAC64BFFu, 0x91AECEFFu, 0xDD725FFFu};
                panel(c, r, 0x182028FFu, colors[mood]);
                base_text(c, r, mood == 0 ? "T" : mood == 1 ? "W" : "D", colors[mood], 1);
            }
        }
    }
    snprintf(s, sizeof s, "Talents: %u   Workers: %u   Drones: %u", talents, workers, drones);
    console_label_colored(c, scale, 266, 182, 758, 204, s,
                          SMAC_ISO_FONT_UI, 0xA1A4DDFFu, 1);
    snprintf(s, sizeof s, "Population: %u   Specialists: %u%s%s", (unsigned)b->pop_size,
             (unsigned)b->specialist_count, b->state_flags & SMAC_BASE_FLAG_RIOT ? "  RIOT" : "",
             b->state_flags & SMAC_BASE_FLAG_GOLDEN_AGE ? "  GOLDEN AGE" : "");
    append_base_status(s, sizeof s, w, b);
    console_label_colored(c, scale, 266, 210, 758, 234, s,
                          SMAC_ISO_FONT_UI, 0x91AECEFFu, 1);

    console_label_colored(c, scale, 792, 72, 1006, 92, "FORCES SUPPORTED",
                          SMAC_ISO_FONT_BOLD, 0xA1A4DDFFu, 1);
    size_t base_idx = (size_t)(b - w->bases), supported = 0;
    for (size_t i = 0; i < w->unit_count; ++i) {
        const smac_sim_unit *u = &w->units[i];
        if (!u->alive || u->faction_id != b->faction_id || u->home_base_id < 0 ||
            (size_t)u->home_base_id != base_idx) continue;
        if (supported < 3) {
            int32_t y = 96 + (int32_t)supported * 42;
            const smac_sim_proto *proto = u->proto_id < w->proto_count ? &w->protos[u->proto_id] : NULL;
            draw_console_unit(c, console_rect(scale, 792, y, 852, y + 42), ui, w, u, proto);
            console_label_colored(c, scale, 856, y, 1006, y + 42,
                                  proto ? proto->name : "UNIT", SMAC_ISO_FONT_UI, 0x91AECEFFu, 0);
        }
        ++supported;
    }
    if (!supported) snprintf(s, sizeof s, "NONE");
    else if (supported > 3) snprintf(s, sizeof s, "%zu UNITS (+%zu)", supported, supported - 3);
    else snprintf(s, sizeof s, "%zu UNITS", supported);
    console_label_colored(c, scale, 792, 224, 1006, 240, s,
                          SMAC_ISO_FONT_UI, 0x91AECEFFu, 1);
    if (c.assets && c.assets->console_bezel.rgba) {
        if (dock.x == 0 && (unsigned)dock.w == c.vw && dock.h > 0)
            smac_iso_blit_console_bezel(c.assets, c.fb, c.vw, c.vh, dock.y,
                                        (uint32_t)dock.w, (uint32_t)dock.h);
        else
            smac_iso_blit_sprite(c.fb, c.vw, c.vh, &c.assets->console_bezel,
                                 dock.x, dock.y, (uint32_t)dock.w, (uint32_t)dock.h);
    }
}

static void draw_base(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                       const smac_world *w, const smac_sim_base *b)
{
    if (lay->base_map_box.w <= 0) {
        draw_base_compact(c, lay, ui, w, b);
        return;
    }
    const int full_base = lay->hi_res || (c.vw >= 1024u && c.vh >= 768u);
    smac_ui_rect p = lay->base_panel;
    smac_ui_draw_tower_chrome(c.assets, c.fb, c.vw, c.vh, p);
    smac_ui_rect gov = lay->base_gov_bar;
    panel(c, gov, 0xBA6D21FFu, 0xF4C66AFFu);
    if (full_base) {
        static const char *const names[] = {
            "EXPLORE", "DISCOVER", "<  GOVERNOR  >", "BUILD", "CONQUER"
        };
        /* The center compartment is twice the width of either outer pair. */
        static const int32_t edges[] = {0, 1, 2, 4, 5, 6};
        for (unsigned i = 0; i < 5; ++i) {
            int32_t left = gov.w * edges[i] / 6;
            int32_t right = gov.w * edges[i + 1] / 6;
            smac_ui_rect cell = {gov.x + left, gov.y, right - left, gov.h};
            draw_crt_outline(c, cell, 0xF4C66AFFu);
            base_text(c, cell, names[i], 0xFFE2A0FFu, 1);
        }
    } else base_text(c, gov, "GOVERNOR", 0xFFE2A0FFu, 1);
    draw_base_storage(c, lay, w, b);
    draw_base_map(c, lay, ui, w, b);
    draw_base_resources(c, lay, w, b);

    smac_ui_rect fac = lay->base_facility_box;
    base_crt(c, fac);
    int32_t line_h = text_height(c, SMAC_ISO_FONT_UI, 14);
    int32_t heading_h = text_height(c, SMAC_ISO_FONT_UI, 18);
    base_text(c, (smac_ui_rect){fac.x + 3, fac.y + 2, fac.w - 6, line_h},
              "FACILITIES", 0xA1A4DDFFu, 1);
    int32_t y = fac.y + heading_h;
    if (w->rules && w->rules->facilities) {
        for (size_t id = 0; id < w->rules->facility_count && id < 128; ++id) {
            if (!smac_sim_base_has_facility(b, (uint16_t)id)) continue;
            if (y + line_h > fac.y + fac.h - 2) break;
            base_text(c, (smac_ui_rect){fac.x + 5, y, fac.w - 12, line_h},
                      w->rules->facilities[id].name, 0x91AECEFFu, 0);
            y += line_h;
        }
    }
    if (y == fac.y + heading_h)
        base_text(c, (smac_ui_rect){fac.x + 4, y, fac.w - 8, line_h}, "NONE", 0x91AECEFFu, 1);
    char s[192];
    size_t nprod = smac_ui_count_prod(w, b->id);
    for (unsigned row = 0; row < SMAC_UI_PROD_VISIBLE_ROWS; ++row) {
        smac_ui_rect r = lay->base_prod_rows[row];
        base_crt(c, r);
        size_t idx = (size_t)ui->base_prod_scroll + row;
        smac_ui_prod_item item;
        if (idx >= nprod || smac_ui_get_prod(w, b->id, idx, &item) != 0) continue;
        int active = item.is_facility == b->prod_is_facility && item.id == b->prod_id;
        snprintf(s, sizeof s, "%s%s (%" PRId32 ")", active ? "> " : "", item.name, item.cost_rows);
        if (ui->base_focus_zone == 1 && ui->base_prod_cursor == idx)
            draw_crt_outline(c, r, focus);
        base_text(c, (smac_ui_rect){r.x + 5, r.y + 1, r.w - 12, r.h - 2},
                  s, active ? 0xEAC64BFFu : 0x91AECEFFu, 0);
    }
    static const char *const actions[SMAC_UI_BASE_ACT_COUNT] = {
        "Close", "Hurry", "Spec", "Slot", "Gov", "Prev Base", "Next Base", "Sell Fac", "Staple"
    };
    for (unsigned i = 0; i < SMAC_UI_BASE_ACT_COUNT; ++i) {
        const char *name = actions[i];
        if (i == SMAC_UI_BASE_ACT_SELL_FAC && ui->base_confirm_sell) name = "Sell?";
        if (i == SMAC_UI_BASE_ACT_STAPLE && ui->base_confirm_staple) name = "Staple?";
        int32_t hcost;
        if (i == SMAC_UI_BASE_ACT_HURRY && smac_world_hurry_cost(w, b->id, &hcost) == 0) {
            snprintf(s, sizeof s, "Hurry (%" PRId32 ")", hcost);
            name = s;
        } else if (i == SMAC_UI_BASE_ACT_SPEC_SLOT && b->specialist_count > 0) {
            unsigned count = b->specialist_count < sizeof b->specialist_types
                ? b->specialist_count : sizeof b->specialist_types;
            unsigned slot = ui->base_spec_slot < count ? ui->base_spec_slot : 0;
            snprintf(s, sizeof s, "Slot %u/%u", slot + 1, count);
            name = s;
        }
        draw_lavender_btn(c, lay->base_actions[i], name);
        if (ui->base_focus_zone == 2 && ui->base_action_idx == i)
            draw_crt_outline(c, lay->base_actions[i], focus);
    }
    draw_base_dock(c, lay, ui, w, b);
}

static void draw_ending(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                        const smac_world *w, uint8_t id)
{
    static const char *const titles[SMAC_VICTORY_COUNT] = {
        [SMAC_VICTORY_CONQUEST] = "CONQUEST VICTORY",
        [SMAC_VICTORY_DIPLOMATIC] = "DIPLOMATIC VICTORY",
        [SMAC_VICTORY_ECONOMIC] = "ECONOMIC VICTORY",
        [SMAC_VICTORY_TRANSCENDENCE] = "TRANSCENDENCE VICTORY",
        [SMAC_VICTORY_COOPERATIVE] = "COOPERATIVE VICTORY",
        [SMAC_VICTORY_TIME] = "MANDATORY RETIREMENT",
        [SMAC_VICTORY_RETIREMENT] = "FACTION RETIRED",
        [SMAC_VICTORY_DEFEAT] = "DEFEAT",
        [SMAC_VICTORY_PROGENITOR] = "PROGENITOR VICTORY",
        [SMAC_VICTORY_SCENARIO] = "SCENARIO VICTORY",
    };
    const char *title = w->victory_type < SMAC_VICTORY_COUNT ? titles[w->victory_type] : NULL;
    if (smac_world_is_cooperative_victory(w)) title = titles[SMAC_VICTORY_COOPERATIVE];
    smac_ui_rect p = lay->ending_panel;
    int32_t row_h = (p.h - 62) / 13;
    if (lay->hi_res) {
        row_h = text_height(c, SMAC_ISO_FONT_TITLE, row_h);
        int32_t available = (lay->ending_continue_btn.y - p.y - 12) / 13;
        if (row_h > available) row_h = available;
    }
    smac_ui_rect row = {p.x + 12, p.y + 8, p.w - 24, row_h};
    char s[SMAC_RULES_MAX_NAME + 48];
    const uint32_t gold = 0xE8CD87FFu, mint = 0xBCE4C4FFu;
    draw_scanline_panel(c.fb, c.vw, c.vh, (smac_ui_rect){0, 0, (int32_t)c.vw, (int32_t)c.vh},
                         0x030810FFu, 0x060F19FFu);
    if (c.assets && c.assets->hof_bg.rgba) {
        smac_iso_blit_sprite(c.fb, c.vw, c.vh, &c.assets->hof_bg, 0, 0, c.vw, c.vh);
        if (lay->hi_res) {
            for (unsigned y = 0; y < c.vh; ++y)
                for (unsigned x = 0; x < c.vw; ++x) {
                    if ((int32_t)x >= p.x && (int32_t)x < p.x + p.w &&
                        (int32_t)y >= p.y && (int32_t)y < p.y + p.h) continue;
                    size_t at = (size_t)y * c.vw + x;
                    c.fb[at] = scale_rgba(c.fb[at], 35u);
                }
        }
    } else {
        /* Fixed coordinates keep the fallback starfield deterministic. */
        for (unsigned i = 0; i < 96 && c.vw && c.vh; ++i) {
            unsigned x = (unsigned)(((uint64_t)i * 193u + 47u) % c.vw);
            unsigned y = (unsigned)(((uint64_t)i * i * 71u + 29u) % c.vh);
            smac_iso_draw_rect(c.fb, c.vw, c.vh, (int32_t)x, (int32_t)y, 1, 1,
                               i % 3 ? 0x52666EFFu : 0xADBFBAFFu);
        }
    }
    /* Let the Hall of Fame artwork show through a softly edged CRT veil. */
    int64_t left = p.x < 0 ? 0 : p.x;
    int64_t top = p.y < 0 ? 0 : p.y;
    int64_t right = (int64_t)p.x + p.w;
    int64_t bottom = (int64_t)p.y + p.h;
    if (right > c.vw) right = c.vw;
    if (bottom > c.vh) bottom = c.vh;
    for (int64_t y = top; y < bottom; ++y) {
        for (int64_t x = left; x < right; ++x) {
            int64_t inset = x - p.x;
            if (right - x - 1 < inset) inset = right - x - 1;
            if (y - p.y < inset) inset = y - p.y;
            if (bottom - y - 1 < inset) inset = bottom - y - 1;
            unsigned opacity = (y & 1) ? 208u : 184u;
            if (inset < 12) opacity = opacity * (unsigned)inset / 12u;
            uint32_t pixel = c.fb[(size_t)y * c.vw + (size_t)x];
            uint32_t r = ((pixel >> 24) * (256u - opacity) + 3u * opacity) / 256u;
            uint32_t g = (((pixel >> 16) & 255u) * (256u - opacity) + 10u * opacity) / 256u;
            uint32_t b = (((pixel >> 8) & 255u) * (256u - opacity) + 14u * opacity) / 256u;
            c.fb[(size_t)y * c.vw + (size_t)x] = (r << 24) | (g << 16) | (b << 8) | 255u;
        }
    }
    draw_label_ex(c.assets, SMAC_ISO_FONT_TITLE, c.fb, c.vw, c.vh,
                  row, title ? title : "DEFEAT", 1, gold);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, row.x, row.y + row_h,
                       row.w, 1, gold);
    row.y += row_h;

    uint8_t winner = w->victory_faction;
    if (winner && winner < SMAC_SIM_MAX_FACTIONS && c.assets) {
        const smac_iso_faction_art *art = &c.assets->faction_art[winner];
        if (art->portrait_diplo.rgba || art->logo.rgba) {
            int32_t art_w = (p.w - 32) / 3;
            int32_t art_h = lay->ending_continue_btn.y - row.y - 12;
            int32_t crest_h = art->portrait_diplo.rgba ? art_h / 3 : art_h;
            smac_ui_rect logo = {p.x + p.w - art_w - 12, row.y + 4,
                                 art_w, crest_h - 4};
            smac_ui_draw_sprite_fit(c.fb, c.vw, c.vh, &art->logo, logo);
            smac_ui_rect portrait = {logo.x, logo.y + crest_h,
                                     art_w, art_h - crest_h - 4};
            smac_ui_draw_sprite_fit(c.fb, c.vw, c.vh, &art->portrait_diplo, portrait);
            row.w -= art_w + 8;
        }
    }
    if (winner && winner < SMAC_SIM_MAX_FACTIONS) {
        const char *name = w->factions[winner].formal_name;
        snprintf(s, sizeof s, "%s %s", w->victory_winners_mask ? "Winner" : "Faction",
                 name[0] ? name : "Unknown");
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, row, s, 1, gold);
    }
    row.y += row_h;
    smac_score_report score;
    if (smac_world_compute_score(w, id, &score) == 0) {
        const char *name = w->factions[id].formal_name;
        snprintf(s, sizeof s, "Score for %s", name[0] ? name : "Player");
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, row, s, 1, mint);
        row.y += row_h;
        snprintf(s, sizeof s, "Citizens %" PRId32, score.own_citizens);
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, row, s, 0, mint);
        row.y += row_h;
        snprintf(s, sizeof s, "Pact/Other/Surr %" PRId32 "/%" PRId32 "/%" PRId32,
                 score.pact_citizens, score.other_citizens, score.surrendered_citizens);
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, row, s, 0, mint);
        const struct { const char *name; int32_t value; } breakdown[] = {
            {"Commerce", score.commerce_points},
            {"Techs", score.tech_points},
            {"Transcendent", score.transcendent_points},
            {"Projects", score.project_points},
            {"Victory Bonus", score.victory_bonus},
            {"Iron Man", score.iron_man_bonus},
            {"Total Score", score.total_score},
            {"Rating %", score.rating_percent},
        };
        for (size_t i = 0; i < sizeof breakdown / sizeof breakdown[0]; ++i) {
            row.y += row_h;
            snprintf(s, sizeof s, "%s %" PRId32, breakdown[i].name, breakdown[i].value);
            draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                          row, s, 0, i >= 6 ? gold : mint);
        }
    }
    int can_continue = smac_world_can_continue(w);
    const smac_ui_rect buttons[] = {lay->ending_continue_btn, lay->ending_quit_btn};
    for (unsigned i = can_continue ? 0u : 1u; i < 2; ++i) {
        int selected = (!can_continue && i == 1) || ui->ending_cursor == i;
        panel(c, buttons[i], selected ? 0x2B4838FFu : 0x142820FFu, selected ? gold : mint);
        draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
                      buttons[i], i ? "QUIT" : "CONTINUE", 1, selected ? gold : mint);
    }
}

static void draw_screen_background(canvas c, const smac_iso_sprite *sprite)
{
    for (size_t i = 0; i < (size_t)c.vw * c.vh; ++i) c.fb[i] = steel;
    smac_iso_blit_sprite(c.fb, c.vw, c.vh, sprite, 0, 0, c.vw, c.vh);
}

static void draw_title(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                       const smac_world *w)
{
    static const char *const names[SMAC_UI_TITLE_BTN_COUNT] = {
        "QUICK START", "START GAME", "LOAD GAME", "HOTSEAT", "EXIT GAME"
    };
    draw_screen_background(c, NULL);
    if (c.assets && c.assets->title_bg.rgba)
        smac_iso_blit_sprite(c.fb, c.vw, c.vh, &c.assets->title_bg, 0, 0, c.vw, c.vh);
    else
        draw_label_ex(c.assets, SMAC_ISO_FONT_TITLE, c.fb, c.vw, c.vh,
            (smac_ui_rect){12, 12, (int32_t)c.vw - 24, lay->title_panel.y - 24},
            w->ruleset_is_expansion ? "ALIEN CROSSFIRE" : "ALPHA CENTAURI", 1, ink);
    for (unsigned i = 0; i < SMAC_UI_TITLE_BTN_COUNT; ++i) {
        smac_ui_rect r = lay->title_buttons[i];
        int selected = ui->title_cursor == (int)i;
        int hover = ui->cursor_from_pointer &&
            smac_ui_rect_contains(&r, ui->pointer_x, ui->pointer_y);
        if (r.w <= 0 || r.h <= 0) continue;

        int active = selected || hover;
        int smax = w->ruleset_is_expansion ? 1 : 0;

        uint32_t even = smax ? (active ? 0x245C3EFFu : 0x19422BFFu) : (active ? 0x20628AFFu : 0x164462FFu);
        uint32_t odd  = smax ? (active ? 0x19442EFFu : 0x102E1EFFu) : (active ? 0x164A6BFFu : 0x0F324AFFu);
        uint32_t text = smax ? 0x8EF0B8FFu : 0x7CE8FFFFu;
        uint32_t active_text = smax ? 0xC8FFDCFFu : 0xBDF6FFFFu;

        /* Drop shadow: 3px dark shadow rect underneath slat */
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y + r.h, r.w, 3, 0x04070BFFu);

        /* Fill interior r [r.x .. r.x+r.w, r.y+5 .. r.y+r.h] with horizontal scanlines */
        for (int32_t sy = r.y + 5; sy < r.y + r.h; ++sy) {
            uint32_t line_col = (sy & 1) ? odd : even;
            smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, sy, r.w, 1, line_col);
        }

        /* Left & bottom thin olive-steel border */
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y, 1, r.h, 0x50625AFFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, r.x, r.y + r.h - 1, r.w, 1, active ? (active ? active_text : text) : 0x3A4A44FFu);

        /* Stepped riveted stone-metal top bracket protruding left */
        int32_t bx = r.x - 10;
        int32_t bw = r.w + 10;
        /* Full width (bx, r.y, bw, 5): top 1px, mid 2px, bottom 2px */
        smac_iso_draw_rect(c.fb, c.vw, c.vh, bx, r.y, bw, 1, 0x909CA8FFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, bx, r.y + 1, bw, 2, 0x525C68FFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, bx, r.y + 3, bw, 2, 0x242C34FFu);

        /* Raised step on right ~42% */
        int32_t step_x = r.x + r.w * 58 / 100;
        int32_t step_w = r.x + r.w - step_x;
        int32_t step_y = r.y - 3;
        smac_iso_draw_rect(c.fb, c.vw, c.vh, step_x, step_y, step_w, 1, 0xA6B2BEFFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, step_x, step_y + 1, step_w, 2, 0x5E6874FFu);

        /* Left end cap at (bx, r.y, 4, 8) + inner 1px dark seam */
        smac_iso_draw_rect(c.fb, c.vw, c.vh, bx, r.y, 4, 8, 0x687480FFu);
        smac_iso_draw_rect(c.fb, c.vw, c.vh, bx + 3, r.y, 1, 8, 0x1A222AFFu);

        /* Center bold/title text */
        draw_label_ex(c.assets, (r.h >= 42 ? SMAC_ISO_FONT_TITLE : SMAC_ISO_FONT_BOLD),
            c.fb, c.vw, c.vh, (smac_ui_rect){r.x + 8, r.y + 6, r.w - 16, r.h - 9},
            names[i], 1, active ? active_text : text);
    }
}

static void draw_setup_sprite(canvas c, smac_ui_rect r, const smac_iso_sprite *sprite)
{
    if (r.w <= 0 || r.h <= 0) return;
    panel(c, r, steel, 0x314E2CFFu);
    smac_iso_blit_sprite(c.fb, c.vw, c.vh, sprite, r.x, r.y, (uint32_t)r.w, (uint32_t)r.h);
}

static void draw_setup(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui,
                       const smac_world *w)
{
    draw_scanline_panel(c.fb, c.vw, c.vh,
        (smac_ui_rect){0, 0, (int32_t)c.vw, (int32_t)c.vh}, 0x070D15FFu, 0x0A121DFFu);
    smac_ui_rect p = lay->setup_panel;
    if (p.w <= 0 || p.h <= 0) return;
    smac_ui_draw_tower_chrome(c.assets, c.fb, c.vw, c.vh, p);
    int32_t header_h = smac_ui_scale_px(28, c.vw, c.vh), header_w = 250 * header_h / 74;
    if (c.assets && c.assets->pickfac_bg.rgba)
        smac_iso_blit_sprite(c.fb, c.vw, c.vh, &c.assets->pickfac_bg,
            p.x + p.w - 20 - header_w, p.y + 6, (uint32_t)header_w, (uint32_t)header_h);
    char header_txt[96];
    if (w->rules && w->rules->faction_count > 7) {
        snprintf(header_txt, sizeof header_txt,
                 "START GAME - SELECT FACTION (%zu loaded - Click active to swap)",
                 w->rules->faction_count);
    } else {
        snprintf(header_txt, sizeof header_txt, "START GAME - SELECT FACTION");
    }
    draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh,
        (smac_ui_rect){p.x + 20, p.y + 6, p.w - 40 - header_w, header_h},
        header_txt, 1, ink);
    unsigned selected = ui->setup_faction_idx < SMAC_UI_SETUP_FACTION_COUNT
        ? ui->setup_faction_idx : 0;
    for (unsigned i = 0; i < SMAC_UI_SETUP_FACTION_COUNT; ++i) {
        smac_ui_rect r = lay->setup_faction_cards[i];
        size_t ridx = (w->rules && ui->setup_roster[i] < w->rules->faction_count) ? ui->setup_roster[i] : i;
        const smac_faction *fac = (w->rules && ridx < w->rules->faction_count) ? &w->rules->factions[ridx] : smac_world_faction_rules(w, (uint8_t)(i + 1));
        int art_idx = (int)(i + 1);
        if (c.assets && fac) {
            for (int k = 1; k < 8; ++k) {
                if (w->factions[k].active && strcmp(w->factions[k].file_stem, fac->file_stem) == 0) {
                    art_idx = k; break;
                }
            }
        }
        panel(c, r, selected == i ? 0x26445CFFu : button_bg,
              selected == i && ui->setup_focus_zone == 0 ? focus : 0x314E2CFFu);
        int32_t size = r.h - 8;
        int32_t max_size = smac_ui_scale_px(40, c.vw, c.vh);
        if (size > max_size) size = max_size;
        if (c.assets && size > 0)
            smac_iso_blit_sprite(c.fb, c.vw, c.vh, &c.assets->faction_art[art_idx].logo,
                r.x + 4, r.y + 4, (uint32_t)size, (uint32_t)size);
        smac_ui_rect text = {r.x + size + 12, r.y, r.w - size - 16, r.h};
        smac_ui_draw_label_color(c.assets, c.fb, c.vw, c.vh, text, fac ? (fac->formal_name[0] ? fac->formal_name : fac->file_stem) : "Unavailable", 0, selected == i ? ink : 0xB8CAD8FFu);
    }
    size_t ridx = (w->rules && ui->setup_roster[selected] < w->rules->faction_count) ? ui->setup_roster[selected] : selected;
    const smac_faction *fac = (w->rules && ridx < w->rules->faction_count) ? &w->rules->factions[ridx] : smac_world_faction_rules(w, (uint8_t)(selected + 1));
    int art_idx = (int)(selected + 1);
    if (c.assets && fac) {
        for (int k = 1; k < 8; ++k) {
            if (w->factions[k].active && strcmp(w->factions[k].file_stem, fac->file_stem) == 0) {
                art_idx = k; break;
            }
        }
    }
    if (c.assets) {
        const smac_iso_faction_art *art = &c.assets->faction_art[art_idx];
        const smac_iso_sprite *portrait = c.assets->active_portrait_flc.rgba &&
            c.assets->active_portrait_faction == (uint8_t)(ui->setup_faction_idx + 1u)
            ? &c.assets->active_portrait_flc : &art->portrait_diplo;
        draw_setup_sprite(c, lay->setup_portrait, portrait);
        draw_setup_sprite(c, lay->setup_logo, &art->logo);
    } else {
        draw_setup_sprite(c, lay->setup_portrait, NULL);
        draw_setup_sprite(c, lay->setup_logo, NULL);
    }
    smac_ui_rect bio = lay->setup_bio, mods = lay->setup_mods;
    panel(c, bio, steel, 0x314E2CFFu);
    panel(c, mods, steel, 0x314E2CFFu);
    int32_t line_h = smac_iso_font_line_height(c.assets, SMAC_ISO_FONT_UI) + 2;
    if (line_h < 12) line_h = 12;
    smac_ui_rect line = {bio.x + 4, bio.y + 4, bio.w - 8, line_h};
    label(c, line, "Bio", 0);
    char text[192];
    if (fac) {
        const char *const fields[] = {fac->leader_name, fac->formal_name};
        for (unsigned i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
            line.y += line_h;
            if (line.y + line.h <= bio.y + bio.h) label(c, line, fields[i], 0);
        }
        snprintf(text, sizeof text, "Favored: %.32s / %.32s", fac->favored.category, fac->favored.model);
        line.y += line_h;
        if (line.y + line.h <= bio.y + bio.h) label(c, line, text, 0);
        snprintf(text, sizeof text, "Aversion: %.32s / %.32s", fac->aversion.category, fac->aversion.model);
        line.y += line_h;
        if (line.y + line.h <= bio.y + bio.h) label(c, line, text, 0);
    }
    line = (smac_ui_rect){mods.x + 4, mods.y + 4, mods.w - 8, line_h};
    if (line.y + line.h <= mods.y + mods.h) label(c, line, "Mod details", 0);
    if (fac) {
        for (size_t i = 0; i < fac->mod_count && i < SMAC_RULES_MAX_MODS; ++i) {
            line.y += line_h;
            if (line.y + line.h > mods.y + mods.h) break;
            snprintf(text, sizeof text, "%s %s", fac->mods[i].kind, fac->mods[i].value);
            label(c, line, text, 0);
        }
    }
    const smac_rules *rules = w->rules;
    const char *size_name = rules && ui->setup_world_size < rules->world_size_count
        ? rules->world_sizes[ui->setup_world_size].name : "--";
    const char *diff_name = rules && ui->setup_difficulty < SMAC_RULES_DIFF_LEVELS
        ? rules->diff_levels[ui->setup_difficulty] : "--";
    snprintf(text, sizeof text, "World Size: %s", size_name);
    panel(c, lay->setup_world_label, steel, 0x314E2CFFu);
    label(c, lay->setup_world_label, text, 1);
    snprintf(text, sizeof text, "Difficulty: %s", diff_name);
    panel(c, lay->setup_difficulty_label, steel, 0x314E2CFFu);
    label(c, lay->setup_difficulty_label, text, 1);
    button(c, lay->setup_world_prev, "<", ui->setup_focus_zone == 1);
    button(c, lay->setup_world_next, ">", ui->setup_focus_zone == 1);
    button(c, lay->setup_difficulty_prev, "<", ui->setup_focus_zone == 2);
    button(c, lay->setup_difficulty_next, ">", ui->setup_focus_zone == 2);
    button(c, lay->setup_btns[0], "Launch", ui->setup_focus_zone == 3 && !ui->setup_btn_idx);
    button(c, lay->setup_btns[1], "Back", ui->setup_focus_zone == 3 && ui->setup_btn_idx == 1);
}

static void blend_fx_px(uint32_t *fb, unsigned vw, int max_y, int32_t x, int32_t y, uint32_t color, unsigned alpha)
{
    if (x < 0 || (unsigned)x >= vw || y < 0 || y >= max_y) return;
    uint32_t *p = &fb[(size_t)y * vw + (unsigned)x], old = *p;
    unsigned r = ((old >> 24) & 255u) + (((color >> 24) & 255u) * alpha / 255u);
    unsigned g = ((old >> 16) & 255u) + (((color >> 16) & 255u) * alpha / 255u);
    unsigned b = ((old >> 8) & 255u) + (((color >> 8) & 255u) * alpha / 255u);
    *p = ((r > 255u ? 255u : r) << 24) | ((g > 255u ? 255u : g) << 16) |
         ((b > 255u ? 255u : b) << 8) | (old & 255u);
}

static void draw_fx_disc(uint32_t *fb, unsigned vw, int max_y, int32_t x, int32_t y,
                         int radius, uint32_t color, unsigned alpha)
{
    for (int dy = -radius; dy <= radius; ++dy)
        for (int dx = -radius; dx <= radius; ++dx)
            if (dx * dx + dy * dy <= radius * radius)
                blend_fx_px(fb, vw, max_y, x + dx, y + dy, color, alpha);
}

static void draw_fx_ring(uint32_t *fb, unsigned vw, int max_y, int32_t x, int32_t y,
                         int radius, uint32_t color, unsigned alpha)
{
    int inner = radius > 2 ? radius - 2 : 0;
    for (int dy = -radius; dy <= radius; ++dy)
        for (int dx = -radius; dx <= radius; ++dx) {
            int d = dx * dx + dy * dy;
            if (d <= radius * radius && d >= inner * inner)
                blend_fx_px(fb, vw, max_y, x + dx, y + dy, color, alpha);
        }
}

static void draw_unit_fx(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui, const smac_world *w, const smac_iso_camera *cam, uint8_t map_viewer)
{
    int32_t max_y = lay->has_console ? lay->bottom_bar.y : (int32_t)c.vh;
    if (max_y < 0) max_y = 0;
    if (max_y > (int32_t)c.vh) max_y = (int32_t)c.vh;
    if (cam->clip_h > 0 && cam->clip_h < (unsigned)max_y) max_y = cam->clip_h;
    if (ui->anim_unit_id && ui->anim_duration_ms > 0 && ui->anim_progress_ms < ui->anim_duration_ms) {
        const smac_sim_unit *u = smac_ui_find_unit(w, ui->anim_unit_id);
        int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (u && smac_iso_tile_to_screen(w, cam, map_viewer, ui->anim_from_x, ui->anim_from_y, c.vw, c.vh, &x0, &y0) == 0 &&
            smac_iso_tile_to_screen(w, cam, map_viewer, ui->anim_to_x, ui->anim_to_y, c.vw, c.vh, &x1, &y1) == 0) {
            float alpha = ui->render_alpha;
            if (alpha < 0.0f) alpha = 0.0f;
            if (alpha > 1.0f) alpha = 1.0f;
            float prog = (float)ui->anim_progress_ms;
            if (ui->anim_prev_progress_ms <= ui->anim_progress_ms)
                prog = (float)ui->anim_prev_progress_ms +
                       (float)(ui->anim_progress_ms - ui->anim_prev_progress_ms) * alpha;
            float t = prog / (float)ui->anim_duration_ms;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            float s = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);

            int64_t dx = (int64_t)x1 - x0;
            int64_t wrap_px = (int64_t)(w->axis_x / 2u) *
                              (cam->tile_w ? cam->tile_w : SMAC_ISO_DEFAULT_TILE_W);
            if (wrap_px > 0) {
                dx %= wrap_px;
                if (dx < -(wrap_px / 2)) dx += wrap_px;
                if (dx >= wrap_px - wrap_px / 2) dx -= wrap_px;
            }
            int64_t sx = x0 + (int64_t)((float)dx * s);
            int64_t sy = y0 + (int64_t)((float)((int64_t)y1 - y0) * s);
            if (wrap_px > 0 && (sx < 0 || sx >= c.vw)) {
                int64_t wrapped_x = sx % wrap_px;
                if (wrapped_x < 0) wrapped_x += wrap_px;
                if (wrapped_x < c.vw) sx = wrapped_x;
            }
            int32_t depth_row = (int32_t)lroundf((float)ui->anim_from_y + (float)(ui->anim_to_y - ui->anim_from_y) * s);
            if (sx >= INT32_MIN && sx <= INT32_MAX && sy >= INT32_MIN && sy <= INT32_MAX)
                smac_iso_draw_unit_at(w, c.assets, cam, u, c.fb, c.vw, c.vh, (int32_t)sx, (int32_t)sy, max_y, depth_row);
        }
    }
    if (ui->fx_active && ui->fx_ticks_left > 0) {
        int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (smac_iso_tile_to_screen(w, cam, map_viewer, ui->fx_from_x, ui->fx_from_y, c.vw, c.vh, &x0, &y0) == 0 &&
            smac_iso_tile_to_screen(w, cam, map_viewer, ui->fx_to_x, ui->fx_to_y, c.vw, c.vh, &x1, &y1) == 0) {
            if (cam->graphics_mode == 0u && y0 < max_y && y1 < max_y) {
                 uint32_t col = ui->fx_is_psi ? 0xD060FFFFu : 0xFF7040FFu;
                 int32_t dx = x1 - x0, dy = y1 - y0, steps = (abs(dx) > abs(dy) ? abs(dx) : abs(dy)) / 2 + 1;
                 for (int i = 0; i <= steps; ++i) {
                     int32_t sx = x0 + dx * i / steps, sy = y0 + dy * i / steps;
                     if (sx >= 0 && sx < (int32_t)c.vw && sy >= 0 && sy < max_y && sy < (int32_t)c.vh) c.fb[(size_t)sy * c.vw + (size_t)sx] = col;
                 }
            } else if (cam->graphics_mode >= 1u) {
                float duration = ui->fx_weapon_kind == 4u ? 22.0f : 16.0f;
                float a = fmaxf(0.0f, fminf(1.0f, ui->render_alpha));
                float rem_f = (float)ui->fx_ticks_left + (1.0f - a);
                float t = 1.0f - fminf(rem_f / duration, 1.0f);
                if (t < 0.0f) t = 0.0f;
                float dx = (float)x1 - (float)x0, dy = (float)y1 - (float)y0;
                int steps = (int)fminf(fmaxf(fabsf(dx), fabsf(dy)), 2048.0f) + 1;
                unsigned kind = ui->fx_weapon_kind;
                if (kind == 0u) {
                    for (int i = 0; i <= steps; ++i) {
                        float s = (float)i / (float)steps;
                        int32_t x = (int32_t)((float)x0 + dx * s), y = (int32_t)((float)y0 + dy * s);
                        draw_fx_disc(c.fb, c.vw, max_y, x, y, 4, 0xFF4020FFu, 12);
                        draw_fx_disc(c.fb, c.vw, max_y, x, y, 2, 0xFF8030FFu, 45);
                        blend_fx_px(c.fb, c.vw, max_y, x, y, 0xFFFFFFFFu, 210);
                    }
                    draw_fx_disc(c.fb, c.vw, max_y, x0, y0, 4 + (ui->fx_ticks_left & 3u), 0xFFB060FFu, 80);
                    for (int i = 0; i < 12; ++i) {
                        float a = (float)i * 0.5235988f + t * 3.0f;
                        int r = 5 + (int)(t * 15.0f);
                        draw_fx_disc(c.fb, c.vw, max_y, x1 + (int)(cosf(a) * r), y1 + (int)(sinf(a) * r), 1, 0xFFB040FFu, 180);
                    }
                } else if (kind == 1u || kind == 2u) {
                    float travel = fminf(t * 1.4f, 1.0f);
                    for (int i = 12; i >= 0; --i) {
                        float s = fmaxf(0.0f, travel - (float)i * 0.025f);
                        int32_t x = (int32_t)((float)x0 + dx * s);
                        int32_t y = (int32_t)((float)y0 + dy * s - (kind == 2u ? sinf(s * 3.14159265f) * 38.0f : 0.0f));
                        if (kind == 1u) {
                            draw_fx_disc(c.fb, c.vw, max_y, x, y, i == 0 ? 6 : 2, i & 1 ? 0x40FF80FFu : 0xFFB020FFu, i == 0 ? 75 : 55);
                            if (i == 0) draw_fx_disc(c.fb, c.vw, max_y, x, y, 2, 0xFFF0A0FFu, 220);
                        } else {
                            draw_fx_disc(c.fb, c.vw, max_y, x, y, i == 0 ? 4 : 2 + i / 5, i == 0 ? 0xFFB040FFu : 0x808080FFu, i == 0 ? 150 : 28);
                        }
                    }
                    if (travel >= 1.0f) {
                        if (kind == 1u) draw_fx_disc(c.fb, c.vw, max_y, x1, y1, 8 + (int)(t * 8.0f), 0xA0FF60FFu, 45);
                        else draw_fx_ring(c.fb, c.vw, max_y, x1, y1, 4 + (int)((t - 0.714f) * 70.0f), 0xFFC060FFu, 150);
                    }
                } else if (kind == 3u) {
                    for (int i = 0; i < 3; ++i)
                        draw_fx_ring(c.fb, c.vw, max_y, x1, y1, 5 + i * 7 + (int)(t * 12.0f), i & 1 ? 0x9040FFFFu : 0xFF40D0FFu, 100);
                    for (int i = 0; i <= steps; ++i) {
                        float s = (float)i / (float)steps;
                        float wave = sinf(s * 18.0f + (float)ui->fx_ticks_left) * sinf(s * 3.14159265f) * 8.0f;
                        for (int j = -1; j <= 1; j += 2)
                            draw_fx_disc(c.fb, c.vw, max_y, (int32_t)((float)x0 + dx * s), (int32_t)((float)y0 + dy * s + wave * j), 1, 0xD050FFFFu, 70);
                    }
                } else if (kind == 4u) {
                    draw_fx_disc(c.fb, c.vw, max_y, x1, y1, 18 + (int)(t * 12.0f), 0xFFB030FFu, 80);
                    draw_fx_disc(c.fb, c.vw, max_y, x1, y1, 10 + (int)(t * 8.0f), 0xFFF8D0FFu, 220);
                    draw_fx_ring(c.fb, c.vw, max_y, x1, y1, 12 + (int)(t * 65.0f), 0xFF8010FFu, 160);
                    draw_fx_ring(c.fb, c.vw, max_y, x1, y1, 7 + (int)(t * 52.0f), 0x40EFFFFFu, 140);
                }
            }
        }
    }
}

static void draw_radial_menu(canvas c, const smac_ui_layout *lay, const smac_ui_state *ui)
{
    if (!(ui->radial_open && ui->screen == SMAC_UI_SCREEN_MAP)) return;
    int32_t cy = (lay->has_console ? lay->bottom_bar.y : (int32_t)c.vh) / 2, cx = (int32_t)c.vw / 2;
    static const int32_t dx[] = {0, 57, 80, 57, 0, -57, -80, -57}, dy[] = {-80, -57, 0, 57, 80, 57, 0, -57};
    static const char *opts[] = {"Wait", "Fortify", "Auto", "Road", "Farm", "Mine", "Found", "Disband"};
    for (int i = 0; i < 8; ++i) {
        smac_ui_rect r = {cx + dx[i] - 30, cy + dy[i] - 15, 60, 30};
        uint32_t col = ((unsigned)i == (ui->radial_cursor % 8u)) ? 0x48D0F0FFu : 0x1C2A3AFFu;
        smac_ui_draw_panel(c.fb, c.vw, c.vh, r, col, 0x3A5872FFu);
        draw_label_ex(c.assets, 0, c.fb, c.vw, c.vh, r, opts[i], 1, 0xEDF4FFFFu);
    }
}

static void draw_cheat_sheet(canvas c, const smac_ui_state *ui)
{
    if (!ui->cheat_sheet_open) return;
    smac_ui_rect r = {(int32_t)c.vw/2 - 150, (int32_t)c.vh/2 - 100, 300, 200};
    smac_ui_draw_panel(c.fb, c.vw, c.vh, r, 0x1C2A3AFFu, 0x3A5872FFu);
    const char *style = ui->prefs.pad_glyph_style == 0 ? "Xbox" : ui->prefs.pad_glyph_style == 1 ? "PlayStation" : "Nintendo";
    draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, (smac_ui_rect){r.x, r.y+10, r.w, 20}, style, 1, 0xEDF4FFFFu);
    const char *b_k[7], *b_v[7];
    b_k[0] = "D-Pad / L-Stick"; b_v[0] = "Move Cursor";
    if (ui->prefs.pad_glyph_style == 0) {
        b_k[1] = "A"; b_v[1] = "Select / Act"; b_k[2] = "B"; b_v[2] = "Cancel / Back";
        b_k[3] = "X"; b_v[3] = "Radial Orders"; b_k[4] = "Y"; b_v[4] = "Next Unit / Context";
        b_k[5] = "LB / RB"; b_v[5] = "Zoom - / +";
    } else if (ui->prefs.pad_glyph_style == 1) {
        b_k[1] = "Cross"; b_v[1] = "Select / Act"; b_k[2] = "Circle"; b_v[2] = "Cancel / Back";
        b_k[3] = "Square"; b_v[3] = "Radial Orders"; b_k[4] = "Tri"; b_v[4] = "Next Unit / Context";
        b_k[5] = "L1 / R1"; b_v[5] = "Zoom - / +";
    } else {
        b_k[1] = "B"; b_v[1] = "Select / Act"; b_k[2] = "A"; b_v[2] = "Cancel / Back";
        b_k[3] = "Y"; b_v[3] = "Radial Orders"; b_k[4] = "X"; b_v[4] = "Next Unit / Context";
        b_k[5] = "L / R"; b_v[5] = "Zoom - / +";
    }
    b_k[6] = "Start"; b_v[6] = "Game Menu  |  R3 / F1: Toggle Help";
    for (int i = 0; i < 7; ++i) {
        char buf[128];
        if (i == 6) {
             snprintf(buf, sizeof(buf), "Start: Game Menu  |  R3 / F1: Toggle Help");
        } else {
             snprintf(buf, sizeof(buf), "%s : %s", b_k[i], b_v[i]);
        }
        draw_label_ex(c.assets, 0, c.fb, c.vw, c.vh, (smac_ui_rect){r.x, r.y + 34 + i * 20, r.w, 18}, buf, 1, 0xEDF4FFFFu);
    }
}


static const smac_iso_sprite *modal_art(smac_iso_assets *assets,
                                       const smac_ui_state *ui, const smac_rules *rules)
{
    int id = ui->modal_art_id;
    char path[40];
    if (id < 0) return NULL;
    if (ui->modal_kind == 1) {
        snprintf(path, sizeof path, "techs/tech%03d.pcx", id);
    } else if (ui->modal_kind == 2) {
        if (rules && rules->facilities && (size_t)id < rules->facility_count &&
            rules->facilities[id].is_project) {
            int first = 0;
            while (!rules->facilities[first].is_project) ++first;
            snprintf(path, sizeof path, "projs/proj%03d.pcx", id - first);
            const smac_iso_sprite *project = smac_iso_assets_get_thumb_pcx(assets, NULL, path);
            if (project) return project;
        }
        snprintf(path, sizeof path, "facs/fac%03d.pcx", id);
    } else {
        return NULL;
    }
    return smac_iso_assets_get_thumb_pcx(assets, NULL, path);
}

static const char *wrap_modal_line(smac_iso_assets *assets, int32_t max_width,
                                   const char *text, char *line)
{
    while (*text == ' ' || *text == '\t') ++text;
    size_t len = 0, last_space = 0;
    int32_t width = 0;
    while (text[len] && text[len] != '\n') {
        size_t next = len + 1;
        while (((unsigned char)text[next] & 0xC0u) == 0x80u) ++next;
        memcpy(line + len, text + len, next - len);
        line[next] = '\0';
        width += smac_iso_measure_text(assets, line + len);
        if (width > max_width) {
            /* Consume at least one character even if its glyph cannot fit. */
            if (last_space) len = last_space;
            if (!len) len = next;
            break;
        }
        if (text[len] == ' ' || text[len] == '\t') last_space = len;
        len = next;
    }
    line[len] = '\0';
    text += len;
    while (*text == ' ' || *text == '\t') ++text;
    if (*text == '\n') ++text;
    return text;
}

static void draw_modal_body(canvas c, smac_ui_rect area, smac_ui_state *ui)
{
    smac_iso_assets *font = c.assets;
    int32_t line_h = smac_iso_font_line_height(font, SMAC_ISO_FONT_UI) + 2;
    if (line_h > area.h) {
        font = NULL;
        line_h = smac_iso_font_line_height(font, SMAC_ISO_FONT_UI) + 2;
    }
    char line[sizeof ui->modal_body];
    size_t total_lines = 0;
    size_t visible_lines = (size_t)(area.h / line_h);
    for (const char *text = ui->modal_body; *text; ++total_lines)
        text = wrap_modal_line(font, area.w, text, line);

    size_t max_scroll = total_lines > visible_lines ? total_lines - visible_lines : 0;
    if (max_scroll > UINT16_MAX) max_scroll = UINT16_MAX;
    size_t scroll = ui->modal_scroll_line <= max_scroll ? ui->modal_scroll_line : max_scroll;
    ui->modal_max_scroll = (uint16_t)max_scroll;
    ui->modal_scroll_line = (uint16_t)scroll;

    const char *text = ui->modal_body;
    for (size_t i = 0; i < scroll; ++i)
        text = wrap_modal_line(font, area.w, text, line);
    for (size_t i = 0; i < visible_lines && *text; ++i) {
        text = wrap_modal_line(font, area.w, text, line);
        smac_iso_draw_text(font, c.fb, c.vw, c.vh,
                           area.x, area.y + (int32_t)i * line_h, line, ink);
    }
}

static void draw_modal(canvas c, smac_ui_state *ui, const smac_world *w)
{
    if (c.vw < 144u || c.vh < 144u) return;
    int32_t width = c.vw < 668u ? (int32_t)c.vw - 48 : 620;
    int32_t height = c.vh < 348u ? (int32_t)c.vh - 48 : 300;
    smac_ui_rect card = {(int32_t)((c.vw - (unsigned)width) / 2),
                         (int32_t)((c.vh - (unsigned)height) / 2), width, height};
    smac_ui_draw_popup_chrome(c.assets, c.fb, c.vw, c.vh, card);

    smac_ui_rect header = {card.x + 6, card.y + 6, card.w - 12, 28};
    panel(c, header, steel, edge);
    header.x += 4;
    header.w -= 8;
    draw_label_ex(c.assets, SMAC_ISO_FONT_TITLE, c.fb, c.vw, c.vh,
                  header, ui->modal_title, 1, 0xECD49AFFu);

    smac_ui_rect button_rect = {card.x + (card.w - 88) / 2, card.y + card.h - 34, 88, 26};
    smac_ui_rect body = {card.x + 14, card.y + 42, card.w - 28, card.h - 84};
    const smac_iso_sprite *art = modal_art(c.assets, ui, w->rules);
    if (art && body.w >= 120 && body.h >= 32) {
        int32_t size = body.w / 3;
        if (size > 96) size = 96;
        if (size > body.h) size = body.h;
        smac_ui_rect box = {body.x, body.y, size, size};
        panel(c, box, steel, edge);
        smac_ui_draw_sprite_fit(c.fb, c.vw, c.vh, art,
                               (smac_ui_rect){box.x + 3, box.y + 3, size - 6, size - 6});
        body.x += size + 12;
        body.w -= size + 12;
    }
    draw_modal_body(c, body, ui);
    draw_lavender_btn_ex(c, button_rect, "Continue", 1);
    if (ui->modal_max_scroll > 0) {
        char indicator[32];
        unsigned line = (unsigned)ui->modal_scroll_line + 1u;
        unsigned last = (unsigned)ui->modal_max_scroll + 1u;
        int32_t right = card.x + card.w - 6;
        int32_t gap = right - (button_rect.x + button_rect.w + 6);
        snprintf(indicator, sizeof indicator, "Up/Down %u/%u", line, last);
        int32_t indicator_w = smac_iso_measure_text(NULL, indicator);
        if (indicator_w > gap) {
            snprintf(indicator, sizeof indicator, "%u/%u", line, last);
            indicator_w = smac_iso_measure_text(NULL, indicator);
        }
        int32_t indicator_h = smac_iso_font_line_height(NULL, SMAC_ISO_FONT_UI);
        int32_t y = indicator_w <= gap ? button_rect.y + (button_rect.h - indicator_h) / 2
                                      : button_rect.y + button_rect.h;
        smac_iso_draw_text(NULL, c.fb, c.vw, c.vh, right - indicator_w, y, indicator, ink);
    }
}

static int render_split_map(canvas c, const smac_ui_state *ui, const smac_world *w,
                            const smac_iso_camera *base_cam, uint8_t left_id, uint8_t left_viewer,
                            unsigned post_h, uint8_t *right_id_out)
{
    unsigned left_w = c.vw / 2u;
    unsigned right_w = c.vw - left_w;
    if (left_w > right_w) return -1;
    size_t need = (size_t)right_w * c.vh;
    uint32_t *tmp_fb = NULL;
    if (c.assets) {
        if (need > c.assets->split_fb_cap) {
            uint32_t *pixels = realloc(c.assets->split_fb, need * sizeof *pixels);
            if (pixels) {
                c.assets->split_fb = pixels;
                c.assets->split_fb_cap = need;
            }
        }
        if (need <= c.assets->split_fb_cap) tmp_fb = c.assets->split_fb;
    } else {
        tmp_fb = calloc(need, sizeof *tmp_fb);
    }
    if (!tmp_fb) return -1;
    memset(tmp_fb, 0, need * sizeof *tmp_fb);

    smac_iso_camera left_cam = *base_cam;
    left_cam.hover_valid = 0;
    if (smac_iso_render_world(w, c.assets, &left_cam, left_viewer,
                              ui->cursor_x, ui->cursor_y, tmp_fb, left_w, c.vh)) {
        if (!c.assets) free(tmp_fb);
        return -1;
    }
    if (base_cam->graphics_mode >= 2u)
        smac_postfx_apply_map(tmp_fb, left_w, c.vh, post_h, c.assets, w, &left_cam,
                              left_viewer, ui->anim_tick, left_cam.graphics_mode);
    for (unsigned y = 0; y < c.vh; ++y)
        memcpy(c.fb + (size_t)y * c.vw, tmp_fb + (size_t)y * left_w,
               left_w * sizeof *tmp_fb);

    uint8_t right_id = 0;
    if (!ui->mp_mode) {
        for (unsigned step = 1; step <= SMAC_SIM_MAX_FACTIONS - 1u; ++step) {
            uint8_t cand = (uint8_t)(((left_id - 1u + step) % (SMAC_SIM_MAX_FACTIONS - 1u)) + 1u);
            if (cand != left_id && w->factions[cand].active && w->factions[cand].is_human) {
                right_id = cand;
                break;
            }
        }
    }
    smac_iso_camera right_cam = *base_cam;
    right_cam.hover_valid = 0;
    right_cam.hide_unit_id = 0;
    uint8_t right_viewer = left_viewer;
    int32_t right_cursor_x = ui->cursor_x, right_cursor_y = ui->cursor_y;
    if (right_id) {
        right_viewer = ui->reveal_map ? 0 : right_id;
        right_cursor_x = right_cursor_y = -1;
        right_cam.pan_px_x = right_cam.pan_px_y = 0;
        if (ui->split_cam_init) {
            right_cam.center_x = ui->split_cam_x;
            right_cam.center_y = ui->split_cam_y;
        } else {
            size_t i;
            for (i = 0; i < w->base_count; ++i) {
                const smac_sim_base *b = &w->bases[i];
                if (b->alive && b->faction_id == right_id) {
                    right_cam.center_x = b->x;
                    right_cam.center_y = b->y;
                    break;
                }
            }
            if (i == w->base_count) {
                for (i = 0; i < w->unit_count; ++i) {
                    const smac_sim_unit *u = &w->units[i];
                    if (u->alive && u->faction_id == right_id) {
                        right_cam.center_x = u->x;
                        right_cam.center_y = u->y;
                        break;
                    }
                }
            }
        }
    } else {
        uint8_t step = base_cam->zoom_step > 0 ? base_cam->zoom_step - 1u : 0u;
        smac_ui_set_zoom_step(&right_cam, step);
        if (base_cam->tile_w > 0 && right_cam.tile_w > 0) {
            unsigned base_tile_h = base_cam->tile_h ? base_cam->tile_h : base_cam->tile_w / 2u;
            right_cam.pan_px_x = (int32_t)lroundf((float)base_cam->pan_px_x *
                                                  (float)right_cam.tile_w / (float)base_cam->tile_w);
            if (base_tile_h > 0)
                right_cam.pan_px_y = (int32_t)lroundf((float)base_cam->pan_px_y *
                                                      (float)right_cam.tile_h / (float)base_tile_h);
        }
    }

    /* Each world render resets these flags. Preserve redraw requests from both panes. */
    uint8_t water_anim = c.assets->last_frame_has_water_anim;
    uint8_t mono_anim = c.assets->last_frame_has_mono_anim;
    uint8_t unit_anim = c.assets->last_frame_has_unit_anim;
    uint8_t cursor_visible = c.assets->last_frame_cursor_visible;
    uint8_t bake_deferred = c.assets->voxel_bake_deferred;
    memset(tmp_fb, 0, (size_t)right_w * c.vh * sizeof *tmp_fb);
    if (smac_iso_render_world(w, c.assets, &right_cam, right_viewer,
                              right_cursor_x, right_cursor_y, tmp_fb, right_w, c.vh)) {
        if (!c.assets) free(tmp_fb);
        return -1;
    }
    c.assets->last_frame_has_water_anim |= water_anim;
    c.assets->last_frame_has_mono_anim |= mono_anim;
    c.assets->last_frame_has_unit_anim |= unit_anim;
    c.assets->last_frame_cursor_visible |= cursor_visible;
    c.assets->voxel_bake_deferred |= bake_deferred;
    if (base_cam->graphics_mode >= 2u)
        smac_postfx_apply_map(tmp_fb, right_w, c.vh, post_h, c.assets, w, &right_cam,
                              right_viewer, ui->anim_tick, right_cam.graphics_mode);
    for (unsigned y = 0; y < c.vh; ++y)
        memcpy(c.fb + (size_t)y * c.vw + left_w, tmp_fb + (size_t)y * right_w,
               right_w * sizeof *tmp_fb);
    if (!c.assets) free(tmp_fb);

    *right_id_out = right_id;
    return 0;
}

static void draw_split_overlay(canvas c, const smac_world *w, const smac_iso_camera *base_cam,
                               uint8_t left_id, uint8_t right_id, int32_t badge_y, int32_t top_bar_h)
{
    unsigned left_w = c.vw / 2u, right_w = c.vw - left_w;
    unsigned pane_h = (base_cam->clip_h > 0 && base_cam->clip_h < c.vh) ? base_cam->clip_h : c.vh;
    smac_iso_draw_rect(c.fb, c.vw, c.vh, (int32_t)left_w - 1, top_bar_h, 1, (int32_t)pane_h - top_bar_h, edge);
    smac_iso_draw_rect(c.fb, c.vw, c.vh, (int32_t)left_w, top_bar_h, 1, (int32_t)pane_h - top_bar_h, focus);
    smac_ui_rect left_badge = {4, badge_y, (int32_t)left_w - 10, 20};
    smac_ui_rect right_badge = {(int32_t)left_w + 4, badge_y, (int32_t)right_w - 10, 20};
    char name[SMAC_RULES_MAX_NAME + 24];
    const char *formal_name = w->factions[left_id].formal_name;
    snprintf(name, sizeof name, "P%u %s", (unsigned)left_id, *formal_name ? formal_name : "Player");
    panel(c, left_badge, steel, edge);
    draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, left_badge, name, 1, ink);
    if (right_id) {
        formal_name = w->factions[right_id].formal_name;
        snprintf(name, sizeof name, "P%u %s", (unsigned)right_id, *formal_name ? formal_name : "Player");
    } else {
        snprintf(name, sizeof name, "P%u OVERVIEW", (unsigned)left_id);
    }
    panel(c, right_badge, steel, focus);
    draw_label_ex(c.assets, SMAC_ISO_FONT_BOLD, c.fb, c.vw, c.vh, right_badge, name, 1, ink);
}

int smac_ui_render(smac_ui_state *ui, const smac_world *w, smac_iso_assets *assets,
                   uint32_t *fb, unsigned vw, unsigned vh)
{
    if (assets) assets->last_frame_has_ui_anim = 0u;
    if (!ui || !w || !assets || !fb || vw == 0 || vh == 0) return -1;
    if (vw > SIZE_MAX / sizeof *fb / vh) return -1;
    int ret = 0;
    smac_ui_layout lay;
    ui->console_bezel_w = (assets->console_bezel.rgba && assets->console_bezel.w &&
                           assets->console_bezel.h) ? assets->console_bezel.w : 0;
    ui->console_bezel_h = ui->console_bezel_w ? assets->console_bezel.h : 0;
    smac_ui_compute_layout_for_ui(ui, vw, vh, &lay);
    canvas c = {assets, fb, vw, vh};
    if (ui->screen == SMAC_UI_SCREEN_TITLE) {
        draw_title(c, &lay, ui, w);
    } else if (ui->screen == SMAC_UI_SCREEN_SETUP) {
        draw_setup(c, &lay, ui, w);
    } else {
        int reconnect = ui->screen == SMAC_UI_SCREEN_RECONNECT;
        uint8_t id = (ui->screen == SMAC_UI_SCREEN_HANDOVER || reconnect)
                         ? ui->pending_faction : ui->viewer_faction;
        uint8_t map_viewer = (ui->reveal_map || (ui->editor_omniscient &&
                              (ui->screen == SMAC_UI_SCREEN_EDITOR || ui->editor_paint_mode))) ? 0 : id;
        const smac_sim_faction *f = id < SMAC_SIM_MAX_FACTIONS ? &w->factions[id] : NULL;
        if (ui->screen == SMAC_UI_SCREEN_ENDING) {
            for (size_t i = 0; i < (size_t)vw * vh; ++i) fb[i] = 0x141A24FFu;
            draw_ending(c, &lay, ui, w, id);
        } else if (ui->screen == SMAC_UI_SCREEN_HANDOVER || reconnect) {
            for (size_t i = 0; i < (size_t)vw * vh; ++i) fb[i] = 0x141A24FFu;
            smac_ui_rect p = lay.handover_panel;
            char s[SMAC_RULES_MAX_NAME + 24];
            snprintf(s, sizeof s, "%s  Seat %u", f && f->formal_name[0] ? f->formal_name : "Player",
                     f ? (unsigned)f->hotseat_seat : 0u);
            smac_ui_draw_popup_chrome(c.assets, c.fb, c.vw, c.vh, p);
            label(c, (smac_ui_rect){p.x, p.y + 12, p.w, 24},
                  reconnect ? "DEVICE DISCONNECTED" : "HOTSEAT HANDOVER", 1);
            label(c, (smac_ui_rect){p.x, p.y + 46, p.w, 24}, s, 1);
            label(c, (smac_ui_rect){p.x, p.y + 80, p.w, 24},
                  reconnect ? "Reconnect device and press SELECT" : "Confirm to begin turn", 1);
            button(c, lay.handover_ready_btn, reconnect ? "RECONNECT" : "READY", 0);
        } else {
            int split = ui->prefs.split_screen && ui->screen == SMAC_UI_SCREEN_MAP &&
                        vw >= 640u && id != 0 && id < SMAC_SIM_MAX_FACTIONS;
            uint8_t split_right_id = 0;
            smac_iso_camera cam;
            if (ui->cam_smooth_enabled) {
                float a = fmaxf(0.0f, fminf(1.0f, ui->render_alpha));
                float gx = ui->cam_glide_prev_x + (ui->cam_glide_x - ui->cam_glide_prev_x) * a;
                float gy = ui->cam_glide_prev_y + (ui->cam_glide_y - ui->cam_glide_prev_y) * a;
                gx -= (1.0f - a) * (float)ui->cam_pan_step_x;
                gy -= (1.0f - a) * (float)ui->cam_pan_step_y;
                ui->disp_glide_px_x = (int32_t)lroundf(gx);
                ui->disp_glide_px_y = (int32_t)lroundf(gy);
            } else {
                ui->disp_glide_px_x = ui->disp_glide_px_y = 0;
            }
            smac_ui_display_camera(ui, &lay, vw, vh, &cam);
            cam.graphics_mode = ui->prefs.graphics_mode;
            if (ui->fx_active && ui->fx_shake_ticks > 0 && cam.graphics_mode >= 1u && !split) {
                int magnitude = ui->fx_weapon_kind == 4u ? 4 : 2;
                int duration = ui->fx_weapon_kind == 4u ? 14 : (ui->fx_weapon_kind >= 2u ? 6 : 3);
                float a = fmaxf(0.0f, fminf(1.0f, ui->render_alpha));
                float shake_f = (float)ui->fx_shake_ticks + (1.0f - a);
                float env = fminf(1.0f, shake_f / (float)duration);
                float amp = (float)magnitude * env * env;
                float phase = shake_f * 2.3561945f;
                cam.pan_px_x += (int32_t)lroundf(sinf(phase) * amp);
                cam.pan_px_y += (int32_t)lroundf(cosf(phase * 1.37f) * amp);
            }
            cam.hide_grid = !ui->prefs.show_grid;
            if (ui->hover_valid && ui->screen == SMAC_UI_SCREEN_MAP && !ui->radial_open &&
                !ui->cheat_sheet_open && !ui->editor_paint_mode) {
                cam.hover_valid = 1;
                cam.hover_x = ui->hover_x;
                cam.hover_y = ui->hover_y;
            }
            cam.anim_tick = ui->anim_tick;
            cam.show_yields = ui->prefs.show_yields;
            cam.colony_preview = ui->prefs.colony_preview;
            if (!split && ui->anim_unit_id && ui->anim_duration_ms > 0 && ui->anim_progress_ms < ui->anim_duration_ms &&
                smac_ui_find_unit(w, ui->anim_unit_id))
                cam.hide_unit_id = ui->anim_unit_id;
            if (lay.has_console && assets->console_bezel.rgba && lay.console_panel.h > 0) {
                uint16_t opaque_y = 0;
                if (smac_iso_ensure_console_cache(assets, vw, (unsigned)lay.console_panel.h,
                                                  lay.console_panel.y, &opaque_y) == 0 &&
                    opaque_y > 0 && opaque_y < vh)
                    cam.clip_h = opaque_y;
            } else if (!lay.has_console && lay.bottom_bar.y > 0 && lay.bottom_bar.h > 0 &&
                       (unsigned)lay.bottom_bar.y < vh) {
                cam.clip_h = (uint16_t)lay.bottom_bar.y;
            }
            if (ui->facing_pending && assets) {
                if (w) assets->facing_axis_x = (int32_t)w->axis_x;
                smac_iso_set_unit_facing(assets, ui->facing_unit_id, ui->facing_fx, ui->facing_fy, ui->facing_tx, ui->facing_ty);
                ui->facing_pending = 0;
            }
            unsigned post_h = (lay.bottom_bar.y > 0 && (unsigned)lay.bottom_bar.y < vh &&
                               (lay.has_console || lay.bottom_bar.h > 0)) ? (unsigned)lay.bottom_bar.y : vh;
            if (split)
                ret = render_split_map(c, ui, w, &cam, id, map_viewer, post_h, &split_right_id);
            else if (smac_iso_render_world(w, assets, &cam, map_viewer, ui->cursor_x, ui->cursor_y, fb, vw, vh))
                ret = -1;
            if (ret == 0) {
                if (!split) draw_unit_fx(c, &lay, ui, w, &cam, map_viewer);
                if (!split && cam.graphics_mode >= 2u) {
                    smac_postfx_apply_map(fb, vw, vh, post_h, assets, w, &cam, map_viewer, ui->anim_tick, cam.graphics_mode);
                }
                if (split) draw_split_overlay(c, w, &cam, id, split_right_id,
                                              lay.top_bar.h > 0 ? lay.top_bar.h + 4 : 4, lay.top_bar.h);
                if (!split && ui->fx_active && ui->fx_ticks_left > 0 && ui->fx_banner[0]) {
                    smac_ui_rect r = {(int32_t)vw / 2 - 60, 20, 120, 30};
                    smac_ui_draw_panel(fb, vw, vh, r, 0x202836FFu, 0x586579FFu);
                    draw_label_ex(assets, SMAC_ISO_FONT_BOLD, fb, vw, vh, r, ui->fx_banner, 1, 0xEDF4FFFFu);
                }
                if (lay.has_console && assets->console_bezel.rgba) {
                    draw_console(c, &lay, ui, w, f, id, map_viewer);
                } else {
                    draw_bars(c, &lay, ui, w, f);
                    if (ui->show_minimap && !split) draw_minimap(c, lay.minimap, w, map_viewer, &cam, vh, edge);
                }
                if (ui->screen == SMAC_UI_SCREEN_BASE) {
                    const smac_sim_base *b = smac_ui_find_base(w, ui->open_base_id);
                    if (b && b->faction_id == id) draw_base(c, &lay, ui, w, b);
                } else if (ui->screen == SMAC_UI_SCREEN_SOCIO) {
                    smac_ui_render_socio(ui, w, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_WORKSHOP) {
                    smac_ui_render_workshop(ui, w, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_DIPLO) {
                    smac_ui_render_diplo(ui, w, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_COUNCIL) {
                    smac_ui_render_council(ui, w, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_ORDERS) {
                    smac_ui_render_orders(ui, w, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_PROBE) {
                    smac_ui_render_probe(ui, w, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_RESEARCH) {
                    smac_ui_render_research(ui, w, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_DATALINKS) {
                    smac_ui_render_datalinks(ui, w, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_REPORTS) {
                    smac_ui_render_reports(ui, w, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_PREFS) {
                    smac_ui_render_prefs(ui, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_TEXT_ENTRY) {
                    smac_ui_render_text_entry(ui, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_FILES) {
                    smac_ui_render_files(ui, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_HOTSEAT) {
                    smac_ui_render_hotseat(ui, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_EDITOR) {
                    smac_ui_render_editor(ui, w, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_MODS) {
                    smac_ui_render_mods(ui, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_MULTIPLAYER) {
                    smac_ui_render_multiplayer(ui, &lay, assets, fb, vw, vh);
                } else if (ui->screen == SMAC_UI_SCREEN_MENU) {
                    smac_ui_rect p = lay.menu_panel;
                    smac_ui_draw_popup_chrome(c.assets, c.fb, c.vw, c.vh, p);
                    draw_label_ex(c.assets, SMAC_ISO_FONT_TITLE, c.fb, c.vw, c.vh,
                                  (smac_ui_rect){p.x, p.y + 1, p.w, lay.menu_items[0].y - p.y - 1},
                                  "GAME MENU", 1, 0x90B4E4FFu);
                    for (unsigned i = 0; i < SMAC_UI_MENU_COUNT; ++i) {
                        const char *menu_label = smac_ui_menu_label(i);
                        char buf[48];
                        if (i == SMAC_UI_MENU_RETIRE && ui->menu_confirm_retire) {
                            menu_label = "Confirm Retire?";
                        } else if (i == SMAC_UI_MENU_END_TURN && ui->confirm_end_turn) {
                            menu_label = "Confirm End Turn";
                        } else if (i == SMAC_UI_MENU_CORNER_MARKET && smac_world_can_corner_market(w, id)) {
                            snprintf(buf, sizeof buf, "Corner Market (%" PRId32 ")", smac_world_corner_market_cost(w, id));
                            menu_label = buf;
                        }
                        button(c, lay.menu_items[i], menu_label, ui->menu_cursor == i);
                    }
                }
                if (ui->radial_open && ui->screen == SMAC_UI_SCREEN_MAP) draw_radial_menu(c, &lay, ui);
                if (ui->cheat_sheet_open) draw_cheat_sheet(c, ui);
                if (ui->modal_open) draw_modal(c, ui, w);
            }
        }
    }
    if (!ui->gpu_shader_active) smac_ui_apply_shader_fb(fb, vw, vh, ui->prefs.shader_mode);
    return ret;
}

