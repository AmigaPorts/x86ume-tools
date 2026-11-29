/* SPDX-License-Identifier: MPL-2.0 */
#include "card_capabilities.h"
#include "format.h"

void installCardCapabilities(struct BoardInfo* board, const struct FramebufferMode* mode,
    UWORD rtg_version, struct CardCapabilities* saved)
{
    saved->flags = board->Flags;
    saved->formats = board->RGBFormats;
    saved->sprites = board->SoftSpriteFlags;
    // Hardware bits describe this adapter, while independent user preferences
    // survive. CPU drawing accesses one ordinary RAM aperture at any time.
    board->Flags &= ~(0xffffUL | BIF_HIRESSPRITE |
        BIF_SYSTEM2SCREENBLITS | BIF_PALETTESWITCH | BIF_DACSWITCH);
    // Native graphics and this card share one output. P96 must switch away
    // from RTG when a native screen becomes frontmost, rather than retain a
    // second independently active display.
    board->Flags |= BIF_INTERNALMODESONLY | BIF_GRANTDIRECTACCESS | BIF_NOBLITTER | BIF_INDISPLAYCHAIN;
    board->RGBFormats = 1UL << framebufferFormat(mode);
    board->SoftSpriteFlags = board->RGBFormats;
    // Row pitch is a UWORD and aligned to four bytes. SetPanning receives
    // signed WORD offsets; every advertised bitmap must remain pannable.
    ULONG bitmap_width = 65532 / mode->pixel_bytes;
    ULONG bitmap_height = mode->height + 32767;
    if (bitmap_height > 65535) { bitmap_height = 65535; }
    // v40's BoardInfo ends before these fields. Use the extended limits only
    // with the modern layout used for our v44 callbacks; keep legacy clients
    // bounded through the original resolution arrays and callback checks.
    if (rtg_version >= 44) {
        saved->bitmap_width = board->MaxBMWidth;
        saved->bitmap_height = board->MaxBMHeight;
        board->MaxBMWidth = bitmap_width;
        board->MaxBMHeight = bitmap_height;
    }
    unsigned native = mode->pixel_bytes == 2 ? HICOLOR :
        mode->pixel_bytes == 3 ? TRUECOLOR : TRUEALPHA;
    for (unsigned i = 0; i < MAXMODES; ++i) {
        saved->horizontal[i] = board->MaxHorValue[i];
        saved->vertical[i] = board->MaxVerValue[i];
        saved->width[i] = board->MaxHorResolution[i];
        saved->height[i] = board->MaxVerResolution[i];
        saved->clocks[i] = board->PixelClockCount[i];
        // These arrays use P96 mode classes, not RGBFTYPE bit positions.
        board->MaxHorValue[i] = i == native ? 65535 : 0;
        board->MaxVerValue[i] = i == native ? 65535 : 0;
        board->MaxHorResolution[i] = i == native ? bitmap_width : 0;
        board->MaxVerResolution[i] = i == native ? bitmap_height : 0;
        board->PixelClockCount[i] = i == native ? 1 : 0;
    }
}

void restoreCardCapabilities(struct BoardInfo* board, UWORD rtg_version, const struct CardCapabilities* saved)
{
    board->Flags = saved->flags;
    board->RGBFormats = saved->formats;
    board->SoftSpriteFlags = saved->sprites;
    if (rtg_version >= 44) {
        board->MaxBMWidth = saved->bitmap_width;
        board->MaxBMHeight = saved->bitmap_height;
    }
    for (unsigned i = 0; i < MAXMODES; ++i) {
        board->MaxHorValue[i] = saved->horizontal[i];
        board->MaxVerValue[i] = saved->vertical[i];
        board->MaxHorResolution[i] = saved->width[i];
        board->MaxVerResolution[i] = saved->height[i];
        board->PixelClockCount[i] = saved->clocks[i];
    }
}
