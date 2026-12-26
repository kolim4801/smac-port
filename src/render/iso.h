/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_RENDER_ISO_H
#define SMAC_RENDER_ISO_H

#include "fmt/cvr.h"
#include "fmt/pcx.h"
#include "fmt/ttf.h"
#include "render/voxel.h"
#include "sim/world.h"

#include <stddef.h>
#include <stdint.h>

struct smac_vfs;

enum {
    SMAC_ISO_DEFAULT_TILE_W = 80,
    SMAC_ISO_DEFAULT_TILE_H = 40,
    SMAC_ISO_DEFAULT_ELEV_PX = 10
};

enum smac_iso_biome {
    SMAC_ISO_BIOME_DEEP_SEA = 0,
    SMAC_ISO_BIOME_SHELF,
    SMAC_ISO_BIOME_SOIL,
    SMAC_ISO_BIOME_MOIST,
    SMAC_ISO_BIOME_RAINY,
    SMAC_ISO_BIOME_ARID,
    SMAC_ISO_BIOME_ROCKY,
    SMAC_ISO_BIOME_FUNGUS,
    SMAC_ISO_BIOME_COUNT
};

enum smac_iso_model_slot {
    SMAC_ISO_MODEL_COLONY = 0,
    SMAC_ISO_MODEL_FORMER,
    SMAC_ISO_MODEL_INFANTRY,
    SMAC_ISO_MODEL_ROVER,
    SMAC_ISO_MODEL_FOIL,
    SMAC_ISO_MODEL_AIR,
    SMAC_ISO_MODEL_NATIVE,
    SMAC_ISO_MODEL_COUNT
};

enum {
    SMAC_ISO_CHASSIS_CVR_COUNT = 20u,
    SMAC_ISO_WEAPON_CVR_COUNT = 16u,
    SMAC_ISO_SPECIAL_CVR_COUNT = 8u
};

#define SMAC_ISO_COMPOSITE_KEY_BIT UINT64_C(0x80000000)

typedef struct smac_iso_swatch {
    uint16_t width;
    uint16_t height;
    uint32_t avg_rgba;
    uint32_t *rgba;
} smac_iso_swatch;

typedef struct smac_iso_sprite {
    uint32_t *rgba;
    uint16_t w;
    uint16_t h;
    int16_t anchor_x;
    int16_t anchor_y;
} smac_iso_sprite;

enum {
    SMAC_ISO_THUMB_SLOTS = 24u,
    SMAC_ISO_THUMB_MAX_DIM = 96u
};

typedef struct smac_iso_thumb_entry {
    uint64_t path_hash;
    uint64_t last_used;
    smac_iso_sprite sprite;
    uint8_t used;
} smac_iso_thumb_entry;

enum smac_iso_ter_sprite {
    SMAC_TER_MONOLITH = 0,
    SMAC_TER_NUTRIENT_SEA,
    SMAC_TER_NUTRIENT_LAND,
    SMAC_TER_MINERAL_SEA,
    SMAC_TER_MINERAL_LAND,
    SMAC_TER_ENERGY_SEA,
    SMAC_TER_ENERGY_LAND,
    SMAC_TER_MINE_SEA,
    SMAC_TER_MINE_LAND,
    SMAC_TER_SOLAR_SEA,
    SMAC_TER_SOLAR_LAND,
    SMAC_TER_KELP,
    SMAC_TER_CONDENSER,
    SMAC_TER_MIRROR,
    SMAC_TER_BOREHOLE,
    SMAC_TER_POD_SEA,
    SMAC_TER_POD_LAND,
    SMAC_TER_FARM,
    SMAC_TER_ENRICHER,
    SMAC_TER_BUNKER,
    SMAC_TER_AIRBASE,
    SMAC_TER_SENSOR,
    SMAC_TER_COUNT
};

enum smac_iso_font_role {
    SMAC_ISO_FONT_UI = 0,
    SMAC_ISO_FONT_BOLD = 1,
    SMAC_ISO_FONT_TITLE = 2
};

enum smac_iso_color_role {
    SMAC_ISO_COLOR_PRIMARY = 0,
    SMAC_ISO_COLOR_TEXT = 1,
    SMAC_ISO_COLOR_BORDER = 2,
    SMAC_ISO_COLOR_VEHICLE = 3
};

typedef struct smac_iso_faction_art {
    smac_iso_sprite base_sprites[6][4];
    smac_iso_sprite logo;
    smac_iso_sprite portrait_dl;
    smac_iso_sprite portrait_diplo;
    smac_iso_sprite portrait_council;
    smac_iso_sprite diplo_landscape;
    smac_iso_sprite council_logo;
    uint32_t primary_rgb;
    uint32_t text_rgb;
    uint32_t border_rgb;
    uint32_t vehicle_rgb;
    uint8_t loaded;
} smac_iso_faction_art;

enum {
    SMAC_ISO_ASCII_CACHE_FIRST = 0x20u,
    SMAC_ISO_ASCII_CACHE_LAST = 0x7Eu,
    SMAC_ISO_ASCII_CACHE_SLOTS = SMAC_ISO_ASCII_CACHE_LAST - SMAC_ISO_ASCII_CACHE_FIRST + 1u,
    SMAC_ISO_GLYPH_CACHE_MAX_BYTES = 192u * 1024u
};

typedef struct smac_iso_glyph_entry {
    int16_t advance_x;
    int16_t bearing_x;
    int16_t bearing_y;
    uint16_t width;
    uint16_t height;
    uint8_t has_adv;
    uint8_t has_bitmap;
    uint8_t *alpha;
} smac_iso_glyph_entry;

typedef struct smac_iso_font_cache {
    size_t bytes_used;
    smac_iso_glyph_entry ascii[SMAC_ISO_ASCII_CACHE_SLOTS];
} smac_iso_font_cache;

typedef struct smac_iso_tile_vtx {
    int16_t h[4];
    int16_t vc_contour[4];
    int16_t vc_rain[4];
    int16_t vc_shade[4];
    uint8_t vc_explored_w[4];
    uint8_t vc_sight_w[4];
    int16_t center_contour;
    int16_t center_rain;
    int16_t center_shade;
    uint8_t explored;
    uint8_t sight;
    uint8_t explored_w;
    uint8_t sight_w;
    int16_t ridge_shade;
    uint32_t gen;
} smac_iso_tile_vtx;

typedef struct smac_iso_unit_facing {
    uint32_t unit_id;
    int16_t last_x;
    int16_t last_y;
    uint8_t facing;
    uint8_t used;
} smac_iso_unit_facing;

typedef struct smac_iso_assets {
    smac_iso_swatch biomes[SMAC_ISO_BIOME_COUNT];
    uint8_t has_biome[SMAC_ISO_BIOME_COUNT];
    uint8_t hd_biome_mask;
    uint32_t *land_swatches[8][4]; /* Opaque 56x56 RGBA8888 cells. */
    uint32_t *rocky_overlays[4];   /* Remaining atlases use 0 for transparency. */
    uint32_t *land_fungus[15];
    uint32_t *sea_fungus[15];
    uint32_t *forest_blobs[15];
    uint32_t *farm_blobs[15];
    uint32_t *river_masks[16];
    uint32_t *road_spokes[9];
    uint32_t *magtube_spokes[9];
    uint8_t has_terrain_atlases;
    smac_cvr models[SMAC_ISO_MODEL_COUNT];
    uint8_t has_model[SMAC_ISO_MODEL_COUNT];
    smac_cvr chassis_cvrs[SMAC_ISO_CHASSIS_CVR_COUNT];
    uint8_t has_chassis_cvr[SMAC_ISO_CHASSIS_CVR_COUNT];
    smac_cvr weapon_cvrs[SMAC_ISO_WEAPON_CVR_COUNT];
    uint8_t has_weapon_cvr[SMAC_ISO_WEAPON_CVR_COUNT];
    smac_cvr special_cvrs[SMAC_ISO_SPECIAL_CVR_COUNT];
    uint8_t has_special_cvr[SMAC_ISO_SPECIAL_CVR_COUNT];
    smac_voxel_cache voxel_cache;
    smac_voxel_cache ui_voxel_cache;
    uint8_t voxel_bake_budget;      /* 0 = unlimited; >0 caps misses baked per frame */
    uint8_t voxel_bakes_this_frame;
    uint8_t voxel_bake_deferred;
    smac_ttf font;
    uint8_t has_font;
    smac_ttf bold_font;
    uint8_t has_bold_font;
    smac_ttf title_font;
    uint8_t has_title_font;
    smac_iso_font_cache font_cache[3];
    smac_iso_sprite ter_sprites[SMAC_TER_COUNT];
    smac_iso_faction_art faction_art[8];
    smac_iso_sprite active_portrait_flc; /* Borrowed view owned by session leader_flc; NOT freed here. */
    uint8_t active_portrait_faction;     /* Faction slot (1..7) matching active_portrait_flc, or 0 for setup/none. */
    uint32_t faction_assets_gen;
    smac_iso_sprite console_bezel;
    uint32_t *console_scaled_rgba;
    uint32_t *console_surface_rgba;
    size_t console_surface_cap;
    unsigned console_surface_w, console_surface_h;
    int32_t console_surface_y;
    uint64_t console_surface_key;
    uint8_t console_surface_valid;
    uint8_t last_frame_has_water_anim, last_frame_has_mono_anim;
    uint8_t last_frame_has_unit_anim, last_frame_has_ui_anim, last_frame_cursor_visible;
    uint8_t *console_row_opaque;
    unsigned console_scaled_w, console_scaled_h;
    uint32_t console_assets_gen, console_scaled_gen;
    uint16_t console_opaque_y; /* First fully covered row, relative to bezel origin. */
    uint32_t *minimap_cache;
    size_t minimap_cap;
    unsigned minimap_w, minimap_h;
    uint64_t minimap_world_hash;
    uint8_t minimap_viewer, minimap_valid;
    smac_iso_sprite btn_turn_dim;
    smac_iso_sprite btn_turn_lit;
    smac_iso_sprite pillar_left;
    smac_iso_sprite pillar_right;
    smac_iso_sprite btn_globe[3];
    smac_iso_sprite btn_grid[3];
    smac_iso_sprite popup_chrome;
    smac_iso_sprite citizen_faces[3];
    smac_iso_sprite screen_frame;
    smac_iso_sprite workshop_bg;
    smac_iso_sprite socio_icons;
    smac_iso_sprite council_emblem;
    smac_iso_sprite report_icons;
    smac_iso_sprite holobook_bg;
    smac_iso_sprite hof_bg;
    smac_iso_sprite menu_slats[3];
    smac_iso_sprite title_bg;
    smac_iso_sprite pickfac_bg;
    int32_t *zrow_scratch;
    const int32_t *zrow_active;
    size_t zrow_cap;
    unsigned zrow_vw, zrow_vh;
    int32_t *tile_base_scratch;
    int32_t *tile_unit_scratch;
    size_t tile_cap;
    uint64_t entity_grid_hash;
    uint8_t entity_grid_viewer;
    uint32_t entity_grid_hide_unit;
    uint8_t entity_grid_valid;
    uint8_t scratch_enabled;
    uint8_t *sight_map;
    size_t sight_map_cap;
    uint64_t sight_world_hash;
    uint8_t sight_viewer;
    uint8_t sight_valid;
    uint8_t *sub_detect_map;
    size_t sub_detect_cap;
    uint64_t sub_detect_world_hash;
    uint8_t sub_detect_viewer;
    uint8_t sub_detect_valid;
    uint32_t *mini_fb;
    size_t mini_fb_cap;
    uint32_t *split_fb;
    size_t split_fb_cap;
    int32_t *fx_sites_x;
    int32_t *fx_sites_y;
    uint8_t *fx_sites_kind;
    size_t fx_sites_count, fx_sites_cap;
    uint64_t fx_world_hash;
    uint8_t fx_viewer;
    uint8_t fx_valid;
    uint32_t *terrain_fb;
    int32_t *terrain_zrow;
    size_t terrain_fb_cap;
    smac_iso_tile_vtx *tile_vtx_cache;
    size_t tile_vtx_cap;
    uint64_t terrain_world_hash;
    uint64_t vtx_world_hash;
    unsigned cache_vw, cache_vh, cache_map_vh, cache_render_vh;
    uint16_t cache_tw, cache_th, cache_elev;
    uint16_t vtx_elev, vtx_max_h;
    uint8_t cache_viewer, cache_hide_grid, cache_anim_phase;
    uint8_t cache_mono_active;
    uint8_t vtx_viewer;
    uint8_t cache_graphics_mode;
    uint8_t vtx_graphics_mode;
    smac_iso_unit_facing unit_facings[256];
    int32_t facing_axis_x;
    uint32_t *bloom_buf_a;
    uint32_t *bloom_buf_b;
    unsigned bloom_w, bloom_h;
    size_t bloom_cap;
    uint32_t terrain_assets_gen;
    uint32_t vtx_gen;
    uint32_t cache_assets_gen;
    int64_t cache_ox, cache_oy;
    uint8_t terrain_cache_valid;
    uint8_t vtx_cache_valid;
    uint8_t terrain_cache_disabled;
    const struct smac_vfs *vfs; /* Borrowed; NULL-safe for synthetic tests. */
    smac_iso_thumb_entry thumbs[SMAC_ISO_THUMB_SLOTS];
    uint64_t thumb_tick;
} smac_iso_assets;

typedef struct smac_iso_camera {
    int32_t center_x;
    int32_t center_y;
    int32_t pan_px_x;
    int32_t pan_px_y;
    uint16_t tile_w;
    uint16_t tile_h;
    uint16_t elev_px;
    uint8_t hide_grid; /* 0 draws tile grid outlines, 1 suppresses them. */
    uint16_t view_h; /* 0 = full vh; otherwise center vertically in [0, view_h). */
    uint32_t anim_tick; /* Presentation only; never touches simulation RNG. */
    uint8_t show_yields;    /* 1 draws PRACX-style N/M/E tile yield badges on map. */
    uint8_t colony_preview; /* 1 highlights 21-tile base work radius on hover/colony pod. */
    uint8_t zoom_step;      /* 0..4 zoom preset index (default 2 = 80x40). */
    uint8_t anim_enabled;   /* Presentation shimmer toggle; zero RNG impact. */
    uint32_t hide_unit_id;
    uint16_t clip_h;         /* 0 = full vh. */
    uint16_t voxel_tile_w;   /* 0 = use tile_w. */
    int32_t hover_x, hover_y;
    uint8_t hover_valid;
    uint8_t graphics_mode; /* 0 = Classic, 1 = Enhanced, 2 = Ultra */
} smac_iso_camera;

void smac_iso_assets_init(smac_iso_assets *a);
void smac_iso_assets_free(smac_iso_assets *a);
int smac_iso_assets_load_ter_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                 size_t len);
int smac_iso_assets_load_faction_pcx(smac_iso_assets *a, uint8_t faction_id,
                                     const uint8_t *pcx, size_t len);
int smac_iso_assets_load_console_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                     size_t len);
int smac_iso_assets_load_interface_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                       size_t len);
int smac_iso_assets_load_newicons_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                      size_t len);
int smac_iso_assets_load_console_extras_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                            size_t len);
int smac_iso_assets_load_menu_pcx(smac_iso_assets *a, const uint8_t *pcx,
                                  size_t len);
int smac_iso_assets_load_sprite_pcx(smac_iso_sprite *out, const uint8_t *pcx, size_t len,
                                    uint16_t sx, uint16_t sy, uint16_t sw, uint16_t sh,
                                    int mask_cyan, int mask_magenta);
/* Use one VFS snapshot per cache. The sprite is borrowed until eviction or cleanup. */
const smac_iso_sprite *smac_iso_assets_get_thumb_pcx(smac_iso_assets *a,
                                                   const struct smac_vfs *vfs,
                                                   const char *rel_path);
void smac_iso_draw_tile_preview(const smac_world *w, smac_iso_assets *assets,
                                int32_t tx, int32_t ty, uint8_t viewer_faction,
                                uint32_t *fb, unsigned vw, unsigned vh,
                                int32_t cx, int32_t cy, int32_t hw, int32_t hh);
void smac_iso_assets_free_extra(smac_iso_assets *a);
int smac_iso_assets_load_terrain_pcx(smac_iso_assets *a, const uint8_t *data,
                                     size_t len);
int smac_iso_assets_load_model_cvr(smac_iso_assets *a, unsigned slot,
                                   const uint8_t *data, size_t len);
/* kind: 0 = chassis, 1 = weapon, 2 = special */
int smac_iso_assets_load_extra_cvr(smac_iso_assets *a, unsigned kind, unsigned idx,
                                   const uint8_t *data, size_t len);
const smac_voxel_sprite *smac_iso_resolve_proto_voxel(
    const smac_world *w, smac_iso_assets *a, smac_voxel_cache *cache,
    const smac_sim_proto *p, uint8_t faction_id, uint32_t frame_idx,
    uint8_t facing_octant, uint32_t faction_rgb, uint16_t uw, uint16_t uh,
    int allow_bake);
int smac_iso_assets_load_font_ttf(smac_iso_assets *a, const uint8_t *data,
                                  size_t len, uint16_t pixel_size);
int smac_iso_assets_load_bold_font_ttf(smac_iso_assets *a, const uint8_t *data,
                                       size_t len, uint16_t pixel_size);
int smac_iso_assets_load_title_font_ttf(smac_iso_assets *a, const uint8_t *data,
                                        size_t len, uint16_t pixel_size);

/* Returns the faction color as 0x00RRGGBB. */
uint32_t smac_iso_faction_color(uint8_t faction_id);
uint32_t smac_iso_faction_color_ex(const smac_iso_assets *a, uint8_t faction_id,
                                   int role);
int smac_iso_tile_to_screen(const smac_world *w, const smac_iso_camera *cam,
                            uint8_t viewer_faction, int32_t tx, int32_t ty,
                            unsigned vw, unsigned vh, int32_t *out_sx,
                            int32_t *out_sy);
int smac_iso_pick_tile(const smac_world *w, const smac_iso_camera *cam,
                       uint8_t viewer_faction, unsigned vw, unsigned vh,
                       int32_t px, int32_t py, int32_t *out_tx,
                       int32_t *out_ty);
void smac_iso_prewarm(const smac_world *w, smac_iso_assets *assets,
                      const smac_iso_camera *cam, uint8_t viewer_faction, unsigned vw, unsigned vh);
int smac_iso_prebake_idle_unit(const smac_world *w, smac_iso_assets *assets,
                               const smac_iso_camera *cam, uint8_t viewer_faction, unsigned vw, unsigned vh);
void smac_iso_prewarm_fonts(smac_iso_assets *assets);
uint64_t smac_iso_world_terrain_hash(const smac_world *w, uint8_t viewer_faction);
const uint8_t *smac_iso_get_sight_map(const smac_world *w, smac_iso_assets *assets,
                                      uint8_t viewer_faction);
/* Renders the isometric world from viewer_faction's perspective (0 = full observer).
 * Unexplored tiles render as flat shroud (zero elevation); explored tiles outside active sight render dimmed static natural terrain only
 * (suppressing live units, bases, mutable improvements, and rival borders; L2 terrain is static, per-faction terraforming snapshots arrive in L3). */
int smac_iso_render_world(const smac_world *w, smac_iso_assets *assets,
                          const smac_iso_camera *cam, uint8_t viewer_faction,
                          int32_t cursor_x, int32_t cursor_y, uint32_t *fb,
                          unsigned vw, unsigned vh);
void smac_iso_draw_unit_at(const smac_world *w, smac_iso_assets *assets,
                           const smac_iso_camera *cam, const smac_sim_unit *u,
                           uint32_t *fb, unsigned vw, unsigned vh,
                           int32_t sx, int32_t sy, int32_t clip_max_y,
                           int32_t depth_row);

void smac_iso_draw_rect(uint32_t *fb, unsigned vw, unsigned vh, int32_t x,
                        int32_t y, int32_t w, int32_t h, uint32_t rgba);
void smac_iso_blit_sprite(uint32_t *fb, unsigned vw, unsigned vh,
                          const smac_iso_sprite *sp, int32_t dx, int32_t dy,
                          uint32_t dst_w, uint32_t dst_h);
int smac_iso_ensure_console_cache(smac_iso_assets *a, unsigned dst_w, unsigned dst_h,
                                   int32_t by, uint16_t *out_opaque_y);
void smac_iso_blit_console_bezel(smac_iso_assets *a, uint32_t *fb, unsigned vw, unsigned vh,
                                 int32_t dy, uint32_t dst_w, uint32_t dst_h);
void smac_iso_draw_text(smac_iso_assets *assets, uint32_t *fb, unsigned vw,
                        unsigned vh, int32_t x, int32_t y, const char *text,
                        uint32_t rgba);
int32_t smac_iso_measure_text(smac_iso_assets *assets, const char *text);
void smac_iso_draw_text_ex(smac_iso_assets *assets, int font_role, uint32_t *fb,
                           unsigned vw, unsigned vh, int32_t x, int32_t y,
                           const char *text, uint32_t rgba);
int32_t smac_iso_measure_text_ex(smac_iso_assets *assets, int font_role, const char *text);
int32_t smac_iso_font_line_height(const smac_iso_assets *assets, int font_role);

void smac_iso_set_unit_facing(smac_iso_assets *a, uint32_t unit_id,
                              int32_t from_x, int32_t from_y, int32_t to_x, int32_t to_y);
uint8_t smac_iso_get_unit_facing(smac_iso_assets *a, const smac_sim_unit *u);
int smac_iso_assets_load_hd_pack(smac_iso_assets *a, const char *dir);
const smac_voxel_sprite *smac_iso_resolve_proto_voxel_ex(
    const smac_world *w, smac_iso_assets *a, smac_voxel_cache *cache,
    const smac_sim_proto *p, uint8_t faction_id, uint32_t frame_index,
    uint8_t facing_octant, uint32_t color, uint16_t sprite_w, uint16_t sprite_h,
    int allow_bake, uint8_t quality);

#endif
