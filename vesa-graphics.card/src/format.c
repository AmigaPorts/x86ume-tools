/* SPDX-License-Identifier: MPL-2.0 */
#include "format.h"

RGBFTYPE framebufferFormat(const struct FramebufferMode* mode)
{
    if (!mode) { return RGBFB_NONE; }
    switch (mode->format) {
        case FRAMEBUFFER_RGB565:
            if (mode->pixel_bytes != 2) { break; }
            return mode->little_endian ? RGBFB_R5G6B5PC : RGBFB_R5G6B5;
        case FRAMEBUFFER_RGB555:
            if (mode->pixel_bytes != 2) { break; }
            return mode->little_endian ? RGBFB_R5G5B5PC : RGBFB_R5G5B5;
        case FRAMEBUFFER_RGB888:
            if (mode->pixel_bytes != 3) { break; }
            return mode->little_endian ? RGBFB_B8G8R8 : RGBFB_R8G8B8;
        case FRAMEBUFFER_XRGB8888:
            if (mode->pixel_bytes != 4) { break; }
            return mode->little_endian ? RGBFB_B8G8R8A8 : RGBFB_A8R8G8B8;
        case FRAMEBUFFER_XBGR8888:
            if (mode->pixel_bytes != 4) { break; }
            return mode->little_endian ? RGBFB_R8G8B8A8 : RGBFB_A8B8G8R8;
    }
    return RGBFB_NONE;
}
