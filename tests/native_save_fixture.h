/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_TEST_NATIVE_SAVE_FIXTURE_H
#define SMAC_TEST_NATIVE_SAVE_FIXTURE_H

#include "sim/internal.h"

#include <string.h>

enum {
    NATIVE_FACTION_BYTES_V11 = 144 + SMAC_RULES_MAX_ID + 2 * SMAC_RULES_MAX_NAME,
    NATIVE_FACTION_BYTES_V12 = NATIVE_FACTION_BYTES_V11 + 4,
    NATIVE_BASE_BYTES_V11 = 79 + SMAC_SIM_MAX_BASE_SPECS + SMAC_SIM_NAME_BYTES
};

/* Preserve the v11 tail. Callers set the target version and rewrite the checksum. */
static inline size_t strip_v12_native_fields(uint8_t *buf, size_t len, const smac_world *w)
{
    size_t dst = 105 + 40 * w->landmark_count + 13 * w->tile_count;
    size_t src = dst;
    for (size_t i = 0; i < SMAC_SIM_MAX_FACTIONS; ++i) {
        memmove(buf + dst, buf + src, NATIVE_FACTION_BYTES_V11);
        dst += NATIVE_FACTION_BYTES_V11;
        src += NATIVE_FACTION_BYTES_V12;
    }

    size_t unit_proto_bytes = 56 * w->proto_count + 32 * w->unit_count;
    memmove(buf + dst, buf + src, unit_proto_bytes);
    dst += unit_proto_bytes;
    src += unit_proto_bytes;

    for (size_t i = 0; i < w->base_count; ++i) {
        memmove(buf + dst, buf + src, NATIVE_BASE_BYTES_V11);
        /* Flags precede the two 4-byte economy fields and the probe riot byte. */
        uint8_t *flags = buf + dst + NATIVE_BASE_BYTES_V11 - 10;
        *flags &= (uint8_t)~(SMAC_BASE_FLAG_SOLD_FAC | SMAC_BASE_FLAG_OBJECTIVE);
        if (w->bases[i].state_flags & SMAC_BASE_FLAG_OBJECTIVE)
            *flags |= SMAC_BASE_FLAG_OBJECTIVE_LEGACY;
        dst += NATIVE_BASE_BYTES_V11;
        src += NATIVE_BASE_BYTES_V11 + 1;
    }

    memmove(buf + dst, buf + src, len - src);
    return dst + (len - src);
}

#endif
