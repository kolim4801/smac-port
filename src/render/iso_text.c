/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/iso.h"

#include <stdlib.h>
#include <string.h>

void smac_iso_assets_init(smac_iso_assets *a)
{
    if (!a) return;
    memset(a, 0, sizeof(*a));
    smac_voxel_cache_init(&a->voxel_cache);
    smac_voxel_cache_init(&a->ui_voxel_cache);
    a->scratch_enabled = 1u;
}

static void free_font_cache(smac_iso_font_cache *fc)
{
    if (!fc) return;
    for (size_t i = 0u; i < SMAC_ISO_ASCII_CACHE_SLOTS; ++i)
        free(fc->ascii[i].alpha);
    memset(fc, 0, sizeof *fc);
}

static void free_terrain_atlases(smac_iso_assets *a)
{
    for (unsigned r = 0; r < 8; ++r)
        for (unsigned c = 0; c < 4; ++c) free(a->land_swatches[r][c]);
    for (unsigned i = 0; i < 4; ++i) free(a->rocky_overlays[i]);
    for (unsigned i = 0; i < 15; ++i) {
        free(a->land_fungus[i]);
        free(a->sea_fungus[i]);
        free(a->forest_blobs[i]);
        free(a->farm_blobs[i]);
    }
    for (unsigned i = 0; i < 16; ++i) free(a->river_masks[i]);
    for (unsigned i = 0; i < 9; ++i) {
        free(a->road_spokes[i]);
        free(a->magtube_spokes[i]);
    }
}

void smac_iso_assets_free(smac_iso_assets *a)
{
    if (!a) return;
    free_terrain_atlases(a);
    for (unsigned i = 0; i < SMAC_ISO_BIOME_COUNT; ++i) free(a->biomes[i].rgba);
    for (unsigned i = 0; i < SMAC_ISO_MODEL_COUNT; ++i) smac_cvr_free(&a->models[i]);
    smac_voxel_cache_free(&a->voxel_cache);
    smac_voxel_cache_free(&a->ui_voxel_cache);
    for (unsigned i = 0; i < 3u; ++i) free_font_cache(&a->font_cache[i]);
    free(a->console_scaled_rgba);
    free(a->console_surface_rgba);
    free(a->console_row_opaque);
    free(a->minimap_cache);
    a->zrow_active = NULL;
    free(a->zrow_scratch);
    free(a->tile_base_scratch);
    free(a->tile_unit_scratch);
    free(a->terrain_fb);
    free(a->terrain_zrow);
    free(a->tile_vtx_cache);
    if (a->has_font) smac_ttf_close(&a->font);
    if (a->has_bold_font) smac_ttf_close(&a->bold_font);
    if (a->has_title_font) smac_ttf_close(&a->title_font);
    smac_iso_assets_free_extra(a);
    memset(a, 0, sizeof(*a));
}

static unsigned classify(unsigned r, unsigned g, unsigned b)
{
    if (b > r + 24 && g > r + 16)
        return g >= 88 ? SMAC_ISO_BIOME_SHELF : SMAC_ISO_BIOME_DEEP_SEA;
    if (r > g + 48 && r > b + 48) return SMAC_ISO_BIOME_FUNGUS;
    if (g >= r) return g <= 55 ? SMAC_ISO_BIOME_RAINY : SMAC_ISO_BIOME_MOIST;
    if (r >= 96 && g >= 72) return SMAC_ISO_BIOME_ARID;
    if (r >= 75 && g < 56) return SMAC_ISO_BIOME_ROCKY;
    return SMAC_ISO_BIOME_SOIL;
}

static uint32_t opaque_rgb(uint32_t r, uint32_t g, uint32_t b)
{
    return (r << 24) | (g << 16) | (b << 8) | 255u;
}

static int terrain_transparent(unsigned idx, const uint8_t *rgb)
{
    return idx >= 250 || (rgb[0] >= 248 && rgb[1] <= 8 && rgb[2] >= 248) ||
           (rgb[0] == 125 && rgb[1] == 0 && rgb[2] == 128);
}

static uint32_t *terrain_cell(const smac_pcx_image *img, unsigned x0,
                              unsigned y0, int opaque)
{
    uint32_t *pixels = malloc(56u * 56u * sizeof(*pixels));
    uint32_t r = 0, g = 0, b = 0, count = 0;
    if (!pixels) return NULL;
    for (unsigned y = 0; y < 56; ++y)
        for (unsigned x = 0; x < 56; ++x) {
            unsigned idx = img->pixels[(size_t)(y0 + y) * img->width + x0 + x];
            const uint8_t *rgb = img->palette + 3 * idx;
            uint32_t color = 0;
            if (!terrain_transparent(idx, rgb)) {
                color = opaque_rgb(rgb[0], rgb[1], rgb[2]);
                r += rgb[0]; g += rgb[1]; b += rgb[2]; ++count;
            }
            pixels[y * 56u + x] = color;
        }
    if (opaque) {
        uint32_t average = count ? opaque_rgb(r / count, g / count, b / count) :
                                   opaque_rgb(0, 0, 0);
        for (unsigned i = 0; i < 56u * 56u; ++i)
            if (!pixels[i]) pixels[i] = average;
    }
    return pixels;
}

int smac_iso_assets_load_terrain_pcx(smac_iso_assets *a, const uint8_t *data, size_t len)
{
    smac_pcx_image img;
    smac_pcx_rect cells[256], winners[SMAC_ISO_BIOME_COUNT];
    uint32_t scores[SMAC_ISO_BIOME_COUNT] = {0}, averages[SMAC_ISO_BIOME_COUNT];
    smac_iso_swatch next[SMAC_ISO_BIOME_COUNT] = {0};
    smac_iso_assets atlas = {0};
    size_t count;
    int result = -1;
    if (!a || !data || smac_pcx_decode(data, len, &img) != 0) return -1;
    if (img.width >= 1024 && img.height >= 768) {
        static const uint16_t coords[SMAC_ISO_BIOME_COUNT][2] = {
            [SMAC_ISO_BIOME_SHELF] = {280, 79},
            [SMAC_ISO_BIOME_DEEP_SEA] = {280, 136},
            [SMAC_ISO_BIOME_ARID] = {1, 58},
            [SMAC_ISO_BIOME_SOIL] = {1, 172},
            [SMAC_ISO_BIOME_MOIST] = {1, 343},
            [SMAC_ISO_BIOME_RAINY] = {1, 514},
            [SMAC_ISO_BIOME_ROCKY] = {58, 628},
            [SMAC_ISO_BIOME_FUNGUS] = {394, 687}
        };
        for (unsigned i = 0; i < SMAC_ISO_BIOME_COUNT; ++i) {
            uint32_t r = 0, g = 0, b = 0, opaque = 0;
            uint32_t *pixels = malloc(56u * 56u * sizeof(*pixels));
            if (!pixels) goto done;
            next[i] = (smac_iso_swatch){56, 56, 0, pixels};
            if (i == SMAC_ISO_BIOME_FUNGUS) {
                for (unsigned y = 0; y < 56; ++y)
                    for (unsigned x = 0; x < 56; ++x) {
                        unsigned idx = img.pixels[(size_t)(coords[i][1] + y) * img.width + coords[i][0] + x];
                        if (idx >= 252) continue;
                        r += img.palette[3 * idx];
                        g += img.palette[3 * idx + 1];
                        b += img.palette[3 * idx + 2];
                        ++opaque;
                    }
                if (!opaque) {
                    for (unsigned y = 0; y < 56; ++y)
                        for (unsigned x = 0; x < 56; ++x) {
                            unsigned idx = img.pixels[(size_t)(coords[i][1] + y) * img.width + coords[i][0] + x];
                            r += img.palette[3 * idx];
                            g += img.palette[3 * idx + 1];
                            b += img.palette[3 * idx + 2];
                        }
                    opaque = 56u * 56u;
                }
            }
            uint32_t average = opaque ? opaque_rgb(r / opaque, g / opaque, b / opaque) :
                                       opaque_rgb(0, 0, 0);
            r = g = b = 0;
            for (unsigned y = 0; y < 56; ++y)
                for (unsigned x = 0; x < 56; ++x) {
                    unsigned idx = img.pixels[(size_t)(coords[i][1] + y) * img.width + coords[i][0] + x];
                    if (i == SMAC_ISO_BIOME_ROCKY && idx >= 252)
                        idx = img.pixels[(size_t)(58 + y) * img.width + 1 + x];
                    const uint8_t *rgb = img.palette + 3 * idx;
                    uint32_t color = i == SMAC_ISO_BIOME_FUNGUS && idx >= 252 ?
                        average : opaque_rgb(rgb[0], rgb[1], rgb[2]);
                    pixels[y * 56u + x] = color;
                    r += color >> 24;
                    g += (color >> 16) & 255u;
                    b += (color >> 8) & 255u;
                }
            next[i].avg_rgba = opaque_rgb(r / (56u * 56u), g / (56u * 56u), b / (56u * 56u));
        }
        for (unsigned r = 0; r < 8; ++r)
            for (unsigned c = 0; c < 4; ++c)
                if (!(atlas.land_swatches[r][c] = terrain_cell(&img, 1 + c * 57,
                                                               115 + r * 57, 1))) goto done;
        struct atlas_group {
            uint32_t **cells;
            unsigned count, cols, x, y;
        } groups[] = {
            {atlas.rocky_overlays, 4, 4, 1, 1},
            {atlas.land_fungus, 15, 4, 280, 516},
            {atlas.sea_fungus, 15, 4, 508, 516},
            {atlas.forest_blobs, 15, 4, 526, 259},
            {atlas.farm_blobs, 15, 4, 526, 6},
            {atlas.river_masks, 16, 4, 280, 259},
            {atlas.road_spokes, 9, 3, 775, 395},
            {atlas.magtube_spokes, 9, 3, 775, 566}
        };
        for (unsigned g = 0; g < sizeof(groups) / sizeof(groups[0]); ++g)
            for (unsigned i = 0; i < groups[g].count; ++i)
                if (!(groups[g].cells[i] = terrain_cell(&img,
                        groups[g].x + (i % groups[g].cols) * 57,
                        groups[g].y + (i / groups[g].cols) * 57, 0))) goto done;
        atlas.has_terrain_atlases = 1;
        result = 0;
        goto commit;
    }
    if (smac_pcx_find_atlas_cells(&img, 254, 16, 16, cells, 256, &count) != 0)
        goto done;
    if (count == 0) cells[count++] = (smac_pcx_rect){0, 0, img.width, img.height};
    for (size_t i = 0; i < count && i < 256; ++i) {
        smac_pcx_rect c = cells[i];
        uint64_t r = 0, g = 0, b = 0, opaque = 0;
        for (unsigned y = 0; y < c.height; ++y)
            for (unsigned x = 0; x < c.width; ++x) {
                unsigned index = img.pixels[(size_t)(c.y + y) * img.width + c.x + x];
                if (index == 255) continue;
                r += img.palette[3 * index];
                g += img.palette[3 * index + 1];
                b += img.palette[3 * index + 2];
                ++opaque;
            }
        if (!opaque) continue;
        r /= opaque;
        g /= opaque;
        b /= opaque;
        unsigned slot = classify(r, g, b);
        if (opaque > scores[slot]) {
            scores[slot] = opaque;
            winners[slot] = c;
            averages[slot] = opaque_rgb(r, g, b);
        }
    }
    unsigned land = scores[SMAC_ISO_BIOME_MOIST] > scores[SMAC_ISO_BIOME_SOIL]
                  ? SMAC_ISO_BIOME_MOIST : SMAC_ISO_BIOME_SOIL;
    if (!scores[land])
        for (unsigned i = SMAC_ISO_BIOME_SOIL; i < SMAC_ISO_BIOME_COUNT; ++i)
            if (scores[i] > scores[land]) land = i;
    for (unsigned i = 0; i < SMAC_ISO_BIOME_COUNT; ++i) {
        unsigned source = scores[i] ? i : (i < SMAC_ISO_BIOME_SOIL ? 1u - i : land);
        if (!scores[source]) continue;
        smac_pcx_rect c = winners[source];
        uint16_t sw = c.width > 256 ? 256 : c.width;
        uint16_t sh = c.height > 256 ? 256 : c.height;
        uint32_t *pixels = malloc((size_t)sw * sh * sizeof(*pixels));
        if (!pixels) { result = -1; goto done; }
        next[i] = (smac_iso_swatch){sw, sh, averages[source], pixels};
        for (unsigned y = 0; y < sh; ++y)
            for (unsigned x = 0; x < sw; ++x) {
                unsigned index = img.pixels[(size_t)(c.y + y) * img.width + c.x + x];
                const uint8_t *rgb = img.palette + 3 * index;
                pixels[(size_t)y * sw + x] = index == 255
                    ? averages[source] : opaque_rgb(rgb[0], rgb[1], rgb[2]);
            }
        result = 0;
    }
commit:
    if (result == 0) {
        free_terrain_atlases(a);
        memcpy(a->land_swatches, atlas.land_swatches, sizeof(a->land_swatches));
        memcpy(a->rocky_overlays, atlas.rocky_overlays, sizeof(a->rocky_overlays));
        memcpy(a->land_fungus, atlas.land_fungus, sizeof(a->land_fungus));
        memcpy(a->sea_fungus, atlas.sea_fungus, sizeof(a->sea_fungus));
        memcpy(a->forest_blobs, atlas.forest_blobs, sizeof(a->forest_blobs));
        memcpy(a->farm_blobs, atlas.farm_blobs, sizeof(a->farm_blobs));
        memcpy(a->river_masks, atlas.river_masks, sizeof(a->river_masks));
        memcpy(a->road_spokes, atlas.road_spokes, sizeof(a->road_spokes));
        memcpy(a->magtube_spokes, atlas.magtube_spokes, sizeof(a->magtube_spokes));
        a->has_terrain_atlases = atlas.has_terrain_atlases;
        memset(&atlas, 0, sizeof(atlas));
        for (unsigned i = 0; i < SMAC_ISO_BIOME_COUNT; ++i) {
            free(a->biomes[i].rgba);
            a->biomes[i] = next[i];
            a->has_biome[i] = next[i].rgba != NULL;
            next[i].rgba = NULL;
        }
        ++a->terrain_assets_gen;
        a->terrain_cache_valid = 0;
    }
done:
    free_terrain_atlases(&atlas);
    for (unsigned i = 0; i < SMAC_ISO_BIOME_COUNT; ++i) free(next[i].rgba);
    smac_pcx_free(&img);
    return result;
}

int smac_iso_assets_load_model_cvr(smac_iso_assets *a, unsigned slot,
                                  const uint8_t *data, size_t len)
{
    smac_cvr tmp = {0};
    if (!a || !data || slot >= SMAC_ISO_MODEL_COUNT ||
        smac_cvr_parse(data, len, &tmp) != 0) return -1;
    smac_cvr_free(&a->models[slot]);
    a->models[slot] = tmp;
    a->has_model[slot] = 1;
    smac_voxel_cache_free(&a->voxel_cache);
    smac_voxel_cache_init(&a->voxel_cache);
    smac_voxel_cache_free(&a->ui_voxel_cache);
    smac_voxel_cache_init(&a->ui_voxel_cache);
    a->console_surface_valid = 0;
    return 0;
}

static int load_font_slot(const uint8_t *data, size_t len, uint16_t pixel_size,
                           smac_ttf *dst_font, uint8_t *dst_has,
                           smac_iso_font_cache *fc)
{
    smac_ttf tmp = {0};
    if (!data) return -1;
    int status = smac_ttf_open(data, len, pixel_size, &tmp);
    if (status != SMAC_TTF_OK)
        return status == SMAC_TTF_ERR_UNAVAILABLE ? status : -1;
    free_font_cache(fc);
    if (*dst_has) smac_ttf_close(dst_font);
    *dst_font = tmp;
    *dst_has = 1;
    return 0;
}

int smac_iso_assets_load_font_ttf(smac_iso_assets *a, const uint8_t *data,
                                  size_t len, uint16_t pixel_size)
{
    if (!a || load_font_slot(data, len, pixel_size, &a->font, &a->has_font,
                             &a->font_cache[0]) != 0) return -1;
    a->console_surface_valid = 0;
    return 0;
}

int smac_iso_assets_load_bold_font_ttf(smac_iso_assets *a, const uint8_t *data,
                                       size_t len, uint16_t pixel_size)
{
    if (!a || load_font_slot(data, len, pixel_size, &a->bold_font, &a->has_bold_font,
                             &a->font_cache[1]) != 0) return -1;
    a->console_surface_valid = 0;
    return 0;
}

int smac_iso_assets_load_title_font_ttf(smac_iso_assets *a, const uint8_t *data,
                                        size_t len, uint16_t pixel_size)
{
    if (!a || load_font_slot(data, len, pixel_size, &a->title_font, &a->has_title_font,
                             &a->font_cache[2]) != 0) return -1;
    a->console_surface_valid = 0;
    return 0;
}

static smac_ttf *resolve_font_slot(smac_iso_assets *assets, int font_role,
                                   smac_iso_font_cache **out_cache)
{
    if (out_cache) *out_cache = NULL;
    if (!assets) return NULL;
    if (font_role == SMAC_ISO_FONT_TITLE && assets->has_title_font) {
        if (out_cache) *out_cache = &assets->font_cache[2];
        return &assets->title_font;
    }
    if ((font_role == SMAC_ISO_FONT_TITLE || font_role == SMAC_ISO_FONT_BOLD) &&
        assets->has_bold_font) {
        if (out_cache) *out_cache = &assets->font_cache[1];
        return &assets->bold_font;
    }
    if (!assets->has_font) return NULL;
    if (out_cache) *out_cache = &assets->font_cache[0];
    return &assets->font;
}

int32_t smac_iso_font_line_height(const smac_iso_assets *assets, int font_role)
{
    const smac_ttf *f = NULL;
    if (assets) {
        if (font_role == SMAC_ISO_FONT_TITLE && assets->has_title_font) f = &assets->title_font;
        else if ((font_role == SMAC_ISO_FONT_TITLE || font_role == SMAC_ISO_FONT_BOLD) &&
                 assets->has_bold_font) f = &assets->bold_font;
        else if (assets->has_font) f = &assets->font;
    }
    return f && f->line_height > 0 ? f->line_height : f ? f->pixel_size : 7;
}

uint32_t smac_iso_faction_color(uint8_t f)
{
    static const uint32_t colors[] = {
        0x808088, 0x20B030, 0x2058F0, 0xD0DCE8, 0xE8C820, 0x788C90, 0xE87820, 0x48B8E8
    };
    return colors[f < 8 ? f : 0];
}

static void blend(uint32_t *dst, uint32_t rgba)
{
    uint32_t alpha = rgba & 255u;
    if (alpha == 255u) *dst = rgba;
    else if (alpha) {
        uint32_t inv = 255u - alpha;
        uint32_t d = *dst;
        uint32_t r = (((rgba >> 24) & 255u) * alpha + ((d >> 24) & 255u) * inv + 128u);
        uint32_t g = (((rgba >> 16) & 255u) * alpha + ((d >> 16) & 255u) * inv + 128u);
        uint32_t b = (((rgba >> 8) & 255u) * alpha + ((d >> 8) & 255u) * inv + 128u);
        r = (r + (r >> 8)) >> 8;
        g = (g + (g >> 8)) >> 8;
        b = (b + (b >> 8)) >> 8;
        *dst = (r << 24) | (g << 16) | (b << 8) | 255u;
    }
}

void smac_iso_draw_rect(uint32_t *fb, unsigned vw, unsigned vh, int32_t x,
                        int32_t y, int32_t w, int32_t h, uint32_t rgba)
{
    if (!fb || w <= 0 || h <= 0 || !(rgba & 255u)) return;
    int64_t right = (int64_t)x + w, bottom = (int64_t)y + h;
    if (right > vw) right = vw;
    if (bottom > vh) bottom = vh;
    if (right <= 0 || bottom <= 0 || x >= (int64_t)vw || y >= (int64_t)vh) return;
    if ((rgba & 255u) == 255u) {
        for (int64_t py = y < 0 ? 0 : y; py < bottom; ++py) {
            uint32_t *row = fb + (size_t)py * vw;
            for (int64_t px = x < 0 ? 0 : x; px < right; ++px)
                row[px] = rgba;
        }
    } else {
        for (int64_t py = y < 0 ? 0 : y; py < bottom; ++py) {
            uint32_t *row = fb + (size_t)py * vw;
            for (int64_t px = x < 0 ? 0 : x; px < right; ++px)
                blend(&row[px], rgba);
        }
    }
}

/* Five columns per glyph, low bit at the top. */
static const uint8_t *bitmap(unsigned c)
{
    static const char keys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+/:.,()!?%=<> ";
    static const uint8_t glyphs[][5] = {
        {126,9,9,9,126}, {127,73,73,73,54}, {62,65,65,65,34},
        {127,65,65,34,28}, {127,73,73,65,65}, {127,9,9,1,1},
        {62,65,73,73,122}, {127,8,8,8,127}, {65,65,127,65,65},
        {32,64,65,63,1}, {127,8,20,34,65}, {127,64,64,64,64},
        {127,2,12,2,127}, {127,4,8,16,127}, {62,65,65,65,62},
        {127,9,9,9,6}, {62,65,81,33,94}, {127,9,25,41,70},
        {38,73,73,73,50}, {1,1,127,1,1}, {63,64,64,64,63},
        {15,48,64,48,15}, {63,64,56,64,63}, {99,20,8,20,99},
        {3,4,120,4,3}, {97,81,73,69,67}, {62,81,73,69,62},
        {0,66,127,64,0}, {98,81,73,73,70}, {34,65,73,73,54},
        {24,20,18,127,16}, {39,69,69,69,57}, {60,74,73,73,48},
        {1,1,113,9,7}, {54,73,73,73,54}, {6,73,73,41,30},
        {8,8,8,8,8}, {8,8,62,8,8}, {64,48,8,6,1}, {0,0,36,0,0},
        {0,0,64,0,0}, {0,64,48,0,0}, {0,28,34,65,0}, {0,65,34,28,0},
        {0,0,95,0,0}, {2,1,81,9,6}, {67,35,8,98,97},
        {20,20,20,20,20}, {8,20,34,65,0}, {0,65,34,20,8}, {0}
    };
    if (!c) return glyphs[sizeof(glyphs) / sizeof(glyphs[0]) - 1];
    if (c >= 'a' && c <= 'z') c = c - 'a' + 'A';
    const char *key = strchr(keys, (int)c);
    return glyphs[key ? (size_t)(key - keys) : (size_t)(strchr(keys, '?') - keys)];
}

static uint32_t next_codepoint(const char **p)
{
    const char *start = *p;
    unsigned lead = (unsigned char)*start;
    uint32_t cp, min;
    unsigned length;

    *p = start + 1;
    if (lead < 0x80)
        return lead < 0x20 ? '?' : lead;

    if (lead >= 0xC2 && lead <= 0xDF) {
        cp = lead & 0x1Fu;
        min = 0x80;
        length = 2;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        cp = lead & 0x0Fu;
        min = 0x800;
        length = 3;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        cp = lead & 0x07u;
        min = 0x10000;
        length = 4;
    } else {
        return '?';
    }

    for (unsigned i = 1; i < length; ++i) {
        unsigned byte = (unsigned char)start[i];
        if (byte < 0x80 || byte > 0xBF)
            return '?';
        cp = (cp << 6) | (byte & 0x3Fu);
    }
    if (cp < min || (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF)
        return '?';

    *p = start + length;
    return cp;
}

static int lookup_glyph(smac_ttf *f, smac_iso_font_cache *fc, uint32_t cp,
                        smac_ttf_glyph *out)
{
    if (fc && cp >= SMAC_ISO_ASCII_CACHE_FIRST && cp <= SMAC_ISO_ASCII_CACHE_LAST) {
        smac_iso_glyph_entry *e = &fc->ascii[cp - SMAC_ISO_ASCII_CACHE_FIRST];
        if (e->has_bitmap) {
            *out = (smac_ttf_glyph){
                .advance_x = e->advance_x,
                .bearing_x = e->bearing_x,
                .bearing_y = e->bearing_y,
                .width = e->width,
                .height = e->height,
                .alpha = e->alpha
            };
            return 0;
        }
        smac_ttf_glyph g;
        if (smac_ttf_rasterize_glyph(f, cp, SMAC_TTF_RENDER_GRAY, &g) != 0)
            return -1;
        e->advance_x = g.advance_x;
        e->bearing_x = g.bearing_x;
        e->bearing_y = g.bearing_y;
        e->width = g.width;
        e->height = g.height;
        e->has_adv = 1;
        size_t sz = (size_t)g.width * (size_t)g.height;
        if (sz == 0u || !g.alpha) {
            e->has_bitmap = 1;
            e->alpha = NULL;
            *out = g;
            return 0;
        }
        if (sz <= SMAC_ISO_GLYPH_CACHE_MAX_BYTES &&
            fc->bytes_used <= SMAC_ISO_GLYPH_CACHE_MAX_BYTES - sz) {
            e->alpha = malloc(sz);
            if (e->alpha) {
                memcpy(e->alpha, g.alpha, sz);
                fc->bytes_used += sz;
                e->has_bitmap = 1;
                *out = g;
                out->alpha = e->alpha;
                return 0;
            }
        }
        *out = g;
        return 0;
    }
    return smac_ttf_rasterize_glyph(f, cp, SMAC_TTF_RENDER_GRAY, out);
}

void smac_iso_prewarm_fonts(smac_iso_assets *assets)
{
    if (!assets) return;
    for (int role = 0; role < 3; ++role) {
        smac_iso_font_cache *fc = NULL;
        smac_ttf *f = resolve_font_slot(assets, role, &fc);
        if (!f || !fc) continue;
        for (uint32_t cp = SMAC_ISO_ASCII_CACHE_FIRST; cp <= SMAC_ISO_ASCII_CACHE_LAST; ++cp) {
            smac_ttf_glyph g;
            (void)lookup_glyph(f, fc, cp, &g);
        }
    }
}

void smac_iso_draw_text_ex(smac_iso_assets *assets, int font_role, uint32_t *fb, unsigned vw,
                        unsigned vh, int32_t x, int32_t y, const char *text,
                        uint32_t rgba)
{
    if (!fb || !text || !(rgba & 255u)) return;
    smac_iso_font_cache *fc = NULL;
    smac_ttf *f = resolve_font_slot(assets, font_role, &fc);
    uint32_t text_alpha = rgba & 255u;
    uint32_t rgb_mask = rgba & 0xFFFFFF00u;
    int64_t pen = x;
    while (*text && pen < (int64_t)vw - INT16_MIN) {
        uint32_t cp = next_codepoint(&text);
        if (f) {
            smac_ttf_glyph g;
            if (lookup_glyph(f, fc, cp, &g) != 0)
                continue;
            int64_t left = pen + g.bearing_x;
            int64_t top = (int64_t)y + f->ascender - g.bearing_y;
            if (g.alpha && g.width > 0u && g.height > 0u) {
                unsigned r0 = top < 0 ? (unsigned)(-top) : 0u;
                unsigned r1 = g.height;
                if (top + (int64_t)r1 > (int64_t)vh)
                    r1 = top < (int64_t)vh ? (unsigned)((int64_t)vh - top) : 0u;
                unsigned c0 = left < 0 ? (unsigned)(-left) : 0u;
                unsigned c1 = g.width;
                if (left + (int64_t)c1 > (int64_t)vw)
                    c1 = left < (int64_t)vw ? (unsigned)((int64_t)vw - left) : 0u;
                for (unsigned row = r0; row < r1; ++row) {
                    const uint8_t *src_row = g.alpha + (size_t)row * g.width;
                    uint32_t *dst_row = fb + (size_t)(top + row) * vw + (size_t)left;
                    for (unsigned col = c0; col < c1; ++col) {
                        uint32_t prod = text_alpha * src_row[col];
                        unsigned a = (prod + 1u + (prod >> 8)) >> 8;
                        if (a) blend(&dst_row[col], rgb_mask | a);
                    }
                }
            }
            pen += g.advance_x;
        } else {
            const uint8_t *glyph = cp < 0x80 ? bitmap((unsigned)cp) : bitmap('?');
            for (unsigned row = 0; row < 7; ++row)
                for (unsigned col = 0; col < 5; ++col) {
                    int64_t px = pen + col, py = (int64_t)y + row;
                    if (px >= 0 && py >= 0 && px < vw && py < vh && (glyph[col] & (1u << row)))
                        blend(&fb[(size_t)py * vw + (size_t)px], rgba);
                }
            pen += 6;
        }
    }
}

int32_t smac_iso_measure_text_ex(smac_iso_assets *assets, int font_role, const char *text)
{
    if (!text) return 0;
    smac_iso_font_cache *fc = NULL;
    smac_ttf *f = resolve_font_slot(assets, font_role, &fc);
    if (f) {
        int64_t width = 0;
        while (*text) {
            uint32_t cp = next_codepoint(&text);
            int16_t adv;
            if (fc && cp >= SMAC_ISO_ASCII_CACHE_FIRST && cp <= SMAC_ISO_ASCII_CACHE_LAST) {
                smac_iso_glyph_entry *e = &fc->ascii[cp - SMAC_ISO_ASCII_CACHE_FIRST];
                if (e->has_adv) {
                    adv = e->advance_x;
                } else {
                    if (smac_ttf_measure_glyph(f, cp, &adv, NULL) != 0)
                        continue;
                    e->advance_x = adv;
                    e->has_adv = 1;
                }
            } else if (smac_ttf_measure_glyph(f, cp, &adv, NULL) != 0) {
                continue;
            }
            width += adv;
            if (width < INT32_MIN || width > INT32_MAX) return -1;
        }
        return (int32_t)width;
    }
    int32_t width = 0;
    while (*text) {
        next_codepoint(&text);
        if (width > INT32_MAX - 6) return -1;
        width += 6;
    }
    return width;
}

void smac_iso_draw_text(smac_iso_assets *assets, uint32_t *fb, unsigned vw,
                        unsigned vh, int32_t x, int32_t y, const char *text,
                        uint32_t rgba)
{
    smac_iso_draw_text_ex(assets, SMAC_ISO_FONT_UI, fb, vw, vh, x, y, text, rgba);
}

int32_t smac_iso_measure_text(smac_iso_assets *assets, const char *text)
{
    return smac_iso_measure_text_ex(assets, SMAC_ISO_FONT_UI, text);
}
