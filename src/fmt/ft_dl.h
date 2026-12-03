/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SMAC_FMT_FT_DL_H
#define SMAC_FMT_FT_DL_H

#ifdef SMAC_HAVE_FREETYPE_HEADERS
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H

typedef struct smac_ft_api {
    void *ft_handle;

    FT_Error (*FT_Init_FreeType)(FT_Library *);
    FT_Error (*FT_Done_FreeType)(FT_Library);
    void (*FT_Library_Version)(FT_Library, FT_Int *, FT_Int *, FT_Int *);
    FT_Error (*FT_New_Memory_Face)(FT_Library, const FT_Byte *, FT_Long, FT_Long, FT_Face *);
    FT_Error (*FT_Done_Face)(FT_Face);
    FT_Error (*FT_Set_Pixel_Sizes)(FT_Face, FT_UInt, FT_UInt);
    FT_UInt (*FT_Get_Char_Index)(FT_Face, FT_ULong);
    FT_Error (*FT_Load_Glyph)(FT_Face, FT_UInt, FT_Int32);
    FT_Error (*FT_Render_Glyph)(FT_GlyphSlot, FT_Render_Mode);
    void *(*FT_Get_Sfnt_Table)(FT_Face, FT_Sfnt_Tag);
    FT_Error (*FT_Get_Kerning)(FT_Face, FT_UInt, FT_UInt, FT_UInt, FT_Vector *);
} smac_ft_api;
#else
typedef struct smac_ft_api { int unused; } smac_ft_api;
#endif

/* smac_ft_api holds uniquely owned, non-copyable runtime library state.
 * Pass a zero-initialized ({0}) or previously initialized *api.
 * Unloads any existing handles before loading and leaves *api zeroed on failure.
 * Returns 1 on success, 0 if unavailable/incompatible, or -1 on out-of-memory. */
int smac_ft_load(smac_ft_api *api);
/* Pass a {0} or previously initialized *api. Unloads its handles and zeroes it. */
void smac_ft_unload(smac_ft_api *api);

#endif /* SMAC_FMT_FT_DL_H */
