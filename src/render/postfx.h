#ifndef SMAC_RENDER_POSTFX_H
#define SMAC_RENDER_POSTFX_H

#include "render/iso.h"
#include "sim/world.h"

#include <stdint.h>

void smac_postfx_apply_map(uint32_t *fb, unsigned vw, unsigned vh, unsigned map_h,
                          smac_iso_assets *assets, const smac_world *w,
                          const smac_iso_camera *cam, uint8_t viewer_faction,
                          uint32_t anim_tick, uint8_t graphics_mode);

#endif
