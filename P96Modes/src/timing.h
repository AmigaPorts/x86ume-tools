// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <stdint.h>

struct Timing {
    unsigned width, height, hstart, hend, htotal, vstart, vend, vtotal;
    uint32_t clock;
    unsigned flags;
};

int presetTiming(struct Timing* mode);
typedef void (*TimingVisitor)(const struct Timing* mode, void* context);
const char* visitEdid(const char* path, TimingVisitor visit, void* context);
