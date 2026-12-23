/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/iso.h"
#include "fmt/pcx.h"

#include <stdlib.h>

static void sprite_free(smac_iso_sprite *sp)
{
    free(sp->rgba);
    *sp = (smac_iso_sprite){0};
}

static int extract_sprite(const smac_pcx_image *img, uint16_t x, uint16_t y,
                          uint16_t w, uint16_t h, int16_t ax, int16_t ay,
                          const uint8_t mask[32], smac_iso_sprite *out)
{
    const smac_pcx_rect rect = {x, y, w, h};
    uint8_t *raw;
    size_t raw_len;

    if (!w || !h || x >= img->width || y >= img->height ||
        w > img->width - x || h > img->height - y)
        return -1;
    if (smac_pcx_extract_rgba32(img, &rect, NULL, mask, &raw, &raw_len) != 0)
        return -1;

    const size_t count = raw_len / 4u;
    uint32_t *pix = malloc(count * sizeof(*pix));
    if (!pix) {
        free(raw);
        return -1;
    }
    for (size_t i = 0; i < count; ++i) {
        const uint8_t *p = raw + i * 4u;
        pix[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                 ((uint32_t)p[2] << 8) | (uint32_t)p[3];
    }
    free(raw);
    sprite_free(out);
    *out = (smac_iso_sprite){pix, w, h, ax, ay};
    return 0;
}

static int sample_swatch_rgb(const smac_pcx_image *img, uint16_t x, uint16_t y,
                             const uint8_t mask[32], uint32_t *out_rgb)
{
    if (!img || !img->pixels || x >= img->width || y >= img->height)
        return 0;
    const uint8_t idx = img->pixels[(size_t)y * img->width + x];
    if (mask && (mask[idx >> 3u] & (1u << (idx & 7u))))
        return 0;
    const uint8_t *rgb = img->palette + (size_t)idx * 3u;
    *out_rgb = ((uint32_t)rgb[0] << 16) | ((uint32_t)rgb[1] << 8) |
               (uint32_t)rgb[2];
    return 1;
}

static unsigned rgb_sum(uint32_t rgb)
{
    return ((rgb >> 16) & 255u) + ((rgb >> 8) & 255u) + (rgb & 255u);
}

int smac_iso_assets_load_ter_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                size_t len)
{
    static const uint16_t coords[SMAC_TER_COUNT][2] = {
        [SMAC_TER_MONOLITH] = {304, 1},
        [SMAC_TER_NUTRIENT_SEA] = {1, 253}, [SMAC_TER_NUTRIENT_LAND] = {203, 253},
        [SMAC_TER_MINERAL_SEA] = {1, 316}, [SMAC_TER_MINERAL_LAND] = {203, 316},
        [SMAC_TER_ENERGY_SEA] = {1, 379}, [SMAC_TER_ENERGY_LAND] = {203, 379},
        [SMAC_TER_MINE_SEA] = {506, 64}, [SMAC_TER_MINE_LAND] = {607, 64},
        [SMAC_TER_SOLAR_SEA] = {506, 127}, [SMAC_TER_SOLAR_LAND] = {607, 127},
        [SMAC_TER_KELP] = {607, 190},
        [SMAC_TER_CONDENSER] = {506, 253},
        [SMAC_TER_MIRROR] = {607, 253},
        [SMAC_TER_BOREHOLE] = {708, 253},
        [SMAC_TER_POD_SEA] = {418, 379}, [SMAC_TER_POD_LAND] = {519, 379},
        [SMAC_TER_FARM] = {822, 453},
        [SMAC_TER_ENRICHER] = {923, 453},
        [SMAC_TER_BUNKER] = {506, 316},
        [SMAC_TER_AIRBASE] = {607, 316},
        [SMAC_TER_SENSOR] = {708, 316},
    };
    smac_pcx_image img;
    uint8_t mask[32] = {0};
    int result = -1;

    if (!a || !pcx || !len || smac_pcx_decode(pcx, len, &img) != 0)
        return -1;
    if (img.width >= 1023 && img.height >= 515) {
        for (unsigned i = 252; i <= 255; ++i)
            smac_pcx_mask_set(mask, (uint8_t)i);
        for (unsigned i = 0; i < SMAC_TER_COUNT; ++i) {
            if (extract_sprite(&img, coords[i][0], coords[i][1], 100, 62,
                               49, 43, mask, &a->ter_sprites[i]) == 0)
                result = 0;
        }
    }
    if (result == 0) {
        /* Loaded sprites suppress their fallback marks in the terrain pass. */
        ++a->terrain_assets_gen;
        a->terrain_cache_valid = 0;
    }
    smac_pcx_free(&img);
    return result;
}

int smac_iso_assets_load_faction_pcx(smac_iso_assets *a, uint8_t faction_id,
                                    const uint8_t *pcx, size_t len)
{
    smac_pcx_image img;
    uint8_t mask[32] = {0};
    uint32_t rgb;

    if (!a || faction_id >= 8 || !pcx || !len ||
        smac_pcx_decode(pcx, len, &img) != 0)
        return -1;
    if (img.width < 771 || img.height < 756) {
        smac_pcx_free(&img);
        return -1;
    }

    smac_iso_faction_art *fa = &a->faction_art[faction_id];
    smac_pcx_mask_set(mask, 255);
    for (unsigned r = 0; r < 6; ++r) {
        for (unsigned c = 0; c < 4; ++c) {
            extract_sprite(&img, 1 + c * 101, 1 + r * 76, 100, 75,
                           50, 45, mask, &fa->base_sprites[r][c]);
        }
    }
    extract_sprite(&img, 701, 1, 70, 70, 0, 0, mask, &fa->logo);
    smac_pcx_mask_set(mask, 254);
    extract_sprite(&img, 531, 1, 164, 198, 0, 0, mask, &fa->portrait_dl);
    extract_sprite(&img, 304, 457, 131, 157, 0, 0, mask, &fa->portrait_diplo);
    extract_sprite(&img, 88, 457, 96, 115, 0, 0, mask, &fa->portrait_council);
    extract_sprite(&img, 501, 457, 234, 124, 0, 0, mask, &fa->diplo_landscape);
    extract_sprite(&img, 15, 457, 59, 68, 0, 0, mask, &fa->council_logo);

    fa->text_rgb = sample_swatch_rgb(&img, 4, 755, mask, &rgb)
                 ? rgb : smac_iso_faction_color(faction_id);
    fa->primary_rgb = sample_swatch_rgb(&img, 4, 739, mask, &rgb) && rgb_sum(rgb) >= 48
                    ? rgb : fa->text_rgb;
    fa->border_rgb = sample_swatch_rgb(&img, 161, 749, mask, &rgb) && rgb_sum(rgb) >= 24
                   ? rgb : fa->primary_rgb;
    fa->vehicle_rgb = sample_swatch_rgb(&img, 435, 744, mask, &rgb) && rgb_sum(rgb) >= 24
                    ? rgb : fa->primary_rgb;
    fa->loaded = 1;
    ++a->terrain_assets_gen;
    a->terrain_cache_valid = 0;
    smac_pcx_free(&img);
    return 0;
}

int smac_iso_assets_load_console_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                    size_t len)
{
    smac_pcx_image img;
    uint8_t mask[32] = {0};
    int result = -1;

    if (!a || !pcx || !len || smac_pcx_decode(pcx, len, &img) != 0)
        return -1;
    if (img.width >= 640 && img.height >= 180) {
        smac_pcx_mask_set(mask, 255);
        result = extract_sprite(&img, 0, 0, img.width, img.height, 0, 0,
                                mask, &a->console_bezel);
    }
    smac_pcx_free(&img);
    return result;
}

int smac_iso_assets_load_interface_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                       size_t len)
{
    smac_pcx_image img;
    uint8_t mask[32] = {0};

    if (!a || !pcx || !len || smac_pcx_decode(pcx, len, &img) != 0)
        return -1;
    if (img.width < 650 || img.height < 850) {
        smac_pcx_free(&img);
        return -1;
    }
    smac_pcx_mask_set(mask, 254);
    smac_pcx_mask_set(mask, 255);
    for (unsigned s = 0; s < 3; ++s) {
        extract_sprite(&img, 532, (uint16_t)(143 + s * 33), 54, 32, 0, 0,
                       mask, &a->btn_globe[s]);
        extract_sprite(&img, 587, (uint16_t)(143 + s * 33), 54, 32, 0, 0,
                       mask, &a->btn_grid[s]);
        extract_sprite(&img, 332, (uint16_t)(1 + s * 49), 48, 48, 0, 0,
                       mask, &a->citizen_faces[s]);
    }
    extract_sprite(&img, 296, 711, 185, 134, 0, 0, mask, &a->popup_chrome);
    smac_pcx_free(&img);
    return 0;
}

int smac_iso_assets_load_newicons_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                      size_t len)
{
    smac_pcx_image img;
    smac_iso_sprite faces[3] = {{0}};
    uint8_t mask[32] = {0};
    int result = -1;

    if (!a || !pcx || !len || smac_pcx_decode(pcx, len, &img) != 0)
        return -1;
    if (img.width < 200 || img.height < 550)
        goto done;
    smac_pcx_mask_set(mask, 255);
    smac_pcx_mask_set(mask, 244);
    smac_pcx_mask_set(mask, 245);
    for (unsigned i = 0; i < 3; ++i)
        if (extract_sprite(&img, (uint16_t)(1 + i * 78), 501, 38, 48,
                           0, 0, mask, &faces[i]) != 0)
            goto done;
    for (unsigned i = 0; i < 3; ++i) {
        sprite_free(&a->citizen_faces[i]);
        a->citizen_faces[i] = faces[i];
        faces[i] = (smac_iso_sprite){0};
    }
    result = 0;
done:
    for (unsigned i = 0; i < 3; ++i)
        sprite_free(&faces[i]);
    smac_pcx_free(&img);
    return result;
}

int smac_iso_assets_load_console_extras_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                            size_t len)
{
    smac_pcx_image img;
    uint8_t mask[32] = {0};

    if (!a || !pcx || !len || smac_pcx_decode(pcx, len, &img) != 0)
        return -1;
    if (img.width < 385 || img.height < 140) {
        smac_pcx_free(&img);
        return -1;
    }
    smac_pcx_mask_set(mask, 254);
    smac_pcx_mask_set(mask, 255);
    extract_sprite(&img, 1, 28, 189, 25, 0, 0, mask, &a->btn_turn_dim);
    extract_sprite(&img, 192, 109, 189, 25, 0, 0, mask, &a->btn_turn_lit);
    if (img.width >= 763 && img.height >= 530) {
        extract_sprite(&img, 713, 1, 15, 528, 0, 0, mask, &a->pillar_left);
        extract_sprite(&img, 747, 1, 15, 528, 0, 0, mask, &a->pillar_right);
    }
    smac_pcx_free(&img);
    return 0;
}

int smac_iso_assets_load_menu_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                  size_t len)
{
    smac_pcx_image img;
    uint8_t mask[32] = {0};

    if (!a || !pcx || !len || smac_pcx_decode(pcx, len, &img) != 0)
        return -1;
    if (img.width < 140 || img.height < 64) {
        smac_pcx_free(&img);
        return -1;
    }
    smac_pcx_mask_set(mask, 254);
    smac_pcx_mask_set(mask, 255);
    for (unsigned s = 0; s < 3; ++s)
        extract_sprite(&img, 1, (uint16_t)(8 + s * 19), 138, 18, 0, 0,
                       mask, &a->menu_slats[s]);
    smac_pcx_free(&img);
    return 0;
}

int smac_iso_assets_load_sprite_pcx(smac_iso_sprite *out, const uint8_t *pcx, size_t len,
                                    uint16_t sx, uint16_t sy, uint16_t sw, uint16_t sh,
                                    int mask_cyan, int mask_magenta)
{
    smac_pcx_image img;
    uint8_t mask[32] = {0};
    int result = -1;

    if (!out || !pcx || !len || smac_pcx_decode(pcx, len, &img) != 0)
        return -1;
    if (!sw) sw = img.width > sx ? (uint16_t)(img.width - sx) : 0;
    if (!sh) sh = img.height > sy ? (uint16_t)(img.height - sy) : 0;
    if (mask_cyan) smac_pcx_mask_set(mask, 254);
    if (mask_magenta) smac_pcx_mask_set(mask, 255);
    result = extract_sprite(&img, sx, sy, sw, sh, 0, 0, mask, out);
    smac_pcx_free(&img);
    return result;
}

void smac_iso_assets_free_extra(smac_iso_assets *a)
{
    if (!a)
        return;
    for (unsigned i = 0; i < SMAC_TER_COUNT; ++i)
        sprite_free(&a->ter_sprites[i]);
    for (unsigned i = 0; i < 8; ++i) {
        smac_iso_faction_art *fa = &a->faction_art[i];
        for (unsigned r = 0; r < 6; ++r)
            for (unsigned c = 0; c < 4; ++c)
                sprite_free(&fa->base_sprites[r][c]);
        sprite_free(&fa->logo);
        sprite_free(&fa->portrait_dl);
        sprite_free(&fa->portrait_diplo);
        sprite_free(&fa->portrait_council);
        sprite_free(&fa->diplo_landscape);
        sprite_free(&fa->council_logo);
        fa->loaded = 0;
    }
    sprite_free(&a->console_bezel);
    sprite_free(&a->btn_turn_dim);
    sprite_free(&a->btn_turn_lit);
    sprite_free(&a->pillar_left);
    sprite_free(&a->pillar_right);
    for (unsigned s = 0; s < 3; ++s) {
        sprite_free(&a->btn_globe[s]);
        sprite_free(&a->btn_grid[s]);
        sprite_free(&a->citizen_faces[s]);
        sprite_free(&a->menu_slats[s]);
    }
    sprite_free(&a->popup_chrome);
    sprite_free(&a->screen_frame);
    sprite_free(&a->workshop_bg);
    sprite_free(&a->socio_icons);
    sprite_free(&a->council_emblem);
    sprite_free(&a->report_icons);
    sprite_free(&a->holobook_bg);
    sprite_free(&a->hof_bg);
    sprite_free(&a->title_bg);
    sprite_free(&a->pickfac_bg);
}

uint32_t smac_iso_faction_color_ex(const smac_iso_assets *a, uint8_t faction_id,
                                   int role)
{
    if (!a || faction_id >= 8 || !a->faction_art[faction_id].loaded)
        return smac_iso_faction_color(faction_id);

    const smac_iso_faction_art *fa = &a->faction_art[faction_id];
    switch (role) {
    case SMAC_ISO_COLOR_TEXT: return fa->text_rgb;
    case SMAC_ISO_COLOR_BORDER: return fa->border_rgb;
    case SMAC_ISO_COLOR_VEHICLE: return fa->vehicle_rgb;
    default: return fa->primary_rgb;
    }
}

void smac_iso_blit_sprite(uint32_t *fb, unsigned vw, unsigned vh,
                          const smac_iso_sprite *sp, int32_t dx, int32_t dy,
                          uint32_t dst_w, uint32_t dst_h)
{
    if (!fb || !sp || !sp->rgba || !sp->w || !sp->h || !vw || !vh)
        return;
    if (!dst_w)
        dst_w = sp->w;
    if (!dst_h)
        dst_h = sp->h;

    /* Widen before adding unsigned extents to signed origins. */
    const int64_t left = dx < 0 ? 0 : dx, top = dy < 0 ? 0 : dy;
    const int64_t right = (int64_t)dx + dst_w, bottom = (int64_t)dy + dst_h;
    const int64_t x_end = right < (int64_t)vw ? right : (int64_t)vw;
    const int64_t y_end = bottom < (int64_t)vh ? bottom : (int64_t)vh;
    if (left >= x_end || top >= y_end)
        return;
    const uint64_t x_step = ((uint64_t)sp->w << 32) / dst_w;
    const uint64_t x_start_fp = (uint64_t)(left - dx) * x_step;
    for (int64_t y = top; y < y_end; ++y) {
        const uint32_t sy = (uint32_t)(((uint64_t)(y - dy) * sp->h) / dst_h);
        const uint32_t *src_row = sp->rgba + (size_t)sy * sp->w;
        uint32_t *dst_row = fb + (size_t)y * vw;
        uint64_t sx_fp = x_start_fp;
        for (int64_t x = left; x < x_end; ++x, sx_fp += x_step) {
            uint32_t sx = (uint32_t)(sx_fp >> 32);
            if (sx >= sp->w) sx = sp->w - 1u;
            const uint32_t px = src_row[sx];
            if ((px & 0xFFu) >= 128u)
                dst_row[x] = px | 0xFFu;
        }
    }
}
