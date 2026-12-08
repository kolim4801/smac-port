/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "fmt/ft_dl.h"
#include <string.h>

#if !defined(SMAC_HAVE_FREETYPE_HEADERS) || defined(_WIN32)

void smac_ft_unload(smac_ft_api *api)
{
    if (api != NULL)
        memset(api, 0, sizeof *api);
}

int smac_ft_load(smac_ft_api *api)
{
    smac_ft_unload(api);
    return 0;
}

#else

#include <dlfcn.h>

#ifndef RTLD_NODELETE
#define RTLD_NODELETE 0
#endif

void smac_ft_unload(smac_ft_api *api)
{
    if (api == NULL)
        return;
    if (api->ft_handle != NULL)
        dlclose(api->ft_handle);
    memset(api, 0, sizeof *api);
}

#define RESOLVE_FT_SYM(handle, api, name, fntype)                            \
    do {                                                                   \
        _Static_assert(_Generic(&(name), fntype: 1, default: 0),             \
                       #name " signature mismatch");                       \
        _Static_assert(sizeof(void *) == sizeof((api)->name), "fn ptr size"); \
        void *sym = dlsym((handle), #name);                                  \
        if (sym == NULL)                                                    \
            goto fail;                                                      \
        memcpy(&(api)->name, &sym, sizeof sym);                              \
    } while (0)

int smac_ft_load(smac_ft_api *api)
{
    if (!api)
        return 0;
    smac_ft_unload(api);
    int rc = 0;

#ifdef __APPLE__
    const char *ft_path = "libfreetype.6.dylib";
    api->ft_handle = dlopen(ft_path, RTLD_NOW | RTLD_LOCAL);
    if (api->ft_handle == NULL) {
        ft_path = "/opt/homebrew/opt/freetype/lib/libfreetype.6.dylib";
        api->ft_handle = dlopen(ft_path, RTLD_NOW | RTLD_LOCAL);
    }
#else
    const char *ft_path = "libfreetype.so.6";
    api->ft_handle = dlopen(ft_path, RTLD_NOW | RTLD_LOCAL);
#endif
    if (api->ft_handle == NULL)
        goto fail;

    RESOLVE_FT_SYM(api->ft_handle, api, FT_Init_FreeType,
                   FT_Error (*)(FT_Library *));
    RESOLVE_FT_SYM(api->ft_handle, api, FT_Done_FreeType,
                   FT_Error (*)(FT_Library));
    RESOLVE_FT_SYM(api->ft_handle, api, FT_Library_Version,
                   void (*)(FT_Library, FT_Int *, FT_Int *, FT_Int *));
    RESOLVE_FT_SYM(api->ft_handle, api, FT_New_Memory_Face,
                   FT_Error (*)(FT_Library, const FT_Byte *, FT_Long, FT_Long, FT_Face *));
    RESOLVE_FT_SYM(api->ft_handle, api, FT_Done_Face,
                   FT_Error (*)(FT_Face));
    RESOLVE_FT_SYM(api->ft_handle, api, FT_Set_Pixel_Sizes,
                   FT_Error (*)(FT_Face, FT_UInt, FT_UInt));
    RESOLVE_FT_SYM(api->ft_handle, api, FT_Get_Char_Index,
                   FT_UInt (*)(FT_Face, FT_ULong));
    RESOLVE_FT_SYM(api->ft_handle, api, FT_Load_Glyph,
                   FT_Error (*)(FT_Face, FT_UInt, FT_Int32));
    RESOLVE_FT_SYM(api->ft_handle, api, FT_Render_Glyph,
                   FT_Error (*)(FT_GlyphSlot, FT_Render_Mode));
    RESOLVE_FT_SYM(api->ft_handle, api, FT_Get_Sfnt_Table,
                   void *(*)(FT_Face, FT_Sfnt_Tag));
    RESOLVE_FT_SYM(api->ft_handle, api, FT_Get_Kerning,
                   FT_Error (*)(FT_Face, FT_UInt, FT_UInt, FT_UInt, FT_Vector *));

    FT_Library lib = NULL;
    FT_Error init_err = api->FT_Init_FreeType(&lib);
    if (init_err != 0) {
        if (init_err == FT_Err_Out_Of_Memory)
            rc = -1;
        goto fail;
    }

    FT_Int maj, min, pat;
    api->FT_Library_Version(lib, &maj, &min, &pat);
    api->FT_Done_FreeType(lib);
    int ok_build = maj == FREETYPE_MAJOR &&
                   (min > FREETYPE_MINOR ||
                    (min == FREETYPE_MINOR && pat >= FREETYPE_PATCH));
    int ok_floor = maj == 2 && (min > 13 || (min == 13 && pat >= 3));
    if (!ok_build || !ok_floor)
        goto fail;

    if (RTLD_NODELETE != 0) {
        void *pinned = dlopen(ft_path, RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
        if (pinned == NULL)
            goto fail;
        dlclose(api->ft_handle);
        api->ft_handle = pinned;
    }
    return 1;

fail:
    smac_ft_unload(api);
    return rc;
}

#endif
