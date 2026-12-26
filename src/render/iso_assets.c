/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "render/iso.h"
#include "fmt/hd_img.h"
#include "fmt/pcx.h"
#include "vfs/vfs.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static void sprite_free(smac_iso_sprite *sp)
{
    free(sp->rgba);
    *sp = (smac_iso_sprite){0};
}

static int hd_load(const char *dir, const char *name, smac_hd_image *img)
{
    static const char *const extensions[] = {"png", "tga", "bmp"};
    char path[1024];

    for (size_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); ++i) {
        int n = snprintf(path, sizeof(path), "%s/%s.%s", dir, name, extensions[i]);
        if (n < 0 || (size_t)n >= sizeof(path))
            return -1;
        if (smac_hd_img_load_file(path, img) == 0)
            return 0;
    }
    return -1;
}

static int hd_swatch(smac_iso_swatch *out, const smac_hd_image *img)
{
    uint32_t *pixels = malloc(56u * 56u * sizeof(*pixels));
    uint64_t sums[3] = {0, 0, 0};
    if (!pixels)
        return -1;

    for (unsigned y = 0; y < 56; ++y) {
        uint32_t sy = (uint32_t)((uint64_t)y * (img->height - 1u) * 65536u / 55u);
        uint32_t y0 = sy >> 16, y1 = y0 + (y0 + 1u < img->height);
        uint32_t fy = sy & 65535u;
        for (unsigned x = 0; x < 56; ++x) {
            uint32_t sx = (uint32_t)((uint64_t)x * (img->width - 1u) * 65536u / 55u);
            uint32_t x0 = sx >> 16, x1 = x0 + (x0 + 1u < img->width);
            uint32_t fx = sx & 65535u;
            uint32_t p[4] = {img->rgba[(size_t)y0 * img->width + x0],
                             img->rgba[(size_t)y0 * img->width + x1],
                             img->rgba[(size_t)y1 * img->width + x0],
                             img->rgba[(size_t)y1 * img->width + x1]};
            uint32_t pixel = 0;
            for (unsigned c = 0; c < 4; ++c) {
                unsigned shift = 24u - 8u * c;
                uint64_t top = (uint64_t)((p[0] >> shift) & 255u) * (65536u - fx) +
                               (uint64_t)((p[1] >> shift) & 255u) * fx;
                uint64_t bottom = (uint64_t)((p[2] >> shift) & 255u) * (65536u - fx) +
                                  (uint64_t)((p[3] >> shift) & 255u) * fx;
                uint32_t value = (uint32_t)((top * (65536u - fy) + bottom * fy +
                                             UINT64_C(0x80000000)) >> 32);
                pixel |= value << shift;
                if (c < 3)
                    sums[c] += value;
            }
            pixels[y * 56u + x] = pixel;
        }
    }
    free(out->rgba);
    *out = (smac_iso_swatch){56, 56,
        ((uint32_t)(sums[0] / 3136u) << 24) |
        ((uint32_t)(sums[1] / 3136u) << 16) |
        ((uint32_t)(sums[2] / 3136u) << 8) | 255u, pixels};
    return 0;
}

static void hd_sprite(smac_iso_sprite *out, smac_hd_image *img,
                      unsigned ax, unsigned ay)
{
    sprite_free(out);
    *out = (smac_iso_sprite){img->rgba, (uint16_t)img->width,
                             (uint16_t)img->height, (int16_t)ax, (int16_t)ay};
    img->rgba = NULL;
}

int smac_iso_assets_load_hd_pack(smac_iso_assets *a, const char *dir)
{
    static const char *const biomes[SMAC_ISO_BIOME_COUNT] = {
        "deep_sea", "shelf", "soil", "moist", "rainy", "arid", "rocky", "fungus"
    };
    static const char *const terrain[SMAC_TER_COUNT] = {
        "monolith", "nutrient_sea", "nutrient_land", "mineral_sea", "mineral_land",
        "energy_sea", "energy_land", "mine_sea", "mine_land", "solar_sea",
        "solar_land", "kelp", "condenser", "mirror", "borehole", "pod_sea",
        "pod_land", "farm", "enricher", "bunker", "airbase", "sensor"
    };
    smac_hd_image img = {0};
    char name[128];
    int loaded = 0;

    if (!a || !dir || !dir[0])
        return -1;
    for (unsigned i = 0; i < SMAC_ISO_BIOME_COUNT; ++i) {
        (void)snprintf(name, sizeof(name), "terrain/%s", biomes[i]);
        if (hd_load(dir, name, &img) == 0) {
            if (hd_swatch(&a->biomes[i], &img) == 0) {
                a->has_biome[i] = 1;
                a->hd_biome_mask |= (uint8_t)(1u << i);
                loaded = 1;
            }
            smac_hd_img_free(&img);
        }
    }
    for (unsigned i = 0; i < SMAC_TER_COUNT; ++i) {
        (void)snprintf(name, sizeof(name), "ter/%s", terrain[i]);
        if (hd_load(dir, name, &img) == 0) {
            hd_sprite(&a->ter_sprites[i], &img, 49u * img.width / 100u,
                      43u * img.height / 62u);
            smac_hd_img_free(&img);
            loaded = 1;
        }
    }
    for (unsigned slot = 1; slot <= 7; ++slot) {
        smac_iso_faction_art *fa = &a->faction_art[slot];
        for (unsigned r = 0; r < 6; ++r) {
            for (unsigned c = 0; c < 4; ++c) {
                (void)snprintf(name, sizeof(name), "bases/%u_%u_%u", slot, r, c);
                if (hd_load(dir, name, &img) == 0) {
                    hd_sprite(&fa->base_sprites[r][c], &img, img.width / 2u,
                              45u * img.height / 75u);
                    smac_hd_img_free(&img);
                    fa->loaded = 1;
                    loaded = 1;
                }
            }
        }
        (void)snprintf(name, sizeof(name), "portraits/%u_diplo", slot);
        if (hd_load(dir, name, &img) == 0) {
            hd_sprite(&fa->portrait_diplo, &img, 0, 0);
            smac_hd_img_free(&img);
            loaded = 1;
        }
    }
    if (!loaded)
        return -1;
    ++a->terrain_assets_gen;
    ++a->faction_assets_gen;
    a->terrain_cache_valid = 0;
    return 0;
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
    ++a->faction_assets_gen;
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
    if (result == 0) {
        if (++a->console_assets_gen == 0)
            a->console_assets_gen = 1;
        a->console_scaled_gen = 0;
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
    a->console_surface_valid = 0;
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
    a->console_surface_valid = 0;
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
    a->console_surface_valid = 0;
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

static smac_iso_sprite load_thumb_pcx(const smac_vfs *vfs, const char *path)
{
    uint8_t *buf;
    size_t len;
    if (!path || smac_vfs_read_file(vfs, path, 2u * 1024u * 1024u, &buf, &len) != 0)
        return (smac_iso_sprite){0};

    smac_pcx_image img;
    int rc = smac_pcx_decode(buf, len, &img);
    free(buf);
    if (rc != 0)
        return (smac_iso_sprite){0};

    size_t w = img.width;
    size_t h = img.height;
    const size_t max_dim = w > h ? w : h;
    if (max_dim > SMAC_ISO_THUMB_MAX_DIM) {
        w = w * SMAC_ISO_THUMB_MAX_DIM / max_dim;
        h = h * SMAC_ISO_THUMB_MAX_DIM / max_dim;
        if (w == 0u) w = 1u;
        if (h == 0u) h = 1u;
    }

    smac_iso_sprite sprite = {0};
    uint32_t *rgba = malloc(w * h * sizeof *rgba);
    if (rgba) {
        /* Expand only the palette entries sampled by the thumbnail. */
        for (size_t y = 0; y < h; ++y) {
            const uint8_t *row = img.pixels + (y * img.height / h) * img.width;
            for (size_t x = 0; x < w; ++x) {
                const uint8_t *rgb = img.palette + 3u * row[x * img.width / w];
                rgba[y * w + x] = ((uint32_t)rgb[0] << 24) |
                                  ((uint32_t)rgb[1] << 16) |
                                  ((uint32_t)rgb[2] << 8) | 0xFFu;
            }
        }
        sprite = (smac_iso_sprite){rgba, (uint16_t)w, (uint16_t)h, 0, 0};
    }
    smac_pcx_free(&img);
    return sprite;
}

const smac_iso_sprite *smac_iso_assets_get_thumb_pcx(smac_iso_assets *a,
                                                   const struct smac_vfs *vfs,
                                                   const char *rel_path)
{
    if (!a || !rel_path || !*rel_path)
        return NULL;
    const smac_vfs *use_vfs = vfs ? vfs : a->vfs;
    if (!use_vfs)
        return NULL;

    const uint64_t hash = smac_vfs_path_hash(rel_path);
    smac_iso_thumb_entry *slot = &a->thumbs[0];
    for (size_t i = 0; i < SMAC_ISO_THUMB_SLOTS; ++i) {
        smac_iso_thumb_entry *entry = &a->thumbs[i];
        if (entry->used && entry->path_hash == hash) {
            entry->last_used = ++a->thumb_tick;
            return entry->sprite.rgba ? &entry->sprite : NULL;
        }
        if (slot->used && (!entry->used || entry->last_used < slot->last_used))
            slot = entry;
    }

    const char *path = smac_vfs_find_by_hash(use_vfs, hash);
    sprite_free(&slot->sprite);
    *slot = (smac_iso_thumb_entry){
        .path_hash = hash,
        .last_used = ++a->thumb_tick,
        .sprite = load_thumb_pcx(use_vfs, path),
        .used = 1u
    };
    return slot->sprite.rgba ? &slot->sprite : NULL;
}

static void clear_composite_voxels(smac_voxel_cache *cache)
{
    for (size_t i = 0; i < SMAC_VOXEL_CACHE_CAPACITY; ++i) {
        smac_voxel_cache_entry *entry = &cache->entries[i];
        if (entry->used && (entry->model_key & SMAC_ISO_COMPOSITE_KEY_BIT)) {
            smac_voxel_sprite_free(&entry->sprite);
            *entry = (smac_voxel_cache_entry){0};
            --cache->count;
        }
    }
}

int smac_iso_assets_load_extra_cvr(smac_iso_assets *a, unsigned kind, unsigned idx,
                                   const uint8_t *data, size_t len)
{
    if (!a || !data || !len)
        return -1;

    smac_cvr *cvrs;
    uint8_t *loaded;
    unsigned count;
    switch (kind) {
    case 0:
        cvrs = a->chassis_cvrs;
        loaded = a->has_chassis_cvr;
        count = SMAC_ISO_CHASSIS_CVR_COUNT;
        break;
    case 1:
        cvrs = a->weapon_cvrs;
        loaded = a->has_weapon_cvr;
        count = SMAC_ISO_WEAPON_CVR_COUNT;
        break;
    case 2:
        cvrs = a->special_cvrs;
        loaded = a->has_special_cvr;
        count = SMAC_ISO_SPECIAL_CVR_COUNT;
        break;
    default:
        return -1;
    }

    if (idx >= count || smac_cvr_parse(data, len, &cvrs[idx]) != 0)
        return -1;
    if (loaded[idx]) {
        clear_composite_voxels(&a->voxel_cache);
        clear_composite_voxels(&a->ui_voxel_cache);
        a->console_surface_valid = 0;
    }
    loaded[idx] = 1u;
    return 0;
}

void smac_iso_assets_free_extra(smac_iso_assets *a)
{
    if (!a)
        return;
    free(a->sight_map);
    free(a->sub_detect_map);
    free(a->mini_fb);
    free(a->split_fb);
    free(a->fx_sites_x);
    free(a->fx_sites_y);
    free(a->fx_sites_kind);
    a->sight_map = a->sub_detect_map = NULL;
    a->mini_fb = a->split_fb = NULL;
    a->fx_sites_x = a->fx_sites_y = NULL;
    a->fx_sites_kind = NULL;
    a->sight_map_cap = a->sub_detect_cap = a->mini_fb_cap = a->split_fb_cap = 0;
    a->fx_sites_count = a->fx_sites_cap = 0;
    a->sight_valid = a->sub_detect_valid = a->fx_valid = a->entity_grid_valid = 0;
    free(a->bloom_buf_a);
    free(a->bloom_buf_b);
    a->bloom_buf_a = a->bloom_buf_b = NULL;
    a->bloom_cap = 0;
    a->bloom_w = a->bloom_h = 0;
    clear_composite_voxels(&a->voxel_cache);
    clear_composite_voxels(&a->ui_voxel_cache);
    for (unsigned i = 0; i < SMAC_ISO_CHASSIS_CVR_COUNT; ++i) {
        if (a->has_chassis_cvr[i])
            smac_cvr_free(&a->chassis_cvrs[i]);
        a->has_chassis_cvr[i] = 0;
    }
    for (unsigned i = 0; i < SMAC_ISO_WEAPON_CVR_COUNT; ++i) {
        if (a->has_weapon_cvr[i])
            smac_cvr_free(&a->weapon_cvrs[i]);
        a->has_weapon_cvr[i] = 0;
    }
    for (unsigned i = 0; i < SMAC_ISO_SPECIAL_CVR_COUNT; ++i) {
        if (a->has_special_cvr[i])
            smac_cvr_free(&a->special_cvrs[i]);
        a->has_special_cvr[i] = 0;
    }
    for (size_t i = 0; i < SMAC_ISO_THUMB_SLOTS; ++i) {
        sprite_free(&a->thumbs[i].sprite);
        a->thumbs[i] = (smac_iso_thumb_entry){0};
    }
    a->vfs = NULL;
    a->thumb_tick = 0;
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
    const uint32_t x_q = sp->w / dst_w, x_r = sp->w % dst_w;
    const uint64_t x_num0 = (uint64_t)(left - dx) * sp->w;
    const uint32_t sx0 = (uint32_t)(x_num0 / dst_w);
    const uint64_t rem0 = x_num0 % dst_w;
    for (int64_t y = top; y < y_end; ++y) {
        const uint32_t sy = (uint32_t)(((uint64_t)(y - dy) * sp->h) / dst_h);
        const uint32_t *src_row = sp->rgba + (size_t)sy * sp->w;
        uint32_t *dst_row = fb + (size_t)y * vw;
        uint32_t sx = sx0;
        uint64_t rem = rem0;
        for (int64_t x = left; x < x_end; ++x) {
            const uint32_t px = src_row[sx < sp->w ? sx : sp->w - 1u];
            if ((px & 0xFFu) >= 128u)
                dst_row[x] = px | 0xFFu;
            sx += x_q; rem += x_r;
            if (rem >= dst_w) { rem -= dst_w; ++sx; }
        }
    }
}

int smac_iso_ensure_console_cache(smac_iso_assets *a, unsigned dst_w, unsigned dst_h,
                                   int32_t by, uint16_t *out_opaque_y)
{
    if (!a || !a->scratch_enabled || !a->console_bezel.rgba || !a->console_bezel.w || !a->console_bezel.h ||
        !dst_w || !dst_h || dst_w > SIZE_MAX / sizeof(uint32_t) / dst_h)
        return -1;

    if (!a->console_scaled_rgba || !a->console_row_opaque ||
        a->console_scaled_w != dst_w || a->console_scaled_h != dst_h ||
        !a->console_assets_gen || a->console_scaled_gen != a->console_assets_gen) {
        uint32_t *scaled = malloc((size_t)dst_w * dst_h * sizeof *scaled);
        uint8_t *opaque = malloc((size_t)dst_h * sizeof *opaque);
        if (!scaled || !opaque) {
            free(scaled);
            free(opaque);
            return -1;
        }

        const smac_iso_sprite *sp = &a->console_bezel;
        const uint32_t x_q = sp->w / dst_w, x_r = sp->w % dst_w;
        for (unsigned y = 0; y < dst_h; ++y) {
            const uint32_t sy = (uint32_t)((uint64_t)y * sp->h / dst_h);
            const uint32_t *src = sp->rgba + (size_t)sy * sp->w;
            uint32_t *row = scaled + (size_t)y * dst_w;
            uint32_t sx = 0;
            uint64_t rem = 0;
            opaque[y] = 1;
            for (unsigned x = 0; x < dst_w; ++x) {
                const uint32_t px = src[sx < sp->w ? sx : sp->w - 1u];
                row[x] = (px & 0xFFu) >= 128u ? px | 0xFFu : 0u;
                if (!row[x]) opaque[y] = 0;
                sx += x_q; rem += x_r;
                if (rem >= dst_w) { rem -= dst_w; ++sx; }
            }
        }

        static const unsigned ref[][4] = {
            {5, 57, 243, 250}, {244, 67, 779, 250}, {780, 57, 1018, 250}
        };
        struct { unsigned left, top, right, bottom; } backings[3];
        for (unsigned i = 0; i < 3; ++i) {
            backings[i].left = (unsigned)((uint64_t)ref[i][0] * dst_w / 1024u);
            backings[i].top = (unsigned)((uint64_t)ref[i][1] * dst_h / 257u);
            backings[i].right = (unsigned)((uint64_t)ref[i][2] * dst_w / 1024u);
            backings[i].bottom = (unsigned)((uint64_t)ref[i][3] * dst_h / 257u);
        }
        unsigned first = dst_h;
        while (first > 0) {
            unsigned y = first - 1;
            if (!opaque[y]) {
                const uint32_t *row = scaled + (size_t)y * dst_w;
                unsigned x;
                for (x = 0; x < dst_w; ++x) {
                    if (row[x]) continue;
                    unsigned i;
                    for (i = 0; i < 3; ++i)
                        if (x >= backings[i].left && x < backings[i].right &&
                            y >= backings[i].top && y < backings[i].bottom)
                            break;
                    if (i == 3) break;
                }
                if (x != dst_w) break;
            }
            --first;
        }
        free(a->console_scaled_rgba);
        free(a->console_row_opaque);
        a->console_scaled_rgba = scaled;
        a->console_row_opaque = opaque;
        a->console_scaled_w = dst_w;
        a->console_scaled_h = dst_h;
        if (!a->console_assets_gen) a->console_assets_gen = 1;
        a->console_scaled_gen = a->console_assets_gen;
        a->console_opaque_y = (uint16_t)(first > UINT16_MAX ? UINT16_MAX : first);
    }
    if (out_opaque_y && by >= 0) {
        uint64_t y = (uint64_t)by + a->console_opaque_y;
        *out_opaque_y = (uint16_t)(y > UINT16_MAX ? UINT16_MAX : y);
    }
    return 0;
}

void smac_iso_blit_console_bezel(smac_iso_assets *a, uint32_t *fb, unsigned vw, unsigned vh,
                                 int32_t dy, uint32_t dst_w, uint32_t dst_h)
{
    if (!a || !fb || !vw || !vh) return;
    if (smac_iso_ensure_console_cache(a, dst_w, dst_h, dy, NULL)) {
        smac_iso_blit_sprite(fb, vw, vh, &a->console_bezel, 0, dy, dst_w, dst_h);
        return;
    }
    const unsigned x_end = dst_w < vw ? dst_w : vw;
    const int64_t top = dy < 0 ? 0 : dy;
    const int64_t bottom = (int64_t)dy + dst_h;
    const int64_t y_end = bottom < vh ? bottom : vh;
    for (int64_t y = top; y < y_end; ++y) {
        const size_t sy = (size_t)(y - dy);
        const uint32_t *src = a->console_scaled_rgba + sy * dst_w;
        uint32_t *dst = fb + (size_t)y * vw;
        if (a->console_row_opaque[sy])
            memcpy(dst, src, (size_t)x_end * sizeof *dst);
        else
            for (unsigned x = 0; x < x_end; ++x)
                if (src[x]) dst[x] = src[x];
    }
}
