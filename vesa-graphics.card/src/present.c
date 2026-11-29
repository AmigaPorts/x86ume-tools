/* SPDX-License-Identifier: MPL-2.0 */
#include "present.h"
#include <stdint.h>
#define __NOLIBBASE__
#include <proto/pcie.h>

BOOL framebufferModeValid(const struct FramebufferMapping* mapping, const struct FramebufferMode* mode)
{
    if (!mapping || !mode || !mapping->device || !mapping->owner || !mapping->memory ||
        (uintptr_t)mapping->memory != mode->address || !mode->width || !mode->height ||
        framebufferFormat(mode) == RGBFB_NONE) { return FALSE; }
    ULONG row_bytes = mode->width * mode->pixel_bytes;
    return mode->width <= UINT32_MAX / mode->pixel_bytes && row_bytes <= mode->stride &&
        mode->height <= UINT32_MAX / mode->stride && mode->stride * mode->height <= mode->size &&
        mode->size && mode->size - 1 <= UINT32_MAX - mode->address;
}

BOOL framebufferSurfaceValid(const struct FramebufferMapping* mapping,
    const struct FramebufferMode* mode, const struct FramebufferSurface* source, ULONG x, ULONG y)
{
    if (!framebufferModeValid(mapping, mode) || !source || !source->memory ||
        source->format != framebufferFormat(mode) || source->width > UINT32_MAX / mode->pixel_bytes ||
        source->stride < source->width * mode->pixel_bytes ||
        x > source->width || mode->width > source->width - x ||
        y > source->height || mode->height > source->height - y) { return FALSE; }
    // Check the complete source surface before computing any row pointers.
    // Reject framebuffer aliases: each scanout row is an independent PCI copy,
    // and overlapping panning would destroy source pixels.
    if (!source->stride || source->height > UINT32_MAX / source->stride ||
        source->height * source->stride > source->size || !source->size ||
        (uintptr_t)source->memory > UINT32_MAX || source->size - 1 > UINT32_MAX - (uintptr_t)source->memory) {
        return FALSE;
    }
    ULONG source_address = (ULONG)(uintptr_t)source->memory;
    if (source_address <= mode->address ? mode->address - source_address < source->size :
        source_address - mode->address < mode->size) { return FALSE; }
    return TRUE;
}

BOOL presentFramebuffer(struct Library* PCIEBase, const struct FramebufferMapping* mapping,
    const struct FramebufferMode* mode, const struct FramebufferSurface* source, ULONG x, ULONG y)
{
    if (!PCIEBase || !framebufferSurfaceValid(mapping, mode, source, x, y)) { return FALSE; }
    const UBYTE* row = source->memory + y * source->stride + x * mode->pixel_bytes;
    UBYTE* target = mapping->memory;
    ULONG row_bytes = mode->width * mode->pixel_bytes;
    for (ULONG line = 0; line < mode->height; ++line) {
        host_to_pcicpy((APTR)row, target, row_bytes);
        if (line + 1 < mode->height) { row += source->stride; target += mode->stride; }
    }
    return TRUE;
}

BOOL blankFramebuffer(struct Library* PCIEBase, const struct FramebufferMapping* mapping,
    const struct FramebufferMode* mode)
{
    if (!PCIEBase || !framebufferModeValid(mapping, mode)) { return FALSE; }
    static const UBYTE black[256] = {0};
    UBYTE* target = mapping->memory;
    ULONG row_bytes = mode->width * mode->pixel_bytes;
    for (ULONG line = 0; line < mode->height; ++line) {
        for (ULONG offset = 0; offset < row_bytes;) {
            ULONG length = row_bytes - offset;
            if (length > sizeof(black)) { length = sizeof(black); }
            host_to_pcicpy((APTR)black, target + offset, length);
            offset += length;
        }
        if (line + 1 < mode->height) { target += mode->stride; }
    }
    return TRUE;
}
