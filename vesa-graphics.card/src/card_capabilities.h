/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <boardinfo.h>
#include <common/framebuffer.h>

// Private snapshot of the fields owned by the simple framebuffer adapter.
struct CardCapabilities {
    ULONG flags, bitmap_width, bitmap_height;
    UWORD formats, sprites;
    UWORD horizontal[MAXMODES], vertical[MAXMODES];
    UWORD width[MAXMODES], height[MAXMODES];
    ULONG clocks[MAXMODES];
};

// Mode has already passed attachCardDisplay's format and geometry checks.
void installCardCapabilities(struct BoardInfo* board, const struct FramebufferMode* mode,
    UWORD rtg_version, struct CardCapabilities* saved);
void restoreCardCapabilities(struct BoardInfo* board, UWORD rtg_version, const struct CardCapabilities* saved);
