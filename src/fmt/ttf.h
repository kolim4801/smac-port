/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_TTF_H
#define SMAC_FMT_TTF_H

#include <stddef.h>
#include <stdint.h>

enum {
    SMAC_TTF_OK = 0,
    SMAC_TTF_ERR_INVALID = -1,
    SMAC_TTF_ERR_UNAVAILABLE = -2,
    SMAC_TTF_ERR_NOMEM = -3,
    SMAC_TTF_MAX_FILE_BYTES = 4u * 1024u * 1024u,
    SMAC_TTF_MAX_TABLES = 64u,
    SMAC_TTF_MIN_PIXEL_SIZE = 4u,
    SMAC_TTF_MAX_PIXEL_SIZE = 256u,
    SMAC_TTF_MAX_GLYPH_DIM = 512u,
    SMAC_TTF_MAX_GLYPH_PIXELS = 512u * 512u,
    SMAC_TTF_RENDER_GRAY = 0,
    SMAC_TTF_RENDER_MONO = 1
};

struct smac_ttf_priv;

/**
 * @brief Font metrics and owned runtime state.
 *
 * A font with non-NULL priv has unique, non-copyable ownership. Callers must
 * never shallow-copy an open font or pass a shallow copy to any smac_ttf_* API,
 * including smac_ttf_close().
 */
typedef struct smac_ttf {
    uint16_t units_per_em;
    uint16_t num_glyphs;
    uint16_t pixel_size;
    int16_t ascender;
    int16_t descender;
    int16_t line_height;
    int has_kerning;
    uint32_t style_flags;
    struct smac_ttf_priv *priv;
} smac_ttf;

/** @brief Glyph metrics and borrowed 8-bit alpha coverage. */
typedef struct smac_ttf_glyph {
    uint32_t glyph_index;
    int16_t advance_x;
    int16_t bearing_x;
    int16_t bearing_y;
    uint16_t width;
    uint16_t height;
    const uint8_t *alpha;
} smac_ttf_glyph;

/**
 * @brief Check whether the FreeType runtime is available.
 * @return Nonzero if available, zero otherwise.
 */
int smac_ttf_available(void);

/**
 * @brief Open a TrueType font from memory at the given pixel size.
 *
 * Pure ISO C11 SFNT preflight runs before dlopen(). It requires version
 * 0x00010000 and 9 through SMAC_TTF_MAX_TABLES tables with strictly ascending,
 * unique tags. It rejects overlapping, out-of-bounds, or non-glyf zero-length tables,
 * requires head, hhea, maxp, hmtx, cmap, loca, glyf, name, and post, and checks
 * the bounds of optional OS/2 and VDMX data when present.
 * Preflight validates cmap encoding records and subtables, requiring a Unicode
 * subtable. It also validates maxp v1.0, monotonic loca offsets within glyf,
 * bounded glyph point and contour counts, simple glyph flag and coordinate
 * streams, and acyclic, bounded composite expansion.
 * It rejects a negative ascender or descender and a non-positive line height.
 *
 * Opening requires a scalable, non-tricky face with a Unicode charmap. The open font owns
 * an immutable copy of [data, data + len). Win32-matched metrics use VDMX ratio
 * ranges covering 1:1 (or the 0:0 wildcard) when applicable, then OS/2
 * (usWinAscent and usWinDescent), then hhea.
 *
 * @param[in] data Non-NULL pointer to the font bytes.
 * @param[in] len Byte count in [12, SMAC_TTF_MAX_FILE_BYTES].
 * @param[in] pixel_size Size in [SMAC_TTF_MIN_PIXEL_SIZE, SMAC_TTF_MAX_PIXEL_SIZE].
 * @param[in,out] out Non-NULL destination with out->priv == NULL.
 * @return SMAC_TTF_OK on success, SMAC_TTF_ERR_INVALID for invalid input,
 * SMAC_TTF_ERR_UNAVAILABLE for valid input when the FreeType runtime is
 * unavailable, or SMAC_TTF_ERR_NOMEM if allocation fails.
 * @note Every error leaves *out byte-for-byte unchanged, including padding.
 */
int smac_ttf_open(const uint8_t *data, size_t len, uint16_t pixel_size, smac_ttf *out);

/**
 * @brief Change the pixel size of an open font and update its metrics.
 * @param[in,out] font The open font. On error, *font is unchanged.
 * @param[in] pixel_size Size in [SMAC_TTF_MIN_PIXEL_SIZE, SMAC_TTF_MAX_PIXEL_SIZE].
 * @return SMAC_TTF_OK on success or a negative error code.
 */
int smac_ttf_set_pixel_size(smac_ttf *font, uint16_t pixel_size);

/**
 * @brief Measure the horizontal advance of a glyph.
 * @param[in] font The open font.
 * @param[in] codepoint Must be a Unicode scalar value (0..0x10FFFF, excluding surrogates 0xD800..0xDFFF). Invalid code points return SMAC_TTF_ERR_INVALID.
 * @param[out] out_advance_x Required non-NULL destination for the advance in pixels.
 * @param[out] out_glyph_index Optional destination for the glyph index. May be NULL.
 * @return SMAC_TTF_OK on success or a negative error code.
 */
int smac_ttf_measure_glyph(smac_ttf *font, uint32_t codepoint,
                           int16_t *out_advance_x, uint32_t *out_glyph_index);

/**
 * @brief Measure a NUL-terminated 7-bit ASCII string in pixels.
 *
 * Bytes before the terminating NUL must be below 0x80. A byte of 0x80 or
 * greater returns SMAC_TTF_ERR_INVALID. An empty string succeeds with width
 * zero and height font->line_height.
 *
 * @param[in] font Non-NULL open font with non-NULL font->priv.
 * @param[in] text Non-NULL NUL-terminated string.
 * @param[in] use_kerning Nonzero to apply kerning when available.
 * @param[out] out_width Non-NULL destination for the width.
 * @param[out] out_height Non-NULL destination for the height.
 * @return SMAC_TTF_OK on success or a negative error code.
 */
int smac_ttf_measure_text_ascii(smac_ttf *font, const char *text, int use_kerning,
                                int32_t *out_width, int32_t *out_height);

/**
 * @brief Rasterize a glyph into an 8-bit-per-pixel alpha bitmap.
 *
 * Glyphs and horizontal advances are loaded with FT_LOAD_NO_HINTING | FT_LOAD_NO_AUTOHINT | FT_LOAD_NO_BITMAP | FT_LOAD_NO_SVG (when available) and require outline glyphs.
 * Alpha values range from 0 to 255 in grayscale and are either 0 or 255 in
 * monochrome. Alpha is NULL if width or height is zero. A non-NULL alpha
 * pointer remains valid until the next smac_ttf_rasterize_glyph() or
 * smac_ttf_close() call on the same font.
 *
 * @param[in] font The open font.
 * @param[in] codepoint Must be a Unicode scalar value (0..0x10FFFF, excluding surrogates 0xD800..0xDFFF). Invalid code points return SMAC_TTF_ERR_INVALID.
 * @param[in] render_mode SMAC_TTF_RENDER_GRAY or SMAC_TTF_RENDER_MONO.
 * Any other mode returns SMAC_TTF_ERR_INVALID.
 * @param[out] out Non-NULL destination for the glyph. On error, *out is unchanged.
 * @return SMAC_TTF_OK on success or a negative error code.
 */
int smac_ttf_rasterize_glyph(smac_ttf *font, uint32_t codepoint, int render_mode,
                             smac_ttf_glyph *out);

/**
 * @brief Release the resources owned by a font.
 * @param[in,out] font The unique owning instance if open. NULL and closed
 * fonts are safe to pass.
 */
void smac_ttf_close(smac_ttf *font);

#endif
