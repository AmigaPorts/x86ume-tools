// SPDX-License-Identifier: MPL-2.0
#include "timing.h"
#include <graphics/displayinfo.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/exec.h>
#include <proto/Picasso96.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Library* P96Base;

static unsigned word(const UBYTE* data)
{
    return data[0] * 256u + data[1];
}

static ULONG longword(const UBYTE* data)
{
    return ((ULONG)word(data) << 16) | word(data + 2);
}

static void putWord(UBYTE* data, unsigned value)
{
    data[0] = value >> 8;
    data[1] = value;
}

static void putLong(UBYTE* data, ULONG value)
{
    putWord(data, value >> 16);
    putWord(data + 2, value);
}

static BOOL parseTiming(struct Timing* mode, const char* custom)
{
    if (!custom) {
        return presetTiming(mode);
    }

    // Hz,HSyncStart,HSyncEnd,HTotal,VSyncStart,VSyncEnd,VTotal,HPol,VPol
    ULONG values[7];
    for (unsigned i = 0; i < 7; ++i) {
        char* end;
        if (*custom < '0' || *custom > '9') {
            return FALSE;
        }
        unsigned long v = strtoul(custom, &end, 10);
        if (!v || v > (i ? 65535UL : 2147483647UL) || *end != ',') {
            return FALSE;
        }
        values[i] = v;
        custom = end + 1;
    }
    if (strlen(custom) != 3 || custom[1] != ',' ||
        (custom[0] != '-' && custom[0] != '+') || (custom[2] != '-' && custom[2] != '+')) {
        return FALSE;
    }
    mode->clock = values[0];
    mode->hstart = values[1];
    mode->hend = values[2];
    mode->htotal = values[3];
    mode->vstart = values[4];
    mode->vend = values[5];
    mode->vtotal = values[6];
    mode->flags = (custom[0] == '-' ? 8 : 0) | (custom[2] == '-' ? 16 : 0);
    return mode->width < mode->hstart && mode->hstart < mode->hend && mode->hend < mode->htotal &&
        mode->height < mode->vstart && mode->vstart < mode->vend && mode->vend < mode->vtotal;
}

struct Profile {
    ULONG insert, family;
    BOOL new_family;
};

static BOOL sameTiming(const UBYTE* p, const struct Timing* m)
{
    ULONG clock = longword(p + 30);
    ULONG difference = clock > m->clock ? clock - m->clock : m->clock - clock;
    // A clock already resolved by the driver can differ slightly from the modeline.
    return difference <= m->clock / 200 && p[9] == m->flags && word(p + 10) == m->htotal &&
        word(p + 12) == 0 && word(p + 14) == m->hstart - m->width && word(p + 16) == m->hend - m->hstart &&
        word(p + 20) == m->vtotal && word(p + 22) == 0 && word(p + 24) == m->vstart - m->height &&
        word(p + 26) == m->vend - m->vstart;
}

struct Board {
    const char* name;
    ULONG number, formats, memory;
};

struct Section {
    ULONG start, end;
    const char* name;
};

static const char missingSection[] = "No matching board name in settings";
static const char duplicateMode[] = "The profile already contains this timing and depth class";

static const char* selectSection(const UBYTE* data, ULONG size, const char* name, struct Section* section)
{
    if (size < 12 || memcmp(data, "FORM", 4) || longword(data + 4) != size - 8 || memcmp(data + 8, "P96S", 4)) {
        return "Expected a FORM P96S settings file";
    }
    ULONG start = 0;
    BOOL named = FALSE;
    for (ULONG off = 12; off < size;) {
        if (size - off < 8) {
            return "Truncated chunk header";
        }
        const UBYTE* tag = data + off;
        ULONG len = longword(tag + 4);
        if (len > size - off - 8 || len + (len & 1) > size - off - 8) {
            return "Truncated settings chunk";
        }
        if (!memcmp(tag, "STHD", 4)) {
            if (len < 38) {
                return "Invalid board settings header";
            }
            if (section->name && section->end == size) {
                section->end = off;
            }
            start = off;
            named = FALSE;
        } else if (!memcmp(tag, "BDNM", 4)) {
            const char* board = (const char*)tag + 8;
            if (!start || named || !memchr(board, 0, len)) {
                return "Invalid board name";
            }
            named = TRUE;
            if (*board && (!name || !strcmp(name, board))) {
                if (section->name) {
                    return "Specify a unique BOARD from the settings file";
                }
                section->name = board;
                section->start = start;
                section->end = size;
            }
        }
        off += 8 + len + (len & 1);
    }
    return section->name ? NULL : missingSection;
}

static BOOL readBoard(ULONG index, struct Board* board)
{
    board->number = index;
    struct TagItem tags[] = {
        {P96BD_BoardName, (ULONG)&board->name}, {P96BD_RGBFormats, (ULONG)&board->formats},
        {P96BD_TotalMemory, (ULONG)&board->memory}, {TAG_DONE, 0}
    };
    return p96GetBoardDataTagList(index, tags) > 0 && board->name;
}

static const char* findBoard(const char* name, struct Board* board)
{
    BOOL found = FALSE;
    for (ULONG i = 0;; ++i) {
        struct Board entry = {0};
        if (!readBoard(i, &entry)) {
            break;
        }
        if (!name || !strcmp(name, entry.name)) {
            if (found) {
                return "Select a single active board by name";
            }
            *board = entry;
            found = TRUE;
        }
    }
    return found ? NULL : "No active Picasso96 board matches the name";
}

static const char* addResolution(const UBYTE* data, const struct Section* section, const struct Board* board,
    const struct Timing* mode, unsigned depth, struct Profile* profile)
{
    BOOL used[256] = {0};
    BOOL matching = FALSE, same_timing = FALSE, occupied = FALSE;
    ULONG group = 0, current = 0;
    profile->insert = section->end;
    profile->new_family = TRUE;
    for (ULONG off = section->start; off < section->end;) {
        const UBYTE* tag = data + off;
        const UBYTE* p = tag + 8;
        ULONG len = longword(tag + 4);
        if (!memcmp(tag, "RSHD", 4)) {
            if (matching && same_timing && !occupied && profile->new_family) {
                profile->family = current;
                profile->insert = off;
                profile->new_family = FALSE;
            }
            if (len < 36) {
                return "Truncated resolution";
            }
            current = longword(p);
            unsigned index = (current >> 16) & 255;
            if ((current & 0xffff) != 0x1000 || (group && (current >> 24) != (group >> 24)) || used[index]) {
                return "Inconsistent resolution IDs";
            }
            group = current & 0xff000000;
            used[index] = TRUE;
            matching = word(p + 4) == mode->width && word(p + 6) == mode->height && word(p + 8) && (word(p + 12) & 2);
            same_timing = FALSE;
            occupied = FALSE;
        } else if (!memcmp(tag, "MIHD", 4)) {
            if (!current || len < 34) {
                return "Invalid mode header";
            }
            if (matching) {
                BOOL same_class = p[8] == depth || ((p[8] == 15 || p[8] == 16) && (depth == 15 || depth == 16));
                BOOL equivalent = sameTiming(p, mode);
                if (same_class && equivalent) {
                    return duplicateMode;
                }
                same_timing |= equivalent;
                occupied |= same_class;
            }
        }
        off += 8 + len + (len & 1);
    }
    if (matching && same_timing && !occupied && profile->new_family) {
        profile->family = current;
        profile->new_family = FALSE;
    }
    if (!group) {
        return "The source settings must contain a board display ID";
    }
    ULONG id = INVALID_ID;
    while ((id = NextDisplayInfo(id)) != (ULONG)INVALID_ID) {
        if ((id & 0xff000000) == group) {
            if (!p96GetModeIDAttr(id, P96IDA_ISP96) || p96GetModeIDAttr(id, P96IDA_BOARDNUMBER) != board->number) {
                return "Display ID range belongs to another board";
            }
            used[(id >> 16) & 255] = TRUE;
        }
    }
    if (!profile->new_family) {
        return NULL;
    }
    for (unsigned i = 0; i < 256; ++i) {
        if (!used[i]) {
            profile->family = group | ((ULONG)i << 16) | 0x1000;
            return NULL;
        }
    }
    return "All resolution IDs are in use";
}

static const char* checkBoard(const struct Board* board, const struct Timing* mode, unsigned depth)
{
    ULONG mask = depth == 8 ? RGBFF_CLUT : depth == 24 ? RGBFF_TRUECOLOR : RGBFF_TRUEALPHA;
    if (depth == 15) {
        mask = RGBFF_R5G5B5 | RGBFF_R5G5B5PC | RGBFF_B5G5R5PC;
    } else if (depth == 16) {
        mask = RGBFF_R5G6B5 | RGBFF_R5G6B5PC | RGBFF_B5G6R5PC;
    }
    if (!(board->formats & mask)) {
        return "Board does not offer the requested pixel format";
    }
    if (mode->width > board->memory / mode->height / ((depth + 7) / 8)) {
        return "Mode exceeds board memory";
    }
    return NULL;
}

static unsigned encodeMode(UBYTE* out, const struct Profile* profile, const struct Board* board,
    const struct Timing* m, unsigned depth)
{
    UBYTE* p = out;
    if (profile->new_family) {
        memcpy(p, "RSHD", 4);
        putLong(p + 4, 36);
        putLong(p + 8, profile->family);
        putWord(p + 12, m->width);
        putWord(p + 14, m->height);
        putWord(p + 16, 1);
        // P96F_PUBLIC | P96F_CHECKME asks P96 to check the family against the attached board.
        putWord(p + 20, 0x8002);
        unsigned refresh = (m->clock / m->htotal + m->vtotal / 2) / m->vtotal;
        char* name = (char*)p + 22;
        int length = snprintf(name, 22, "%s:%ux%u@%u", board->name, m->width, m->height, refresh);
        if (length >= 22) {
            // Keep the board identifiable within P96's 21-character family name.
            snprintf(name, 22, "%lu:%ux%u@%u", board->number, m->width, m->height, refresh);
        }
        p += 44;
    }
    memcpy(p, "MIHD", 4);
    putLong(p + 4, 34);
    p += 8;
    putWord(p + 2, 1);
    putWord(p + 4, m->width);
    putWord(p + 6, m->height);
    p[8] = depth;
    p[9] = m->flags;
    putWord(p + 10, m->htotal);
    putWord(p + 14, m->hstart - m->width);
    putWord(p + 16, m->hend - m->hstart);
    putWord(p + 20, m->vtotal);
    putWord(p + 24, m->vstart - m->height);
    putWord(p + 26, m->vend - m->vstart);
    putLong(p + 30, m->clock);
    return p + 34 - out;
}

static BOOL writeProfile(const char* path, const UBYTE* data, ULONG size)
{
    // Rename publishes a complete file and fails if the requested name exists.
    char* temp = malloc(strlen(path) + 24);
    if (!temp) {
        return FALSE;
    }
    strcpy(temp, path);
    sprintf((char*)FilePart(temp), "P96Modes-%08lx.tmp", (unsigned long)FindTask(NULL));
    BPTR existing = Lock(temp, ACCESS_READ);
    if (existing) {
        UnLock(existing);
        free(temp);
        return FALSE;
    }
    BPTR f = Open(temp, MODE_NEWFILE);
    BOOL ok = FALSE;
    if (f) {
        ok = Write(f, data, size) == (LONG)size;
        if (!Close(f)) {
            ok = FALSE;
        }
        if (ok) {
            ok = Rename(temp, path);
        }
        if (!ok) {
            DeleteFile(temp);
        }
    }
    free(temp);
    return ok;
}

struct Selection {
    struct Timing mode;
    unsigned refresh;
};

static unsigned refreshRate(const struct Timing* t)
{
    return (t->clock / t->htotal + t->vtotal / 2) / t->vtotal;
}

static void selectMode(const struct Timing* t, void* context)
{
    struct Selection* selection = context;
    if (!selection->mode.clock && t->width == selection->mode.width && t->height == selection->mode.height &&
        (!selection->refresh || refreshRate(t) == selection->refresh)) {
        selection->mode = *t;
    }
}

static void printTiming(const struct Timing* t, void* context)
{
    (void)context;
    printf("%ux%u %u Hz, %lu Hz pixel clock\n", t->width, t->height, refreshRate(t), (unsigned long)t->clock);
}

enum { FROM, TO, WIDTH, HEIGHT, DEPTH, BOARD, EDID, TIMING, LIST, HZ, PRESET, ALL, OPTION_COUNT };

static const char* readTimings(const LONG* args, const struct Board* board, TimingVisitor visit, void* context)
{
    const char* path = (const char*)args[EDID];
    char snapshot[128];
    if (!path) {
        if (strpbrk(board->name, ":/") || strlen(board->name) > 80) {
            return "Specify EDID=<file> for this board";
        }
        snprintf(snapshot, sizeof(snapshot), "ENV:P96-%s-%04lx.edid", board->name, board->number);
        path = snapshot;
        BPTR lock = Lock(path, ACCESS_READ);
        if (!lock) {
            return "No monitor EDID snapshot. Supply EDID=<file>, TIMING=<modeline> or PRESET";
        }
        UnLock(lock);
    }
    return visitEdid(path, visit, context);
}

struct Settings {
    UBYTE* data;
    ULONG size;
    struct Section section;
    struct Board board;
    unsigned added, existing;
    const char* error;
};

static const char* appendMode(struct Settings* settings, const struct Timing* timing, unsigned depth)
{
    struct Profile profile = {0};
    const char* error = addResolution(settings->data, &settings->section, &settings->board, timing, depth, &profile);
    if (error) {
        return error;
    }

    UBYTE chunk[86] = {0};
    unsigned count = encodeMode(chunk, &profile, &settings->board, timing, depth);
    if (settings->size > 0x7fffffffUL - count) {
        return "Settings exceed the AmigaDOS file size limit";
    }
    UBYTE* data = realloc(settings->data, settings->size + count);
    if (!data) {
        return "Cannot allocate settings buffer";
    }
    UBYTE* insertion = data + profile.insert;
    memmove(insertion + count, insertion, settings->size - profile.insert);
    memcpy(insertion, chunk, count);
    settings->size += count;
    settings->section.end += count;
    settings->data = data;
    putLong(data + 4, settings->size - 8);
    ++settings->added;
    return NULL;
}

static void addDepths(const struct Timing* timing, void* context)
{
    struct Settings* settings = context;
    // P96 derives RGB555 and RGB565 from the same HiColor mode record.
    static const unsigned depths[] = {8, 16, 15, 24, 32};
    for (unsigned i = 0; !settings->error && i < sizeof(depths) / sizeof(depths[0]); ++i) {
        unsigned depth = depths[i];
        if (checkBoard(&settings->board, timing, depth) ||
            (depth == 15 && !checkBoard(&settings->board, timing, 16))) {
            continue;
        }
        const char* error = appendMode(settings, timing, depth);
        if (error == duplicateMode) {
            ++settings->existing;
        } else {
            settings->error = error;
        }
    }
}

static const char* generateAll(const LONG* args, struct Settings* settings)
{
    if (args[WIDTH] || args[HEIGHT] || args[DEPTH] || args[PRESET] || args[TIMING] || args[HZ] ||
        (args[EDID] && !args[BOARD])) {
        return "Use ALL with the boards' monitor EDIDs, or BOARD=name EDID=file";
    }

    unsigned matched = 0;
    for (ULONG i = 0;; ++i) {
        struct Board board = {0};
        if (!readBoard(i, &board)) {
            break;
        }
        if (args[BOARD] && strcmp(board.name, (const char*)args[BOARD])) {
            continue;
        }
        settings->section = (struct Section){0};
        const char* error = selectSection(settings->data, settings->size, board.name, &settings->section);
        if (error == missingSection && !args[BOARD]) {
            continue;
        }
        if (!error) {
            error = findBoard(board.name, &settings->board);
        }
        if (error) {
            return error;
        }
        ++matched;
        settings->added = settings->existing = 0;
        error = readTimings(args, &board, addDepths, settings);
        if (error || settings->error) {
            return error ? error : settings->error;
        }
        if (!settings->added && !settings->existing) {
            return "No recognized monitor timings with board-supported formats";
        }
        printf("%s: %u mode records added, %u already present\n", board.name, settings->added, settings->existing);
    }
    return matched ? NULL : missingSection;
}

static const char* generateOne(const LONG* args, struct Settings* settings)
{
    if (!args[WIDTH] || !args[HEIGHT] || !args[DEPTH]) {
        return "Specify WIDTH HEIGHT DEPTH, or ALL";
    }
    LONG w = *(LONG*)args[WIDTH], h = *(LONG*)args[HEIGHT], d = *(LONG*)args[DEPTH];
    if (w <= 0 || w > 65535 || h <= 0 || h > 65535 || !(d == 8 || d == 15 || d == 16 || d == 24 || d == 32)) {
        return "Invalid width, height or pixel depth";
    }
    const char* error = selectSection(settings->data, settings->size, (const char*)args[BOARD], &settings->section);
    if (!error) {
        error = findBoard(settings->section.name, &settings->board);
    }
    if (error) {
        return error;
    }

    struct Timing mode = {.width = w, .height = h};
    if (args[TIMING] || args[PRESET]) {
        if (args[EDID] || args[HZ] || (args[TIMING] && args[PRESET])) {
            return "Select one timing source";
        }
        if (!parseTiming(&mode, (const char*)args[TIMING])) {
            return "Use a preset or TIMING=Hz,HSyncStart,HEnd,HTotal,VSyncStart,VEnd,VTotal,+/-,+/-";
        }
        puts("Monitor timing unverified.");
    } else {
        struct Selection selected = {.mode = mode, .refresh = args[HZ] ? *(LONG*)args[HZ] : 0};
        error = readTimings(args, &settings->board, selectMode, &selected);
        if (error || !selected.mode.clock) {
            return error ? error : "No matching progressive timing in this monitor EDID";
        }
        mode = selected.mode;
    }
    error = checkBoard(&settings->board, &mode, d);
    if (!error) {
        error = appendMode(settings, &mode, d);
    }
    if (!error) {
        printf("%s: %ldx%ld depth %ld, %lu Hz requested pixel clock\n", settings->board.name, w, h, d,
            (unsigned long)mode.clock);
    }
    return error;
}

static const char* generate(const LONG* args)
{
    if (!args[FROM] || !args[TO]) {
        return "P96Modes FROM TO {ALL | WIDTH HEIGHT DEPTH} [BOARD=name]";
    }
    BPTR f = Open((const char*)args[FROM], MODE_OLDFILE);
    if (!f) {
        return "Cannot open source settings";
    }
    UBYTE* data = NULL;
    struct FileInfoBlock fib __attribute__((aligned(4)));
    BOOL loaded = ExamineFH(f, &fib) && fib.fib_Size >= 12 && (data = malloc(fib.fib_Size)) &&
        Read(f, data, fib.fib_Size) == fib.fib_Size;
    Close(f);

    struct Settings settings = {.data = data, .size = loaded ? (ULONG)fib.fib_Size : 0};
    const char* error = !loaded ? "Cannot read source settings" :
        args[ALL] ? generateAll(args, &settings) : generateOne(args, &settings);
    if (!error && !writeProfile((const char*)args[TO], settings.data, settings.size)) {
        error = "Cannot create output; specify a new file in a writable directory";
    }
    if (!error) {
        puts("Use Picasso96Mode Test to confirm scanout.");
    }
    free(settings.data);
    return error;
}

int main(void)
{
    LONG args[OPTION_COUNT] = {0};
    struct RDArgs* rd = ReadArgs("FROM,TO,WIDTH/N,HEIGHT/N,DEPTH/N,BOARD/K,EDID/K,TIMING/K,LIST/S,HZ/K/N,PRESET/S,ALL/S",
        args, NULL);
    if (!rd) {
        PrintFault(IoErr(), "P96Modes");
        return RETURN_FAIL;
    }
    const char* error = NULL;
    if (args[LIST] && (args[ALL] || args[PRESET] || args[TIMING] || args[HZ])) {
        error = "LIST requires monitor EDID";
    } else if (args[LIST] && args[EDID]) {
        error = visitEdid((const char*)args[EDID], printTiming, NULL);
    } else if (!(P96Base = OpenLibrary("Picasso96API.library", 2))) {
        error = "Cannot open Picasso96API.library V2";
    } else if (args[LIST]) {
        struct Board board = {0};
        error = findBoard((const char*)args[BOARD], &board);
        if (!error) {
            error = readTimings(args, &board, printTiming, NULL);
        }
    } else {
        error = generate(args);
    }
    if (error) {
        printf("P96Modes: %s\n", error);
    }
    if (P96Base) {
        CloseLibrary(P96Base);
    }
    FreeArgs(rd);
    return error ? RETURN_FAIL : RETURN_OK;
}
