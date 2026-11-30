// SPDX-License-Identifier: MPL-2.0
#include "timing.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// Timing data adapted from X.Org xf86EdidModes.c, revision 0ea9b595891f2f31915538192961f3404d9ca699.
// Keep its MIT notice in the distributed program.
static const char timingLicense[] __attribute__((used)) =
    "Copyright 2006 Luc Verhaegen.\n"
    "Copyright 2008 Red Hat, Inc.\n"
    "\n"
    "Permission is hereby granted, free of charge, to any person obtaining a\n"
    "copy of this software and associated documentation files (the \"Software\"),\n"
    "to deal in the Software without restriction, including without limitation\n"
    "the rights to use, copy, modify, merge, publish, distribute, sub license,\n"
    "and/or sell copies of the Software, and to permit persons to whom the\n"
    "Software is furnished to do so, subject to the following conditions:\n"
    "\n"
    "The above copyright notice and this permission notice (including the\n"
    "next paragraph) shall be included in all copies or substantial portions\n"
    "of the Software.\n"
    "\n"
    "THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR\n"
    "IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,\n"
    "FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT. IN NO EVENT SHALL\n"
    "THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER\n"
    "LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING\n"
    "FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER\n"
    "DEALINGS IN THE SOFTWARE.\n";

struct StandardTiming {
    unsigned refresh;
    struct Timing timing;
};

static const struct StandardTiming standardTimings[] = {
    {85, {640, 350, 672, 736, 832, 382, 385, 445, 31500000, 16}},
    {85, {640, 400, 672, 736, 832, 401, 404, 445, 31500000, 8}},
    {60, {640, 480, 656, 752, 800, 490, 492, 525, 25175000, 24}},
    {67, {640, 480, 704, 768, 864, 483, 486, 525, 30240000, 24}},
    {72, {640, 480, 664, 704, 832, 489, 492, 520, 31500000, 24}},
    {75, {640, 480, 656, 720, 840, 481, 484, 500, 31500000, 24}},
    {85, {640, 480, 696, 752, 832, 481, 484, 509, 36000000, 24}},
    {70, {720, 400, 738, 846, 900, 412, 414, 449, 28320000, 8}},
    {85, {720, 400, 756, 828, 936, 401, 404, 446, 35500000, 8}},
    {88, {720, 400, 738, 846, 900, 421, 423, 449, 35500000, 24}},
    {56, {800, 600, 824, 896, 1024, 601, 603, 625, 36000000, 0}},
    {60, {800, 600, 840, 968, 1056, 601, 605, 628, 40000000, 0}},
    {72, {800, 600, 856, 976, 1040, 637, 643, 666, 50000000, 0}},
    {75, {800, 600, 816, 896, 1056, 601, 604, 625, 49500000, 0}},
    {85, {800, 600, 832, 896, 1048, 601, 604, 631, 56250000, 0}},
    {75, {832, 624, 864, 928, 1152, 625, 628, 667, 57284000, 24}},
    {60, {848, 480, 864, 976, 1088, 486, 494, 517, 33750000, 0}},
    {60, {1024, 768, 1048, 1184, 1344, 771, 777, 806, 65000000, 24}},
    {70, {1024, 768, 1048, 1184, 1328, 771, 777, 806, 75000000, 24}},
    {75, {1024, 768, 1040, 1136, 1312, 769, 772, 800, 78750000, 0}},
    {85, {1024, 768, 1072, 1168, 1376, 769, 772, 808, 94500000, 0}},
    {75, {1152, 864, 1216, 1344, 1600, 865, 868, 900, 108000000, 0}},
    {75, {1152, 870, 1200, 1328, 1456, 873, 876, 915, 100000000, 0}},
    {60, {1280, 720, 1390, 1430, 1650, 725, 730, 750, 74250000, 0}},
    {60, {1280, 768, 1344, 1472, 1664, 771, 778, 798, 79500000, 8}},
    {75, {1280, 768, 1360, 1488, 1696, 771, 778, 805, 102250000, 8}},
    {85, {1280, 768, 1360, 1496, 1712, 771, 778, 809, 117500000, 8}},
    {60, {1280, 800, 1352, 1480, 1680, 803, 809, 831, 83500000, 8}},
    {75, {1280, 800, 1360, 1488, 1696, 803, 809, 838, 106500000, 8}},
    {85, {1280, 800, 1360, 1496, 1712, 803, 809, 843, 122500000, 8}},
    {60, {1280, 960, 1376, 1488, 1800, 961, 964, 1000, 108000000, 0}},
    {85, {1280, 960, 1344, 1504, 1728, 961, 964, 1011, 148500000, 0}},
    {60, {1280, 1024, 1328, 1440, 1688, 1025, 1028, 1066, 108000000, 0}},
    {75, {1280, 1024, 1296, 1440, 1688, 1025, 1028, 1066, 135000000, 0}},
    {85, {1280, 1024, 1344, 1504, 1728, 1025, 1028, 1072, 157500000, 0}},
    {60, {1360, 768, 1424, 1536, 1792, 771, 777, 795, 85500000, 0}},
    {60, {1400, 1050, 1488, 1632, 1864, 1053, 1057, 1089, 121750000, 8}},
    {75, {1400, 1050, 1504, 1648, 1896, 1053, 1057, 1099, 156000000, 8}},
    {85, {1400, 1050, 1504, 1656, 1912, 1053, 1057, 1105, 179500000, 8}},
    {60, {1440, 900, 1520, 1672, 1904, 903, 909, 934, 106500000, 8}},
    {75, {1440, 900, 1536, 1688, 1936, 903, 909, 942, 136750000, 8}},
    {85, {1440, 900, 1544, 1696, 1952, 903, 909, 948, 157000000, 8}},
    {60, {1600, 1200, 1664, 1856, 2160, 1201, 1204, 1250, 162000000, 0}},
    {65, {1600, 1200, 1664, 1856, 2160, 1201, 1204, 1250, 175500000, 0}},
    {70, {1600, 1200, 1664, 1856, 2160, 1201, 1204, 1250, 189000000, 0}},
    {75, {1600, 1200, 1664, 1856, 2160, 1201, 1204, 1250, 202500000, 0}},
    {85, {1600, 1200, 1664, 1856, 2160, 1201, 1204, 1250, 229500000, 0}},
    {60, {1680, 1050, 1784, 1960, 2240, 1053, 1059, 1089, 146250000, 8}},
    {75, {1680, 1050, 1800, 1976, 2272, 1053, 1059, 1099, 187000000, 8}},
    {85, {1680, 1050, 1808, 1984, 2288, 1053, 1059, 1105, 214750000, 8}},
    {60, {1792, 1344, 1920, 2120, 2448, 1345, 1348, 1394, 204750000, 8}},
    {75, {1792, 1344, 1888, 2104, 2456, 1345, 1348, 1417, 261000000, 8}},
    {60, {1856, 1392, 1952, 2176, 2528, 1393, 1396, 1439, 218250000, 8}},
    {75, {1856, 1392, 1984, 2208, 2560, 1393, 1396, 1500, 288000000, 8}},
    {60, {1920, 1080, 2008, 2052, 2200, 1084, 1089, 1125, 148500000, 0}},
    {60, {1920, 1200, 2056, 2256, 2592, 1203, 1209, 1245, 193250000, 8}},
    {75, {1920, 1200, 2056, 2264, 2608, 1203, 1209, 1255, 245250000, 8}},
    {85, {1920, 1200, 2064, 2272, 2624, 1203, 1209, 1262, 281250000, 8}},
    {60, {1920, 1440, 2048, 2256, 2600, 1441, 1444, 1500, 234000000, 8}},
    {75, {1920, 1440, 2064, 2288, 2640, 1441, 1444, 1500, 297000000, 8}},
    {60, {2560, 1600, 2752, 3032, 3504, 1603, 1609, 1658, 348500000, 8}},
    {75, {2560, 1600, 2768, 3048, 3536, 1603, 1609, 1672, 443250000, 8}},
    {85, {2560, 1600, 2768, 3048, 3536, 1603, 1609, 1682, 505250000, 8}},
};

static const struct Timing* lookupStandard(unsigned width, unsigned height, unsigned refresh)
{
    for (unsigned i = 0; i < sizeof(standardTimings) / sizeof(standardTimings[0]); ++i) {
        const struct StandardTiming* entry = &standardTimings[i];
        if (entry->timing.width == width && entry->timing.height == height && entry->refresh == refresh) {
            return &entry->timing;
        }
    }
    return NULL;
}

int presetTiming(struct Timing* mode)
{
    const struct Timing* found = lookupStandard(mode->width, mode->height, 60);
    if (!found) {
        return 0;
    }
    *mode = *found;
    return 1;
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

// A monitor may advertise the same timing as a DTD, established mode and standard mode.
struct TimingList {
    struct Timing* modes;
    size_t count;
    size_t capacity;
    int failed;
};

static void rememberTiming(const struct Timing* timing, void* context)
{
    struct TimingList* list = context;
    for (size_t i = 0; i < list->count; ++i) {
        const struct Timing* t = &list->modes[i];
        if (t->width == timing->width && t->height == timing->height && t->clock == timing->clock &&
            t->htotal == timing->htotal && t->vtotal == timing->vtotal && t->hstart == timing->hstart &&
            t->hend == timing->hend && t->vstart == timing->vstart && t->vend == timing->vend &&
            t->flags == timing->flags) {
            return;
        }
    }
    if (list->count == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 16;
        struct Timing* modes = realloc(list->modes, capacity * sizeof(*modes));
        if (!modes) {
            list->failed = 1;
            return;
        }
        list->modes = modes;
        list->capacity = capacity;
    }
    list->modes[list->count++] = *timing;
}

static void visitStandard(const uint8_t* b, TimingVisitor visit, void* context)
{
    // Established timing bits in EDID bytes 35, 36 and bit 7 of byte 37.
    static const unsigned established[][3] = {
        {800, 600, 60},
        {800, 600, 56},
        {640, 480, 75},
        {640, 480, 72},
        {640, 480, 67},
        {640, 480, 60},
        {720, 400, 88},
        {720, 400, 70},
        {1280, 1024, 75},
        {1024, 768, 75},
        {1024, 768, 70},
        {1024, 768, 60},
        {0, 0, 0},
        {832, 624, 75},
        {800, 600, 75},
        {800, 600, 72},
        {1152, 870, 75},
    };
    unsigned bits = b[35] | ((unsigned)b[36] << 8) | ((unsigned)(b[37] & 128) << 9);
    for (unsigned i = 0; i < sizeof(established) / sizeof(established[0]); ++i) {
        if (bits & (1UL << i)) {
            const unsigned* id = established[i];
            const struct Timing* t = lookupStandard(id[0], id[1], id[2]);
            if (t) {
                visit(t, context);
            }
        }
    }
    for (unsigned j = 38; j < 54; j += 2) {
        if (!b[j] || (b[j] == 1 && b[j + 1] == 1)) {
            continue;
        }
        struct Timing t = {.width = (b[j] + 31u) * 8u};
        switch (b[j + 1] >> 6) {
            case 0: t.height = b[19] >= 3 ? t.width * 10 / 16 : t.width; break;
            case 1: t.height = t.width * 3 / 4; break;
            case 2: t.height = t.width * 4 / 5; break;
            case 3: t.height = t.width * 9 / 16; break;
        }
        const struct Timing* found = lookupStandard(t.width, t.height, 60 + (b[j + 1] & 63));
        if (found) {
            visit(found, context);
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

    struct TimingList list = {0};
    for (unsigned off = 0; !error && off < size; off += 128) {
        const uint8_t* b = data + off;
        unsigned first = !off ? 54 : b[0] == 2 ? b[2] : 0;
        for (unsigned j = first; first && j + 18 <= 127; j += 18) {
            struct Timing t;
            if (detailedTiming(b + j, &t)) {
                rememberTiming(&t, &list);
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
                            rememberTiming(&video_codes[k].mode, &list);
                            break;
                        }
                    }
                }
            }
        }
    }
    if (!error) {
        visitStandard(base, rememberTiming, &list);
        if (list.failed) {
            error = "Cannot allocate EDID timing list";
        }
        for (size_t i = 0; !error && i < list.count; ++i) {
            visit(&list.modes[i], context);
        }
    }
    free(list.modes);
    free(data);
    return error;
}
