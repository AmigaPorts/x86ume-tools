/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <exec/types.h>

enum FramebufferFormat {
    FRAMEBUFFER_RGB565,
    FRAMEBUFFER_RGB555,
    FRAMEBUFFER_RGB888,
    FRAMEBUFFER_XRGB8888,
    FRAMEBUFFER_XBGR8888
};

struct FramebufferMode {
    ULONG address, size;
    ULONG width, height, stride;
    enum FramebufferFormat format;
    UBYTE pixel_bytes;
    BOOL little_endian;
};

// Decode one enabled simple-framebuffer child of /chosen using the public
// resource. Its reg is firmware system memory, not a PCI configuration BAR.
// A boot-graphics client may use this already-active framebuffer directly.
// A PCI card driver still obtains its device/resources through pcie.library.
// No display mode is inferred from a GPU identity or preferred EDID timing.
BOOL readFramebuffer(APTR tree_base, APTR key, struct FramebufferMode* mode);
