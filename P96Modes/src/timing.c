// SPDX-License-Identifier: MPL-2.0
#include "timing.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// Progressive VESA DMT timings, with sync positions measured from line/frame start.
static const struct Timing presets[] = {
    {640, 480, 656, 752, 800, 490, 492, 525, 25175000, 24},
    {800, 600, 840, 968, 1056, 601, 605, 628, 40000000, 0},
    {1024, 768, 1048, 1184, 1344, 771, 777, 806, 65000000, 24},
    {1280, 1024, 1328, 1440, 1688, 1025, 1028, 1066, 108000000, 0},
};

int presetTiming(struct Timing* mode)
{
    for (unsigned i = 0; i < sizeof(presets) / sizeof(presets[0]); ++i) {
        if (mode->width == presets[i].width && mode->height == presets[i].height) {
            *mode = presets[i];
            return 1;
        }
    }
    return 0;
}

static int detailedTiming(const uint8_t* d, struct Timing* mode)
{
    unsigned clock = d[0] | (unsigned)d[1] << 8;
    unsigned width = d[2] | (d[4] & 0xf0u) << 4;
    unsigned height = d[5] | (d[7] & 0xf0u) << 4;
    // Progressive, non-stereo, separate sync, without borders.
    if (!clock || !width || !height || (d[17] & 0xf9) != 0x18 || d[15] || d[16]) {
        return 0;
    }
    struct Timing t = {.width = width, .height = height, .clock = (uint32_t)clock * 10000};
    t.htotal = width + (d[3] | (d[4] & 15u) << 8);
    t.vtotal = height + (d[6] | (d[7] & 15u) << 8);
    t.hstart = width + (d[8] | (d[11] & 0xc0u) << 2);
    t.hend = t.hstart + (d[9] | (d[11] & 0x30u) << 4);
    t.vstart = height + ((d[10] >> 4) | (d[11] & 12u) << 2);
    t.vend = t.vstart + ((d[10] & 15u) | (d[11] & 3u) << 4);
    if (t.hstart <= width || t.hend <= t.hstart || t.htotal <= t.hend ||
        t.vstart <= height || t.vend <= t.vstart || t.vtotal <= t.vend) {
        return 0;
    }
    t.flags = ((d[17] & 2) ? 0 : 8) | ((d[17] & 4) ? 0 : 16);
    *mode = t;
    return 1;
}

// Common progressive CTA-861 video identification codes. Detailed descriptors
// need no table and take precedence over these standardized timings.
static const struct {
    unsigned vic;
    struct Timing mode;
} video_codes[] = {
    {1, {640, 480, 656, 752, 800, 490, 492, 525, 25175000, 24}},
    {2, {720, 480, 736, 798, 858, 489, 495, 525, 27000000, 24}},
    {3, {720, 480, 736, 798, 858, 489, 495, 525, 27000000, 24}},
    {4, {1280, 720, 1390, 1430, 1650, 725, 730, 750, 74250000, 0}},
    {16, {1920, 1080, 2008, 2052, 2200, 1084, 1089, 1125, 148500000, 0}},
    {17, {720, 576, 732, 796, 864, 581, 586, 625, 27000000, 24}},
    {18, {720, 576, 732, 796, 864, 581, 586, 625, 27000000, 24}},
    {19, {1280, 720, 1720, 1760, 1980, 725, 730, 750, 74250000, 0}},
    {31, {1920, 1080, 2448, 2492, 2640, 1084, 1089, 1125, 148500000, 0}},
    {32, {1920, 1080, 2558, 2602, 2750, 1084, 1089, 1125, 74250000, 0}},
    {33, {1920, 1080, 2448, 2492, 2640, 1084, 1089, 1125, 74250000, 0}},
    {34, {1920, 1080, 2008, 2052, 2200, 1084, 1089, 1125, 74250000, 0}},
};

static void visitStandard(const uint8_t* b, TimingVisitor visit, void* context)
{
    if (b[35] & 0x20) {
        visit(&presets[0], context);
    }
    if (b[35] & 1) {
        visit(&presets[1], context);
    }
    if (b[36] & 8) {
        visit(&presets[2], context);
    }
    for (unsigned j = 38; j < 54; j += 2) {
        if (b[j] == 1 || (b[j + 1] & 63)) {
            continue;
        }
        struct Timing t = {.width = (b[j] + 31u) * 8u};
        switch (b[j + 1] >> 6) {
            case 0: t.height = b[19] >= 3 ? t.width * 10 / 16 : t.width; break;
            case 1: t.height = t.width * 3 / 4; break;
            case 2: t.height = t.width * 4 / 5; break;
            case 3: t.height = t.width * 9 / 16; break;
        }
        if (presetTiming(&t)) {
            visit(&t, context);
        }
    }
}

const char* visitEdid(const char* path, TimingVisitor visit, void* context)
{
    static const uint8_t header[] = {0, 255, 255, 255, 255, 255, 255, 0};
    uint8_t base[128];
    FILE* f = fopen(path, "rb");
    if (!f) {
        return "Cannot open EDID file";
    }

    if (fread(base, 1, sizeof(base), f) != sizeof(base) || memcmp(base, header, sizeof(header)) ||
        base[18] != 1 || base[19] > 4) {
        fclose(f);
        return "Invalid or unsupported EDID header";
    }
    unsigned size = (1u + base[126]) * 128u;
    uint8_t* data = malloc(size);
    if (!data) {
        fclose(f);
        return "Cannot allocate EDID buffer";
    }
    memcpy(data, base, 128);
    const char* error = NULL;
    if (fread(data + 128, 1, size - 128, f) != size - 128 || fgetc(f) != EOF || ferror(f)) {
        error = "EDID length does not match its extension count";
    }
    fclose(f);

    for (unsigned off = 0; !error && off < size; off += 128) {
        const uint8_t* b = data + off;
        uint8_t sum = 0;
        for (unsigned j = 0; j < 128; ++j) {
            sum += b[j];
        }
        if (sum) {
            error = "Invalid EDID block checksum";
        } else if (off && b[0] == 2 && b[2]) {
            if (b[2] < 4 || b[2] > 127) {
                error = "Invalid CTA detailed timing offset";
            }
            for (unsigned j = 4; !error && j < b[2];) {
                j += 1 + (b[j] & 31u);
                if (j > b[2]) {
                    error = "Truncated CTA data block";
                }
            }
        }
    }

    for (unsigned off = 0; !error && off < size; off += 128) {
        const uint8_t* b = data + off;
        unsigned first = !off ? 54 : b[0] == 2 ? b[2] : 0;
        for (unsigned j = first; first && j + 18 <= 127; j += 18) {
            struct Timing t;
            if (detailedTiming(b + j, &t)) {
                visit(&t, context);
            }
        }
        if (off && b[0] == 2) {
            for (unsigned j = 4; j < first;) {
                unsigned type = b[j] >> 5;
                unsigned end = j + 1 + (b[j] & 31u);
                for (++j; j < end; ++j) {
                    if (type != 2) {
                        continue;
                    }
                    unsigned vic = b[j] >= 129 && b[j] <= 192 ? b[j] - 128u : b[j];
                    for (unsigned k = 0; k < sizeof(video_codes) / sizeof(video_codes[0]); ++k) {
                        if (video_codes[k].vic == vic) {
                            visit(&video_codes[k].mode, context);
                            break;
                        }
                    }
                }
            }
        }
    }
    if (!error) {
        visitStandard(base, visit, context);
    }
    free(data);
    return error;
}
