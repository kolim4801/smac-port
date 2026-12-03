/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fmt/ttf.h"
#include "fmt/ft_dl.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

enum {
    SMAC_TTF_MAX_GLYPH_POINTS = 4096u,
    SMAC_TTF_MAX_GLYPH_CONTOURS = 256u,
    SMAC_TTF_MAX_COMPOSITE_COMPONENTS = 64u,
    SMAC_TTF_MAX_COMPOSITE_DEPTH = 16u,
    SMAC_TTF_MAX_UVS_SELECTORS = 1024u,
    SMAC_TTF_MAX_UVS_ENTRIES = 65536u,
    SMAC_TTF_MAX_CMAP2_ENTRIES = 65536u,
    SMAC_TTF_MAX_CMAP2_TOTAL = 262144u
};

typedef struct {
    uint16_t upem;
    uint16_t num_glyphs;
    uint16_t win_asc;
    uint16_t win_desc;
    int32_t hhea_asc;
    int32_t hhea_desc;
    int has_os2;
    uint32_t vdmx_offset;
    uint32_t cmap_offset;
} sfnt_info;

typedef struct {
    uint32_t tag;
    uint32_t offset;
    uint32_t length;
} sfnt_table;

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(((uint32_t)p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static uint32_t be24(const uint8_t *p)
{
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

static int32_t be_s16(const uint8_t *p)
{
    uint16_t value = be16(p);
    return value <= INT16_MAX ? value : (int32_t)value - 65536;
}

#define TAG(a, b, c, d)                                                     \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) |                         \
     ((uint32_t)(c) << 8) | (uint32_t)(d))

static sfnt_table find_table(const sfnt_table *tables, size_t count, uint32_t tag)
{
    for (size_t i = 0; i < count; ++i) {
        if (tables[i].tag == tag)
            return tables[i];
    }
    return (sfnt_table){0};
}

typedef struct {
    uint32_t start, end, points, contours, components;
    uint8_t state, depth;
} glyf_meta;

typedef struct {
    uint16_t gid;
    uint32_t pos, points, contours, components;
    uint8_t max_child_depth, done_children;
} comp_frame;

static int composite_step(uint16_t flags, uint32_t remain, uint32_t *out_step)
{
    uint16_t scale = flags & (0x0008u | 0x0040u | 0x0080u);
    if ((scale & (scale - 1u)) ||
        (flags & (0x0800u | 0x1000u)) == (0x0800u | 0x1000u))
        return 0;
    uint32_t step = (flags & 0x0001u) ? 4u : 2u;
    if (flags & 0x0008u)
        step += 2u;
    else if (flags & 0x0040u)
        step += 4u;
    else if (flags & 0x0080u)
        step += 8u;
    if (step > remain)
        return 0;
    *out_step = step;
    return 1;
}

static int validate_simple_glyph(const uint8_t *glyph, uint32_t len,
                                 uint32_t contours, glyf_meta *meta)
{
    if (contours == 0u) {
        if (len == 10u || (len >= 12u && 12u + be16(glyph + 10u) <= len)) {
            meta->state = 2u;
            return 1;
        }
        return 0;
    }
    if (contours > SMAC_TTF_MAX_GLYPH_CONTOURS)
        return 0;
    uint32_t instr_offset = 10u + contours * 2u;
    if (instr_offset + 2u > len)
        return 0;
    uint32_t last_ep = 0;
    for (uint32_t k = 0; k < contours; ++k) {
        uint32_t ep = be16(glyph + 10u + k * 2u);
        if (k > 0u && ep <= last_ep)
            return 0;
        last_ep = ep;
    }
    uint32_t points = last_ep + 1u;
    uint32_t instr_len = be16(glyph + instr_offset);
    if (points > SMAC_TTF_MAX_GLYPH_POINTS ||
        instr_offset + 2u + instr_len > len)
        return 0;
    uint32_t pos = instr_offset + 2u + instr_len;
    uint32_t coord_bytes = 0;
    uint32_t decoded = 0;
    while (decoded < points) {
        if (pos >= len)
            return 0;
        uint8_t flag = glyph[pos++];
        uint32_t count = 1u;
        if (flag & 0x08u) {
            if (pos >= len)
                return 0;
            count += glyph[pos++];
        }
        if (count > points - decoded)
            return 0;
        uint32_t xb = (flag & 0x02u) ? 1u : ((flag & 0x10u) ? 0u : 2u);
        uint32_t yb = (flag & 0x04u) ? 1u : ((flag & 0x20u) ? 0u : 2u);
        coord_bytes += count * (xb + yb);
        decoded += count;
    }
    if (coord_bytes > len - pos)
        return 0;
    meta->points = points;
    meta->contours = contours;
    meta->state = 2u;
    return 1;
}

static int validate_composite_records(const uint8_t *glyf, uint32_t start,
                                       uint32_t end, uint16_t num_glyphs)
{
    uint32_t pos = start + 10u;
    uint32_t direct = 0;
    int has_instr = 0;
    uint16_t flags;
    do {
        if (end - pos < 4u)
            return 0;
        flags = be16(glyf + pos);
        uint16_t child = be16(glyf + pos + 2u);
        uint32_t step;
        if (child >= num_glyphs ||
            !composite_step(flags, end - pos - 4u, &step) ||
            ++direct > SMAC_TTF_MAX_COMPOSITE_COMPONENTS)
            return 0;
        pos += 4u + step;
        has_instr |= (flags & 0x0100u) != 0;
    } while (flags & 0x0020u);
    return !has_instr ||
           (end - pos >= 2u && be16(glyf + pos) <= end - pos - 2u);
}

static int accumulate_component(comp_frame *frame, const glyf_meta *child)
{
    uint8_t depth = (uint8_t)(child->depth + 1u);
    if (depth > SMAC_TTF_MAX_COMPOSITE_DEPTH)
        return 0;
    frame->points += child->points;
    frame->contours += child->contours;
    frame->components += 1u + child->components;
    if (depth > frame->max_child_depth)
        frame->max_child_depth = depth;
    return frame->points <= SMAC_TTF_MAX_GLYPH_POINTS &&
           frame->contours <= SMAC_TTF_MAX_GLYPH_CONTOURS &&
           frame->components <= SMAC_TTF_MAX_COMPOSITE_COMPONENTS;
}

static int resolve_composite(const uint8_t *glyf, glyf_meta *meta, uint16_t root)
{
    comp_frame stack[SMAC_TTF_MAX_COMPOSITE_DEPTH];
    stack[0] = (comp_frame){.gid = root, .pos = meta[root].start + 10u};
    size_t sp = 1;
    meta[root].state = 1u;
    while (sp > 0) {
        comp_frame *frame = &stack[sp - 1];
        glyf_meta *glyph = &meta[frame->gid];
        if (!frame->done_children) {
            uint16_t flags = be16(glyf + frame->pos);
            uint16_t child = be16(glyf + frame->pos + 2u);
            if (meta[child].state == 1u)
                return 0;
            if (meta[child].state == 0u) {
                if (sp >= SMAC_TTF_MAX_COMPOSITE_DEPTH)
                    return 0;
                meta[child].state = 1u;
                stack[sp++] = (comp_frame){.gid = child,
                                          .pos = meta[child].start + 10u};
                continue;
            }
            uint32_t step;
            if (!composite_step(flags, glyph->end - frame->pos - 4u, &step))
                return 0;
            if (!(flags & 0x0002u)) {
                uint32_t parent_pt = (flags & 0x0001u)
                    ? be16(glyf + frame->pos + 4u) : glyf[frame->pos + 4u];
                uint32_t child_pt = (flags & 0x0001u)
                    ? be16(glyf + frame->pos + 6u) : glyf[frame->pos + 5u];
                if (parent_pt >= frame->points || child_pt >= meta[child].points)
                    return 0;
            }
            if (!accumulate_component(frame, &meta[child]))
                return 0;
            frame->pos += 4u + step;
            frame->done_children = !(flags & 0x0020u);
        }
        if (frame->done_children) {
            glyph->points = frame->points;
            glyph->contours = frame->contours;
            glyph->components = frame->components;
            glyph->depth = frame->max_child_depth;
            glyph->state = 2u;
            --sp;
        }
    }
    return 1;
}

static int validate_loca_and_glyf(const uint8_t *loca, uint16_t loca_format,
                                  const uint8_t *glyf, uint32_t glyf_len,
                                  uint16_t num_glyphs)
{
    glyf_meta *meta = calloc(num_glyphs, sizeof *meta);
    if (!meta)
        return SMAC_TTF_ERR_NOMEM;
    int status = SMAC_TTF_ERR_INVALID;
    uint32_t prev_off = 0;
    for (uint32_t i = 0; i <= num_glyphs; ++i) {
        uint32_t off = loca_format == 0 ? (uint32_t)be16(loca + i * 2u) * 2u
                                        : be32(loca + i * 4u);
        if (off > glyf_len || (i > 0u && off < prev_off))
            goto cleanup;
        if (i > 0u) {
            glyf_meta *glyph = &meta[i - 1u];
            uint32_t len = off - prev_off;
            if (len == 0u) {
                glyph->state = 2u;
            } else {
                if (len < 10u)
                    goto cleanup;
                int32_t contours = be_s16(glyf + prev_off);
                if (contours >= 0) {
                    if (!validate_simple_glyph(glyf + prev_off, len,
                                               (uint32_t)contours, glyph))
                        goto cleanup;
                } else {
                    /* TrueType and FreeType treat any negative numberOfContours as composite. */
                    if (!validate_composite_records(glyf, prev_off, off, num_glyphs))
                        goto cleanup;
                    glyph->start = prev_off;
                    glyph->end = off;
                }
            }
        }
        prev_off = off;
    }

    for (uint32_t root = 0; root < num_glyphs; ++root) {
        if (meta[root].state == 0u && !resolve_composite(glyf, meta, (uint16_t)root))
            goto cleanup;
    }
    status = SMAC_TTF_OK;

cleanup:
    free(meta);
    return status;
}

static int validate_cmap_format4(const uint8_t *sub, uint32_t rem, uint16_t num_glyphs,
                                 int reject_surrogates)
{
    if (rem < 16u)
        return 0;
    uint32_t sl = be16(sub + 2);
    uint32_t sx2 = be16(sub + 6);
    if (sl < 16u || sl > rem || sx2 < 2u || (sx2 & 1u) != 0u ||
        16u + sx2 * 4u > sl)
        return 0;
    uint32_t segs = sx2 / 2u;
    uint32_t prev_end = 0;
    for (uint32_t s = 0; s < segs; ++s) {
        uint32_t ec = be16(sub + 14u + s * 2u);
        uint32_t sc = be16(sub + 16u + sx2 + s * 2u);
        uint32_t ro = be16(sub + 16u + sx2 * 3u + s * 2u);
        if (sc > ec || (s > 0u && sc <= prev_end))
            return 0;
        prev_end = ec;
        uint16_t delta = be16(sub + 16u + sx2 * 2u + s * 2u);
        int legacy_sentinel = s + 1u == segs && sc == 0xffffu && ec == 0xffffu &&
                              ro == 0xffffu && (uint16_t)(sc + delta) == 0u;
        if (!legacy_sentinel) {
            if (ro == 0u) {
                if ((uint32_t)(uint16_t)(sc + delta) + (ec - sc) >= num_glyphs)
                    return 0;
                if (reject_surrogates && ec >= 0xd800u && sc <= 0xdfffu) {
                    uint32_t lo = sc > 0xd800u ? sc : 0xd800u;
                    uint32_t hi = ec < 0xdfffu ? ec : 0xdfffu;
                    if (lo != hi || (uint16_t)(lo + delta) != 0u)
                        return 0;
                }
            } else {
                uint32_t base = 16u + sx2 * 3u + s * 2u + ro;
                if ((ro & 1u) != 0u || base < 16u + sx2 * 4u ||
                    base > sl || (ec - sc + 1u) * 2u > sl - base)
                    return 0;
                for (uint32_t m = 0; m <= ec - sc; ++m) {
                    uint16_t raw = be16(sub + base + m * 2u);
                    uint16_t gid = raw ? (uint16_t)(raw + delta) : 0u;
                    if (gid >= num_glyphs ||
                        (reject_surrogates && gid != 0u &&
                         sc + m >= 0xd800u && sc + m <= 0xdfffu))
                        return 0;
                }
            }
        }
    }
    return prev_end == 0xffffu;
}

static int is_unicode_var_selector(uint32_t vs)
{
    return (vs >= 0x180bu && vs <= 0x180du) || vs == 0x180fu ||
           (vs >= 0xfe00u && vs <= 0xfe0fu) ||
           (vs >= 0xe0100u && vs <= 0xe01efu);
}

static int validate_cmap_format14(const uint8_t *sub, uint32_t rem, uint16_t num_glyphs)
{
    if (rem < 10u)
        return 0;
    uint32_t sl = be32(sub + 2);
    uint32_t nv = be32(sub + 6);
    if (sl < 10u || sl > rem || nv > (sl - 10u) / 11u ||
        nv > SMAC_TTF_MAX_UVS_SELECTORS)
        return 0;
    uint32_t hdr_end = 10u + nv * 11u;
    uint32_t prev_vs = 0;
    uint32_t total_entries = 0;
    for (uint32_t i = 0; i < nv; ++i) {
        const uint8_t *rec = sub + 10u + i * 11u;
        uint32_t vs = be24(rec);
        if (!is_unicode_var_selector(vs) || (i > 0u && vs <= prev_vs))
            return 0;
        prev_vs = vs;
        uint32_t def_off = be32(sub + 10u + i * 11u + 3u);
        uint32_t ndef_off = be32(sub + 10u + i * 11u + 7u);
        uint32_t def_nr = 0, ndef_nm = 0;
        if (def_off != 0u) {
            if (def_off < hdr_end || def_off > sl || sl - def_off < 4u)
                return 0;
            uint32_t nr = be32(sub + def_off);
            if (nr > (sl - def_off - 4u) / 4u ||
                nr > SMAC_TTF_MAX_UVS_ENTRIES - total_entries)
                return 0;
            total_entries += nr;
            def_nr = nr;
            uint32_t prev_end_uv = 0;
            for (uint32_t r = 0; r < nr; ++r) {
                const uint8_t *ent = sub + def_off + 4u + r * 4u;
                uint32_t suv = be24(ent);
                uint32_t euv = suv + ent[3];
                if (euv > 0x10ffffu || (euv >= 0xd800u && suv <= 0xdfffu) ||
                    (r > 0u && suv <= prev_end_uv))
                    return 0;
                prev_end_uv = euv;
            }
        }
        if (ndef_off != 0u) {
            if (ndef_off < hdr_end || ndef_off > sl || sl - ndef_off < 4u)
                return 0;
            uint32_t nm = be32(sub + ndef_off);
            if (nm > (sl - ndef_off - 4u) / 5u ||
                nm > SMAC_TTF_MAX_UVS_ENTRIES - total_entries)
                return 0;
            total_entries += nm;
            ndef_nm = nm;
            uint32_t prev_uv = 0;
            for (uint32_t m = 0; m < nm; ++m) {
                const uint8_t *ent = sub + ndef_off + 4u + m * 5u;
                uint32_t uv = be24(ent);
                uint16_t gid = be16(ent + 3u);
                if (uv > 0x10ffffu || (uv >= 0xd800u && uv <= 0xdfffu) ||
                    gid >= num_glyphs || (m > 0u && uv <= prev_uv))
                    return 0;
                prev_uv = uv;
            }
        }
        if (def_off != 0u && ndef_off != 0u) {
            uint32_t r = 0, m = 0;
            while (r < def_nr && m < ndef_nm) {
                const uint8_t *re = sub + def_off + 4u + r * 4u;
                uint32_t suv = be24(re);
                uint32_t euv = suv + re[3];
                uint32_t muv = be24(sub + ndef_off + 4u + m * 5u);
                if (muv < suv)
                    ++m;
                else if (muv > euv)
                    ++r;
                else
                    return 0;
            }
        }
    }
    return 1;
}

static int validate_cmap_groups(const uint8_t *groups, uint32_t count,
                                uint32_t max_code, uint16_t num_glyphs,
                                int per_char_glyph, int reject_surrogates)
{
    uint32_t prev_end = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t sc = be32(groups + i * 12u);
        uint32_t ec = be32(groups + i * 12u + 4u);
        uint32_t gid = be32(groups + i * 12u + 8u);
        if (sc > ec || ec > max_code || (i > 0u && sc <= prev_end) ||
            (reject_surrogates && ec >= 0xd800u && sc <= 0xdfffu) ||
            gid >= num_glyphs ||
            (per_char_glyph && ec - sc >= (uint32_t)num_glyphs - gid))
            return 0;
        prev_end = ec;
    }
    return 1;
}

static int validate_cmap_format8(const uint8_t *sub, uint32_t rem,
                                 uint16_t num_glyphs, int reject_surrogates)
{
    if (rem < 8208u)
        return 0;
    uint32_t sl = be32(sub + 4);
    uint32_t ng = be32(sub + 8204);
    if (sl < 8208u || sl > rem || ng > (sl - 8208u) / 12u ||
        !validate_cmap_groups(sub + 8208u, ng, UINT32_MAX, num_glyphs, 1,
                              reject_surrogates))
        return 0;
    const uint8_t *is32 = sub + 12u;
    for (uint32_t i = 0; i < ng; ++i) {
        uint32_t sc = be32(sub + 8208u + i * 12u);
        uint32_t ec = be32(sub + 8208u + i * 12u + 4u);
        if (sc <= 0xffffu) {
            if (ec > 0xffffu)
                return 0;
            for (uint32_t ch = sc; ch <= ec; ++ch) {
                if (is32[ch >> 3] & (0x80u >> (ch & 7u)))
                    return 0;
            }
        } else {
            uint32_t hi0 = sc >> 16;
            uint32_t hi1 = ec >> 16;
            if (reject_surrogates &&
                (hi0 != hi1 || hi0 < 0xd800u || hi0 > 0xdbffu ||
                 (sc & 0xffffu) < 0xdc00u || (ec & 0xffffu) > 0xdfffu))
                return 0;
            for (uint32_t hi = hi0; hi <= hi1; ++hi) {
                if (!(is32[hi >> 3] & (0x80u >> (hi & 7u))))
                    return 0;
            }
        }
    }
    return 1;
}

static int validate_cmap_subtable(const uint8_t *sub, uint32_t rem, uint16_t num_glyphs,
                                   uint32_t *cmap2_total, int reject_surrogates)
{
    uint16_t fmt = be16(sub);
    if (fmt == 0u) {
        if (rem < 262u || be16(sub + 2) < 262u || be16(sub + 2) > rem)
            return 0;
        for (uint32_t k = 0; k < 256u; ++k) {
            if (sub[6u + k] >= num_glyphs)
                return 0;
        }
        return 1;
    }
    if (fmt == 2u) {
        if (rem < 6u)
            return 0;
        uint32_t sl = be16(sub + 2);
        if (sl < 526u || sl > rem)
            return 0;
        uint32_t max_k = 0;
        for (uint32_t i = 0; i < 256u; ++i) {
            uint32_t k = be16(sub + 6u + i * 2u);
            if ((k & 7u) != 0u || 518u + k + 8u > sl)
                return 0;
            if (k > max_k)
                max_k = k;
        }
        uint32_t glyph_array_start = 518u + max_k + 8u;
        uint32_t sub_entries = 0;
        for (uint32_t off = 518u; off < glyph_array_start; off += 8u) {
            uint32_t fc = be16(sub + off);
            uint32_t ec = be16(sub + off + 2u);
            uint16_t id_delta = be16(sub + off + 4u);
            uint32_t ro = be16(sub + off + 6u);
            if (fc + ec > 256u)
                return 0;
            if (ec > 0u && ro != 0u) {
                uint32_t base = off + 6u + ro;
                if ((ro & 1u) != 0u || base < glyph_array_start || base > sl ||
                    ec * 2u > sl - base)
                    return 0;
                if (ec > SMAC_TTF_MAX_CMAP2_ENTRIES - sub_entries ||
                    ec > SMAC_TTF_MAX_CMAP2_TOTAL - *cmap2_total)
                    return 0;
                sub_entries += ec;
                *cmap2_total += ec;
                for (uint32_t m = 0; m < ec; ++m) {
                    uint16_t raw = be16(sub + base + m * 2u);
                    uint16_t gid = raw ? (uint16_t)(raw + id_delta) : 0u;
                    if (gid >= num_glyphs)
                        return 0;
                }
            }
        }
        return 1;
    }
    if (fmt == 4u)
        return validate_cmap_format4(sub, rem, num_glyphs, reject_surrogates);
    if (fmt == 6u) {
        if (rem < 10u)
            return 0;
        uint32_t sl = be16(sub + 2);
        uint32_t fc = be16(sub + 6);
        uint32_t ec = be16(sub + 8);
        if (sl < 10u || sl > rem || 10u + ec * 2u > sl || fc + ec > 0x10000u)
            return 0;
        for (uint32_t k = 0; k < ec; ++k) {
            uint16_t gid = be16(sub + 10u + k * 2u);
            if (gid >= num_glyphs ||
                (reject_surrogates && gid != 0u &&
                 fc + k >= 0xd800u && fc + k <= 0xdfffu))
                return 0;
        }
        return 1;
    }
    if (fmt == 8u)
        return validate_cmap_format8(sub, rem, num_glyphs, reject_surrogates);
    if (fmt == 10u) {
        if (rem < 20u)
            return 0;
        uint32_t sl = be32(sub + 4);
        uint32_t sc = be32(sub + 12);
        uint32_t nc = be32(sub + 16);
        if (sl < 20u || sl > rem || nc > (sl - 20u) / 2u ||
            sc > 0x10ffffu || nc > 0x110000u - sc)
            return 0;
        for (uint32_t k = 0; k < nc; ++k) {
            uint16_t gid = be16(sub + 20u + k * 2u);
            if (gid >= num_glyphs ||
                (gid != 0u && sc + k >= 0xd800u && sc + k <= 0xdfffu))
                return 0;
        }
        return 1;
    }
    if (fmt == 12u || fmt == 13u) {
        if (rem < 16u)
            return 0;
        uint32_t sl = be32(sub + 4);
        uint32_t ng = be32(sub + 12);
        return sl >= 16u && sl <= rem && ng <= (sl - 16u) / 12u &&
               validate_cmap_groups(sub + 16u, ng, 0x10ffffu, num_glyphs, fmt == 12u, 1);
    }
    if (fmt == 14u)
        return validate_cmap_format14(sub, rem, num_glyphs);
    return 0;
}

static int cmap_subtable_len(const uint8_t *sub, uint32_t rem, uint32_t *out_len)
{
    uint16_t fmt = be16(sub);
    uint32_t min_len = 0;
    uint32_t sl = 0;
    if (fmt == 0u)
        min_len = 262u;
    else if (fmt == 2u)
        min_len = 526u;
    else if (fmt == 4u)
        min_len = 16u;
    else if (fmt == 6u)
        min_len = 10u;
    else if (fmt == 8u)
        min_len = 8208u;
    else if (fmt == 10u)
        min_len = 20u;
    else if (fmt == 12u || fmt == 13u)
        min_len = 16u;
    else if (fmt == 14u)
        min_len = 10u;
    else
        return 0;
    if (rem < min_len)
        return 0;
    if (fmt <= 6u)
        sl = be16(sub + 2);
    else if (fmt == 14u)
        sl = be32(sub + 2);
    else
        sl = be32(sub + 4);
    if (sl < min_len || sl > rem)
        return 0;
    *out_len = sl;
    return 1;
}

static int validate_cmap_table(const uint8_t *cmap, uint32_t cmap_len,
                               uint16_t num_glyphs)
{
    if (cmap_len < 4u || be16(cmap) != 0u)
        return 0;
    uint32_t num_tables = be16(cmap + 2);
    if (num_tables < 1u || num_tables > 64u || 4u + num_tables * 8u > cmap_len)
        return 0;
    struct { uint32_t start, end; int checked_unicode; } seen[64];
    size_t seen_count = 0;
    int has_unicode = 0;
    uint32_t cmap2_total = 0;
    for (uint32_t i = 0; i < num_tables; ++i) {
        uint16_t pid = be16(cmap + 4u + i * 8u);
        uint16_t eid = be16(cmap + 6u + i * 8u);
        for (uint32_t k = 0; k < i; ++k) {
            if (be16(cmap + 4u + k * 8u) == pid && be16(cmap + 6u + k * 8u) == eid)
                return 0;
        }
        int is_unicode = (pid == 0u && (eid <= 4u || eid == 6u)) ||
                         (pid == 3u && (eid == 1u || eid == 10u));
        uint32_t off = be32(cmap + 8u + i * 8u);
        if (off < 4u + num_tables * 8u || off >= cmap_len || cmap_len - off < 4u)
            return 0;
        size_t j = 0;
        while (j < seen_count && off != seen[j].start)
            ++j;
        if (j == seen_count) {
            uint32_t sub_len = 0;
            if (!cmap_subtable_len(cmap + off, cmap_len - off, &sub_len))
                return 0;
            for (size_t k = 0; k < seen_count; ++k) {
                if (seen[k].start < off + sub_len && off < seen[k].end)
                    return 0;
            }
            if (!validate_cmap_subtable(cmap + off, sub_len, num_glyphs, &cmap2_total,
                                        is_unicode))
                return 0;
            seen[seen_count].start = off;
            seen[seen_count].end = off + sub_len;
            seen[seen_count].checked_unicode = is_unicode;
            ++seen_count;
        } else if (is_unicode && !seen[j].checked_unicode) {
            uint16_t alias_fmt = be16(cmap + off);
            if (alias_fmt != 0u && alias_fmt != 2u && alias_fmt != 14u &&
                !validate_cmap_subtable(cmap + off, seen[j].end - seen[j].start,
                                        num_glyphs, &cmap2_total, 1))
                return 0;
            seen[j].checked_unicode = 1;
        }
        uint16_t fmt = be16(cmap + off);
        if ((pid == 0u && eid == 5u) != (fmt == 14u))
            return 0;
        if (is_unicode && fmt == 2u)
            return 0;
        if (is_unicode)
            has_unicode = 1;
    }
    return has_unicode;
}

static int32_t scale_metric(int32_t value, uint16_t px, uint16_t upem)
{
    int32_t scaled = value * px;
    return (scaled + (scaled < 0 ? -(int32_t)(upem / 2) : upem / 2)) / upem;
}

static int store_metrics(smac_ttf *font, int32_t asc, int32_t desc)
{
    int32_t height = asc + desc;
    if (asc < 0 || asc > INT16_MAX || desc < 0 || desc > INT16_MAX ||
        height <= 0 || height > INT16_MAX)
        return 0;
    font->ascender = (int16_t)asc;
    font->descender = (int16_t)desc;
    font->line_height = (int16_t)height;
    return 1;
}

static int vdmx_ratio_matches_square(const uint8_t *ratio)
{
    uint8_t cs = ratio[0];
    uint8_t xr = ratio[1];
    uint8_t y0 = ratio[2];
    uint8_t y1 = ratio[3];
    if (cs > 1u)
        return 0;
    if (xr == 0 && y0 == 0 && y1 == 0)
        return 1;
    return xr > 0 && y0 > 0 && y0 <= y1 && y0 <= xr && xr <= y1;
}

static int compute_win32_metrics(const uint8_t *font_buf, const sfnt_info *info,
                                 uint16_t px, smac_ttf *font)
{
    if (info->vdmx_offset) {
        const uint8_t *vdmx = font_buf + info->vdmx_offset;
        uint32_t ratios = be16(vdmx + 4);
        for (uint32_t i = 0; i < ratios; ++i) {
            const uint8_t *ratio = vdmx + 6u + i * 4u;
            if (!vdmx_ratio_matches_square(ratio))
                continue;
            const uint8_t *group = vdmx + be16(vdmx + 6u + ratios * 4u + i * 2u);
            uint32_t records = be16(group);
            if (records > 0u && px >= group[2] && px <= group[3]) {
                for (uint32_t j = 0; j < records; ++j) {
                    const uint8_t *record = group + 4u + j * 6u;
                    if (be16(record) != px)
                        continue;
                    int32_t asc = be_s16(record + 2);
                    int32_t desc = -be_s16(record + 4);
                    if (asc >= 0 && desc >= 0 && asc + desc > 0 &&
                        store_metrics(font, asc, desc))
                        return 1;
                    break;
                }
            }
            /* OpenType VDMX selects the first matching ratio group, bounding scan to one group. */
            break;
        }
    }
    if (info->has_os2 && (info->win_asc || info->win_desc) &&
        store_metrics(font, scale_metric(info->win_asc, px, info->upem),
                      scale_metric(info->win_desc, px, info->upem)))
        return 1;
    if (info->hhea_asc < 0 || info->hhea_desc > 0)
        return 0;
    return store_metrics(font, scale_metric(info->hhea_asc, px, info->upem),
                         scale_metric(-info->hhea_desc, px, info->upem));
}

static int validate_name_table(const uint8_t *name, uint32_t name_len)
{
    if (name_len < 6u)
        return 0;
    uint16_t fmt = be16(name);
    uint32_t count = be16(name + 2u);
    uint32_t str_off = be16(name + 4u);
    uint32_t rec_end = 6u + count * 12u;
    if (fmt > 1u || str_off > name_len || rec_end > str_off)
        return 0;
    uint32_t storage = name_len - str_off;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t sl = be16(name + 6u + i * 12u + 8u);
        uint32_t so = be16(name + 6u + i * 12u + 10u);
        if (so > storage || sl > storage - so)
            return 0;
    }
    if (fmt == 1u) {
        if (str_off - rec_end < 2u)
            return 0;
        uint32_t lang_count = be16(name + rec_end);
        if (rec_end + 2u + lang_count * 4u > str_off)
            return 0;
        for (uint32_t i = 0; i < lang_count; ++i) {
            uint32_t sl = be16(name + rec_end + 2u + i * 4u);
            uint32_t so = be16(name + rec_end + 4u + i * 4u);
            if (so > storage || sl > storage - so)
                return 0;
        }
    }
    return 1;
}

static int validate_post_table(const uint8_t *post, uint32_t post_len,
                               uint16_t num_glyphs)
{
    if (post_len < 32u)
        return 0;
    uint32_t ver = be32(post);
    if (ver == 0x00010000u || ver == 0x00030000u)
        return 1;
    if (ver == 0x00020000u) {
        if (post_len < 34u)
            return 0;
        uint16_t png = be16(post + 32u);
        uint32_t pos = 34u + (uint32_t)png * 2u;
        if (png != num_glyphs || pos > post_len)
            return 0;
        uint32_t max_extra = 0;
        for (uint32_t i = 0; i < png; ++i) {
            uint16_t idx = be16(post + 34u + i * 2u);
            if (idx >= 32768u)
                return 0;
            if (idx >= 258u && (uint32_t)(idx - 257u) > max_extra)
                max_extra = idx - 257u;
        }
        for (uint32_t k = 0; k < max_extra; ++k) {
            if (pos >= post_len)
                return 0;
            uint32_t sl = post[pos++];
            if (sl > post_len - pos)
                return 0;
            pos += sl;
        }
        return 1;
    }
    if (ver == 0x00025000u) {
        if (post_len < 34u)
            return 0;
        uint16_t png = be16(post + 32u);
        if (png != num_glyphs || 34u + (uint32_t)png > post_len)
            return 0;
        for (uint32_t i = 0; i < png; ++i) {
            int32_t off = post[34u + i] <= 127u
                ? (int32_t)post[34u + i] : (int32_t)post[34u + i] - 256;
            int32_t idx = (int32_t)i + off;
            if (idx < 0 || idx >= 258)
                return 0;
        }
        return 1;
    }
    if (ver == 0x00040000u)
        return 32u + (uint32_t)num_glyphs * 2u <= post_len;
    return 0;
}

static int validate_sfnt_buffer(const uint8_t *data, size_t len, uint16_t pixel_size,
                                sfnt_info *out)
{
    static const struct {
        uint32_t tag;
        uint32_t min_length;
    } required[] = {
        {TAG('h', 'e', 'a', 'd'), 54}, {TAG('h', 'h', 'e', 'a'), 36},
        {TAG('m', 'a', 'x', 'p'), 32}, {TAG('h', 'm', 't', 'x'), 4},
        {TAG('c', 'm', 'a', 'p'), 4}, {TAG('l', 'o', 'c', 'a'), 4},
        {TAG('g', 'l', 'y', 'f'), 0}, {TAG('n', 'a', 'm', 'e'), 6},
        {TAG('p', 'o', 's', 't'), 32}
    };
    sfnt_table tables[SMAC_TTF_MAX_TABLES];
    sfnt_table mandatory[sizeof required / sizeof required[0]];
    sfnt_info info = {0};

    if (!data || len < 12u || len > SMAC_TTF_MAX_FILE_BYTES ||
        be32(data) != 0x00010000u)
        return SMAC_TTF_ERR_INVALID;
    uint16_t nt = be16(data + 4);
    if (nt < 9u || nt > SMAC_TTF_MAX_TABLES)
        return SMAC_TTF_ERR_INVALID;
    size_t dir_end = 12u + (size_t)nt * 16u;
    if (dir_end > len)
        return SMAC_TTF_ERR_INVALID;

    for (size_t i = 0; i < nt; ++i) {
        const uint8_t *entry = data + 12u + i * 16u;
        sfnt_table table = {be32(entry), be32(entry + 8), be32(entry + 12)};
        uint64_t end = (uint64_t)table.offset + table.length;
        int zero_ok = table.tag == TAG('g', 'l', 'y', 'f');
        if ((i && table.tag <= tables[i - 1].tag) ||
            (!table.length && !zero_ok) ||
            table.offset < dir_end || end > len)
            return SMAC_TTF_ERR_INVALID;
        if (table.length) {
            for (size_t j = 0; j < i; ++j) {
                if (tables[j].length && tables[j].offset < end &&
                    table.offset < (uint64_t)tables[j].offset + tables[j].length)
                    return SMAC_TTF_ERR_INVALID;
            }
        }
        tables[i] = table;
    }

    for (size_t i = 0; i < sizeof required / sizeof required[0]; ++i) {
        mandatory[i] = find_table(tables, nt, required[i].tag);
        if (mandatory[i].tag != required[i].tag ||
            mandatory[i].length < required[i].min_length)
            return SMAC_TTF_ERR_INVALID;
    }

    const uint8_t *head = data + mandatory[0].offset;
    const uint8_t *hhea = data + mandatory[1].offset;
    const uint8_t *maxp = data + mandatory[2].offset;
    info.upem = be16(head + 18);
    uint16_t loca_format = be16(head + 50);
    if (be32(head + 12) != 0x5F0F3CF5u || info.upem < 16u ||
        info.upem > 16384u || loca_format > 1u)
        return SMAC_TTF_ERR_INVALID;
    if (be32(head) != 0x00010000u || be32(hhea) != 0x00010000u)
        return SMAC_TTF_ERR_INVALID;
    if (be32(maxp) != 0x00010000u)
        return SMAC_TTF_ERR_INVALID;
    info.num_glyphs = be16(maxp + 4);
    uint16_t num_hmetrics = be16(hhea + 34);
    if (!info.num_glyphs || !num_hmetrics || num_hmetrics > info.num_glyphs)
        return SMAC_TTF_ERR_INVALID;
    if (mandatory[3].length < (uint32_t)num_hmetrics * 4u +
                              (uint32_t)(info.num_glyphs - num_hmetrics) * 2u ||
        mandatory[5].length < ((uint32_t)info.num_glyphs + 1u) *
                              (loca_format == 0 ? 2u : 4u))
        return SMAC_TTF_ERR_INVALID;
    if (!validate_cmap_table(data + mandatory[4].offset, mandatory[4].length,
                             info.num_glyphs))
        return SMAC_TTF_ERR_INVALID;
    if (!validate_name_table(data + mandatory[7].offset, mandatory[7].length) ||
        !validate_post_table(data + mandatory[8].offset, mandatory[8].length,
                             info.num_glyphs))
        return SMAC_TTF_ERR_INVALID;
    info.hhea_asc = be_s16(hhea + 4);
    info.hhea_desc = be_s16(hhea + 6);

    sfnt_table os2 = find_table(tables, nt, TAG('O', 'S', '/', '2'));
    if (os2.length) {
        static const uint32_t os2_min_len[] = {68u, 86u, 96u, 96u, 96u, 100u};
        if (os2.length < 2u)
            return SMAC_TTF_ERR_INVALID;
        uint16_t os2_ver = be16(data + os2.offset);
        if (os2_ver > 5u || os2.length < os2_min_len[os2_ver] ||
            (os2_ver == 0u && os2.length != 68u && os2.length < 78u))
            return SMAC_TTF_ERR_INVALID;
        if (os2.length >= 78u) {
            info.has_os2 = 1;
            info.win_asc = be16(data + os2.offset + 74);
            info.win_desc = be16(data + os2.offset + 76);
        }
    }

    if (find_table(tables, nt, TAG('S', 'V', 'G', ' ')).length)
        return SMAC_TTF_ERR_INVALID;
    sfnt_table vdmx = find_table(tables, nt, TAG('V', 'D', 'M', 'X'));
    if (vdmx.length) {
        const uint8_t *table = data + vdmx.offset;
        if (vdmx.length < 6u)
            return SMAC_TTF_ERR_INVALID;
        if (be16(table) > 1u)
            return SMAC_TTF_ERR_INVALID;
        uint32_t num_groups = be16(table + 2);
        uint32_t ratios = be16(table + 4);
        uint32_t unique_groups = 0;
        uint32_t header_end = 6u + ratios * 6u;
        if (header_end > vdmx.length)
            return SMAC_TTF_ERR_INVALID;
        uint8_t seen_grp[8192];
        memset(seen_grp, 0, sizeof seen_grp);
        for (uint32_t i = 0; i < ratios; ++i) {
            const uint8_t *ratio = table + 6u + i * 4u;
            int wildcard = ratio[1] == 0u && ratio[2] == 0u && ratio[3] == 0u;
            if (!wildcard && (ratio[1] == 0u || ratio[2] == 0u || ratio[2] > ratio[3]))
                return SMAC_TTF_ERR_INVALID;
            uint32_t offset = be16(table + 6u + ratios * 4u + i * 2u);
            if (offset < header_end || offset + 4u > vdmx.length)
                return SMAC_TTF_ERR_INVALID;
            if (seen_grp[offset >> 3] & (uint8_t)(1u << (offset & 7u)))
                continue;
            seen_grp[offset >> 3] |= (uint8_t)(1u << (offset & 7u));
            if (++unique_groups > num_groups)
                return SMAC_TTF_ERR_INVALID;
            uint32_t records = be16(table + offset);
            uint8_t startsz = table[offset + 2u];
            uint8_t endsz = table[offset + 3u];
            if (startsz > endsz || offset + 4u + records * 6u > vdmx.length)
                return SMAC_TTF_ERR_INVALID;
            uint16_t prev_pel = 0;
            for (uint32_t j = 0; j < records; ++j) {
                const uint8_t *rec = table + offset + 4u + j * 6u;
                uint16_t pel = be16(rec);
                int32_t ymax = be_s16(rec + 2u);
                int32_t ymin = be_s16(rec + 4u);
                if (pel < startsz || pel > endsz ||
                    (j > 0u && pel <= prev_pel) ||
                    ymax < 0 || ymin > 0 || -ymin > INT16_MAX ||
                    ymax - ymin <= 0 || ymax - ymin > INT16_MAX)
                    return SMAC_TTF_ERR_INVALID;
                prev_pel = pel;
            }
        }
        if (unique_groups != num_groups) return SMAC_TTF_ERR_INVALID;
        info.vdmx_offset = vdmx.offset;
    }
    smac_ttf probe = {0};
    info.cmap_offset = mandatory[4].offset;
    if (!compute_win32_metrics(data, &info, pixel_size, &probe))
        return SMAC_TTF_ERR_INVALID;
    int glyf_rc = validate_loca_and_glyf(data + mandatory[5].offset, loca_format,
                                         data + mandatory[6].offset,
                                         mandatory[6].length, info.num_glyphs);
    if (glyf_rc != SMAC_TTF_OK)
        return glyf_rc;
    *out = info;
    return SMAC_TTF_OK;
}

static int valid_pixel_size(uint16_t pixel_size)
{
    return pixel_size >= SMAC_TTF_MIN_PIXEL_SIZE &&
           pixel_size <= SMAC_TTF_MAX_PIXEL_SIZE;
}

#ifdef SMAC_HAVE_FREETYPE_HEADERS
struct smac_ttf_priv {
    int cmap_is_fmt8;
    smac_ft_api api;
    FT_Library lib;
    FT_Face face;
    uint8_t *font_buf;
    size_t font_len;
    sfnt_info info;
    uint8_t *glyph_buf;
    size_t glyph_cap;
};

static int ft_status(FT_Error error)
{
    return error == FT_Err_Out_Of_Memory ? SMAC_TTF_ERR_NOMEM : SMAC_TTF_ERR_INVALID;
}

static void free_priv(struct smac_ttf_priv *p)
{
    free(p->glyph_buf);
    if (p->face)
        p->api.FT_Done_Face(p->face);
    if (p->lib)
        p->api.FT_Done_FreeType(p->lib);
    free(p->font_buf);
    smac_ft_unload(&p->api);
    free(p);
}

int smac_ttf_available(void)
{
    smac_ft_api api = {0};
    int available = smac_ft_load(&api) > 0;
    smac_ft_unload(&api);
    return available;
}
#else
int smac_ttf_available(void)
{
    return 0;
}
#endif

int smac_ttf_open(const uint8_t *data, size_t len, uint16_t pixel_size, smac_ttf *out)
{
    sfnt_info info;
    if (!out || out->priv || !valid_pixel_size(pixel_size) ||
        !data || len < 12u || len > SMAC_TTF_MAX_FILE_BYTES)
        return SMAC_TTF_ERR_INVALID;

    uint8_t *snapshot = malloc(len);
    if (!snapshot)
        return SMAC_TTF_ERR_NOMEM;
    memcpy(snapshot, data, len);

    int status = validate_sfnt_buffer(snapshot, len, pixel_size, &info);
    if (status != SMAC_TTF_OK) {
        free(snapshot);
        return status;
    }

#ifdef SMAC_HAVE_FREETYPE_HEADERS
    smac_ft_api api = {0};
    int ft_rc = smac_ft_load(&api);
    if (ft_rc <= 0) {
        free(snapshot);
        return ft_rc < 0 ? SMAC_TTF_ERR_NOMEM : SMAC_TTF_ERR_UNAVAILABLE;
    }
    struct smac_ttf_priv *p = calloc(1, sizeof *p);
    if (!p) {
        free(snapshot);
        smac_ft_unload(&api);
        return SMAC_TTF_ERR_NOMEM;
    }
    p->api = api;
    p->font_buf = snapshot;
    p->font_len = len;
    p->info = info;

    FT_Error error = p->api.FT_Init_FreeType(&p->lib);
    if (!error)
        error = p->api.FT_New_Memory_Face(p->lib, p->font_buf,
                                         (FT_Long)p->font_len, 0, &p->face);
    if (error) {
        free_priv(p);
        return ft_status(error);
    }
    if (!p->face || p->face->num_faces < 1 || !FT_IS_SCALABLE(p->face) ||
        FT_IS_TRICKY(p->face) ||
#ifdef FT_HAS_SVG
        FT_HAS_SVG(p->face) ||
#endif
        !p->face->charmap || p->face->charmap->encoding != FT_ENCODING_UNICODE ||
        p->face->units_per_EM != info.upem ||
        p->face->num_glyphs != (FT_Long)info.num_glyphs) {
        free_priv(p);
        return SMAC_TTF_ERR_INVALID;
    }

    const uint8_t *cm = p->font_buf + p->info.cmap_offset;
    uint32_t nr = be16(cm + 2u);
    for (uint32_t i = 0; i < nr; ++i) {
        if (be16(cm + 4u + i * 8u) == (uint16_t)p->face->charmap->platform_id &&
            be16(cm + 6u + i * 8u) == (uint16_t)p->face->charmap->encoding_id) {
            p->cmap_is_fmt8 = be16(cm + be32(cm + 8u + i * 8u)) == 8u;
            break;
        }
    }

    smac_ttf font = {
        .units_per_em = info.upem,
        .num_glyphs = info.num_glyphs,
        .pixel_size = pixel_size,
        .has_kerning = !!FT_HAS_KERNING(p->face),
        .style_flags = (uint32_t)p->face->style_flags,
        .priv = p
    };
    error = p->api.FT_Set_Pixel_Sizes(p->face, 0, pixel_size);
    if (error) {
        free_priv(p);
        return ft_status(error);
    }
    if (!compute_win32_metrics(p->font_buf, &p->info, pixel_size, &font)) {
        free_priv(p);
        return SMAC_TTF_ERR_INVALID;
    }
    *out = font;
    return SMAC_TTF_OK;
#else
    free(snapshot);
    return SMAC_TTF_ERR_UNAVAILABLE;
#endif
}

#ifdef SMAC_HAVE_FREETYPE_HEADERS
int smac_ttf_set_pixel_size(smac_ttf *font, uint16_t pixel_size)
{
    if (!font || !font->priv || !valid_pixel_size(pixel_size))
        return SMAC_TTF_ERR_INVALID;

    struct smac_ttf_priv *p = font->priv;
    smac_ttf updated = *font;
    if (!compute_win32_metrics(p->font_buf, &p->info, pixel_size, &updated))
        return SMAC_TTF_ERR_INVALID;
    FT_Error error = p->api.FT_Set_Pixel_Sizes(p->face, 0, pixel_size);
    if (error)
        return ft_status(error);
    updated.pixel_size = pixel_size;
    *font = updated;
    return SMAC_TTF_OK;
}

/* Round 26.6 values without overflowing or shifting a negative integer. */
static FT_Pos round_advance(FT_Pos value)
{
    FT_Pos remainder = value % 64;
    return value / 64 + (remainder >= 32) - (remainder < -32);
}

static int load_advance(struct smac_ttf_priv *p, FT_UInt gid, FT_Pos *advance)
{
    FT_Int32 flags = FT_LOAD_NO_HINTING | FT_LOAD_NO_AUTOHINT | FT_LOAD_NO_BITMAP;
#ifdef FT_LOAD_NO_SVG
    flags |= FT_LOAD_NO_SVG;
#endif
    FT_Error error = p->api.FT_Load_Glyph(p->face, gid, flags);
    if (error)
        return ft_status(error);
    if (p->face->glyph->format != FT_GLYPH_FORMAT_OUTLINE)
        return SMAC_TTF_ERR_INVALID;
    *advance = round_advance(p->face->glyph->advance.x);
    return SMAC_TTF_OK;
}

static int valid_unicode_scalar(uint32_t cp)
{
    return cp <= 0x10ffffu && (cp < 0xd800u || cp > 0xdfffu);
}

static FT_ULong cmap_lookup_code(const struct smac_ttf_priv *p, uint32_t cp)
{
    if (p->cmap_is_fmt8 && cp > 0xffffu) {
        uint32_t u = cp - 0x10000u;
        uint32_t hi = 0xd800u | (u >> 10);
        uint32_t lo = 0xdc00u | (u & 0x3ffu);
        return (FT_ULong)((hi << 16) | lo);
    }
    return (FT_ULong)cp;
}

int smac_ttf_measure_glyph(smac_ttf *font, uint32_t codepoint,
                           int16_t *out_advance_x, uint32_t *out_glyph_index)
{
    if (!font || !font->priv || !out_advance_x ||
        !valid_unicode_scalar(codepoint))
        return SMAC_TTF_ERR_INVALID;
    struct smac_ttf_priv *p = font->priv;
    FT_UInt gid = p->api.FT_Get_Char_Index(p->face, cmap_lookup_code(p, codepoint));
    FT_Pos advance;
    int status = load_advance(p, gid, &advance);
    if (status != SMAC_TTF_OK)
        return status;
    if (advance < INT16_MIN || advance > INT16_MAX)
        return SMAC_TTF_ERR_INVALID;
    *out_advance_x = (int16_t)advance;
    if (out_glyph_index)
        *out_glyph_index = (uint32_t)gid;
    return SMAC_TTF_OK;
}

int smac_ttf_measure_text_ascii(smac_ttf *font, const char *text, int use_kerning,
                                int32_t *out_width, int32_t *out_height)
{
    if (!font || !font->priv || !text || !out_width || !out_height)
        return SMAC_TTF_ERR_INVALID;
    const unsigned char *bytes = (const unsigned char *)text;
    for (const unsigned char *c = bytes; *c; ++c) {
        if (*c >= 0x80u)
            return SMAC_TTF_ERR_INVALID;
    }

    struct smac_ttf_priv *p = font->priv;
    FT_UInt prev_gid = 0;
    int64_t width = 0;
    for (; *bytes; ++bytes) {
        FT_UInt gid = p->api.FT_Get_Char_Index(p->face, *bytes);
        FT_Pos advance;
        int status = load_advance(p, gid, &advance);
        if (status != SMAC_TTF_OK)
            return status;
        if (use_kerning && font->has_kerning && prev_gid && gid) {
            FT_Vector kern;
            FT_Error error = p->api.FT_Get_Kerning(p->face, prev_gid, gid,
                                                   FT_KERNING_DEFAULT, &kern);
            if (error)
                return ft_status(error);
            width += round_advance(kern.x);
        }
        width += advance;
        if (width < INT32_MIN || width > INT32_MAX)
            return SMAC_TTF_ERR_INVALID;
        prev_gid = gid;
    }
    *out_width = (int32_t)width;
    *out_height = font->line_height;
    return SMAC_TTF_OK;
}

static int copy_bitmap(struct smac_ttf_priv *p, const FT_Bitmap *bm, int mono)
{
    size_t width = bm->width;
    size_t rows = bm->rows;
    size_t row_bytes = mono ? (width + 7u) / 8u : width;
    uintmax_t pitch = bm->pitch < 0
        ? (uintmax_t)(-(bm->pitch + 1)) + 1u : (uintmax_t)bm->pitch;
    if (!bm->buffer || pitch < row_bytes ||
        (rows > 1u && pitch > (SIZE_MAX - row_bytes) / (rows - 1u)) ||
        (mono ? bm->pixel_mode != FT_PIXEL_MODE_MONO
              : bm->pixel_mode != FT_PIXEL_MODE_GRAY || bm->num_grays != 256))
        return SMAC_TTF_ERR_INVALID;

    size_t pixels = width * rows;
    if (pixels > p->glyph_cap) {
        uint8_t *buffer = realloc(p->glyph_buf, pixels);
        if (!buffer)
            return SMAC_TTF_ERR_NOMEM;
        p->glyph_buf = buffer;
        p->glyph_cap = pixels;
    }

    for (size_t y = 0; y < rows; ++y) {
        size_t source_row = bm->pitch < 0 ? rows - 1u - y : y;
        const uint8_t *src = bm->buffer + source_row * (size_t)pitch;
        uint8_t *dst = p->glyph_buf + y * width;
        if (mono) {
            for (size_t x = 0; x < width; ++x)
                dst[x] = (src[x / 8u] & (0x80u >> (x % 8u))) ? 255u : 0u;
        } else {
            memcpy(dst, src, width);
        }
    }
    return SMAC_TTF_OK;
}

static int64_t floor_div64(int64_t value)
{
    int64_t q = value / 64;
    int64_t r = value % 64;
    return r < 0 ? q - 1 : q;
}

static int64_t ceil_div64(int64_t value)
{
    int64_t q = value / 64;
    int64_t r = value % 64;
    return r > 0 ? q + 1 : q;
}

static int outline_within_limits(const FT_Outline *outline)
{
    int n_points = (int)outline->n_points;
    if (n_points <= 0 || !outline->points)
        return 0;
    int64_t min_x = outline->points[0].x;
    int64_t max_x = min_x;
    int64_t min_y = outline->points[0].y;
    int64_t max_y = min_y;
    for (int i = 1; i < n_points; ++i) {
        int64_t x = outline->points[i].x;
        int64_t y = outline->points[i].y;
        if (x < min_x)
            min_x = x;
        if (x > max_x)
            max_x = x;
        if (y < min_y)
            min_y = y;
        if (y > max_y)
            max_y = y;
    }
    int64_t left = floor_div64(min_x);
    int64_t right = ceil_div64(max_x);
    int64_t bottom = floor_div64(min_y);
    int64_t top = ceil_div64(max_y);
    int64_t width = right - left;
    int64_t height = top - bottom;
    if (left < INT16_MIN || left > INT16_MAX ||
        top < INT16_MIN || top > INT16_MAX ||
        width < 0 || height < 0 ||
        width > SMAC_TTF_MAX_GLYPH_DIM || height > SMAC_TTF_MAX_GLYPH_DIM ||
        (uint64_t)width * (uint64_t)height > SMAC_TTF_MAX_GLYPH_PIXELS)
        return 0;
    return 1;
}

int smac_ttf_rasterize_glyph(smac_ttf *font, uint32_t codepoint, int render_mode,
                             smac_ttf_glyph *out)
{
    if (!font || !font->priv || !out || !valid_unicode_scalar(codepoint) ||
        (render_mode != SMAC_TTF_RENDER_GRAY && render_mode != SMAC_TTF_RENDER_MONO))
        return SMAC_TTF_ERR_INVALID;
    struct smac_ttf_priv *p = font->priv;
    FT_UInt gid = p->api.FT_Get_Char_Index(p->face, cmap_lookup_code(p, codepoint));
    FT_Pos advance;
    int status = load_advance(p, gid, &advance);
    if (status != SMAC_TTF_OK)
        return status;
    if (advance < INT16_MIN || advance > INT16_MAX)
        return SMAC_TTF_ERR_INVALID;

    int mono = render_mode == SMAC_TTF_RENDER_MONO;
    FT_GlyphSlot slot = p->face->glyph;
    if (slot->format != FT_GLYPH_FORMAT_OUTLINE)
        return SMAC_TTF_ERR_INVALID;
    if ((int)slot->outline.n_contours <= 0) {
        *out = (smac_ttf_glyph){
            .glyph_index = (uint32_t)gid,
            .advance_x = (int16_t)advance
        };
        return SMAC_TTF_OK;
    }
    if (!outline_within_limits(&slot->outline))
        return SMAC_TTF_ERR_INVALID;
    FT_Error error = p->api.FT_Render_Glyph(slot, mono ? FT_RENDER_MODE_MONO
                                                      : FT_RENDER_MODE_NORMAL);
    if (error)
        return ft_status(error);

    const FT_Bitmap *bm = &slot->bitmap;
    if (bm->width > SMAC_TTF_MAX_GLYPH_DIM || bm->rows > SMAC_TTF_MAX_GLYPH_DIM ||
        (uint64_t)bm->width * bm->rows > SMAC_TTF_MAX_GLYPH_PIXELS ||
        slot->bitmap_left < INT16_MIN || slot->bitmap_left > INT16_MAX ||
        slot->bitmap_top < INT16_MIN || slot->bitmap_top > INT16_MAX)
        return SMAC_TTF_ERR_INVALID;

    smac_ttf_glyph glyph = {
        .glyph_index = (uint32_t)gid,
        .advance_x = (int16_t)advance,
        .bearing_x = (int16_t)slot->bitmap_left,
        .bearing_y = (int16_t)slot->bitmap_top,
        .width = (uint16_t)bm->width,
        .height = (uint16_t)bm->rows
    };
    if (bm->width && bm->rows) {
        status = copy_bitmap(p, bm, mono);
        if (status != SMAC_TTF_OK)
            return status;
        glyph.alpha = p->glyph_buf;
    }
    *out = glyph;
    return SMAC_TTF_OK;
}
#else
int smac_ttf_set_pixel_size(smac_ttf *font, uint16_t pixel_size)
{
    (void)font;
    (void)pixel_size;
    return SMAC_TTF_ERR_INVALID;
}

int smac_ttf_measure_glyph(smac_ttf *font, uint32_t codepoint,
                           int16_t *out_advance_x, uint32_t *out_glyph_index)
{
    (void)font;
    (void)codepoint;
    (void)out_advance_x;
    (void)out_glyph_index;
    return SMAC_TTF_ERR_INVALID;
}

int smac_ttf_measure_text_ascii(smac_ttf *font, const char *text, int use_kerning,
                                int32_t *out_width, int32_t *out_height)
{
    (void)font;
    (void)text;
    (void)use_kerning;
    (void)out_width;
    (void)out_height;
    return SMAC_TTF_ERR_INVALID;
}

int smac_ttf_rasterize_glyph(smac_ttf *font, uint32_t codepoint, int render_mode,
                             smac_ttf_glyph *out)
{
    (void)font;
    (void)codepoint;
    (void)render_mode;
    (void)out;
    return SMAC_TTF_ERR_INVALID;
}
#endif

void smac_ttf_close(smac_ttf *font)
{
    if (!font)
        return;
#ifdef SMAC_HAVE_FREETYPE_HEADERS
    if (font->priv)
        free_priv(font->priv);
#endif
    memset(font, 0, sizeof *font);
}
