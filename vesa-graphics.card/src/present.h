/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "format.h"
#include "pci.h"

struct FramebufferSurface {
    const UBYTE* memory;
    ULONG size, width, height, stride;
    RGBFTYPE format;
};

// The caller owns the source for the duration of the synchronous transfer and
// retains the PCI mapping. Panning selects a source rectangle; it cannot move
// a firmware-owned scanout address. Source bytes must already match the mode.
// Reject invalid geometry/overlap before touching hardware. No hidden clipping,
// allocation, timing assumptions or GPU register programming.
BOOL presentFramebuffer(struct Library* pci_base, const struct FramebufferMapping* mapping,
    const struct FramebufferMode* mode, const struct FramebufferSurface* source, ULONG x, ULONG y);
BOOL blankFramebuffer(struct Library* pci_base, const struct FramebufferMapping* mapping,
    const struct FramebufferMode* mode);

// Side-effect-free checks, also used before retaining an asynchronous surface.
BOOL framebufferModeValid(const struct FramebufferMapping* mapping, const struct FramebufferMode* mode);
BOOL framebufferSurfaceValid(const struct FramebufferMapping* mapping,
    const struct FramebufferMode* mode, const struct FramebufferSurface* source, ULONG x, ULONG y);
