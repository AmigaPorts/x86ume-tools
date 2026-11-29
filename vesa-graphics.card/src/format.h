/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <common/framebuffer.h>
#include <libraries/Picasso96.h>

// Describe the exact bytes in the firmware framebuffer using the existing
// P96 SDK. No conversion, palette mode or additional display mode is implied.
// RGBFB_NONE signals unsupported input here; it never advertises planar video.
RGBFTYPE framebufferFormat(const struct FramebufferMode* mode);
