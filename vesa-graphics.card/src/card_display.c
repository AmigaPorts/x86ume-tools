/* SPDX-License-Identifier: MPL-2.0 */
#include "card_display.h"
#include "card_capabilities.h"
#include <stdint.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#define __NOLIBBASE__
#include <proto/exec.h>

struct CardAllocation {
    struct CardAllocation* next;
    APTR memory;
    ULONG size;
};

struct CardDisplay {
    struct CardCapabilities capabilities;
    struct SignalSemaphore lock;
    struct Scanout* scanout;
    struct FramebufferMode mode;
    struct FramebufferSurface surface;
    struct CardAllocation* allocations;
    struct CardAllocation* selected;
    ULONG x, y;
    UWORD rtg_version;
    __typeof__(((struct BoardInfo*)0)->AllocCardMem) allocate;
    __typeof__(((struct BoardInfo*)0)->FreeCardMem) release;
    __typeof__(((struct BoardInfo*)0)->AllocCardMemAbs) allocate_absolute;
    __typeof__(((struct BoardInfo*)0)->ReInitMemory) reset;
    __typeof__(((struct BoardInfo*)0)->SetPanning) pan;
    __typeof__(((struct BoardInfo*)0)->CalculateBytesPerRow) pitch;
    __typeof__(((struct BoardInfo*)0)->CalculateMemory) address;
    __typeof__(((struct BoardInfo*)0)->GetCompatibleFormats) compatible;
    __typeof__(((struct BoardInfo*)0)->SetDisplay) display;
    __typeof__(((struct BoardInfo*)0)->WaitVerticalSync) wait_sync;
    __typeof__(((struct BoardInfo*)0)->GetVSyncState) sync_state;
    __typeof__(((struct BoardInfo*)0)->SetGC) geometry;
    __typeof__(((struct BoardInfo*)0)->SetDAC) dac;
    __typeof__(((struct BoardInfo*)0)->SetMemoryMode) memory_mode;
    __typeof__(((struct BoardInfo*)0)->SetColorArray) colors;
    __typeof__(((struct BoardInfo*)0)->SetSwitch) video_switch;
    __typeof__(((struct BoardInfo*)0)->ResolvePixelClock) resolve_clock;
    __typeof__(((struct BoardInfo*)0)->GetPixelClock) get_clock;
    __typeof__(((struct BoardInfo*)0)->SetClock) set_clock;
};

static struct CardAllocation** findAllocation(struct CardDisplay* state, APTR memory)
{
    struct CardAllocation** entry = &state->allocations;
    while (*entry && (*entry)->memory != memory) { entry = &(*entry)->next; }
    return entry;
}

static APTR allocateCardMemory(struct BoardInfo* board asm("a0"), ULONG size asm("d0"),
    BOOL force asm("d1"), BOOL system asm("d2"), ULONG pitch asm("d3"),
    struct ModeInfo* mode asm("a1"), RGBFTYPE format asm("d7"))
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    struct CardDisplay* state = (APTR)board->CardData[0];
    struct CardAllocation* entry = AllocMem(sizeof(*entry), MEMF_PUBLIC);
    if (!entry) { return NULL; }
    ObtainSemaphore(&state->lock);
    // Pass all ABI inputs through, including registers added by newer P96.
    // The old allocator ignores those registers, just as before installation.
    APTR memory = state->allocate(board, size, force, system, pitch, mode, format);
    if (memory) {
        entry->memory = memory;
        entry->size = size;
        entry->next = state->allocations;
        state->allocations = entry;
    } else { FreeMem(entry, sizeof(*entry)); }
    ReleaseSemaphore(&state->lock);
    return memory;
}

static APTR allocateCardMemoryAbsolute(struct BoardInfo* board asm("a0"), ULONG size asm("d0"),
    char* target asm("a1"))
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    struct CardDisplay* state = (APTR)board->CardData[0];
    struct CardAllocation* entry = AllocMem(sizeof(*entry), MEMF_PUBLIC);
    if (!entry) { return NULL; }
    ObtainSemaphore(&state->lock);
    APTR memory = state->allocate_absolute(board, size, target);
    if (memory) {
        entry->memory = memory;
        entry->size = size;
        entry->next = state->allocations;
        state->allocations = entry;
    } else { FreeMem(entry, sizeof(*entry)); }
    ReleaseSemaphore(&state->lock);
    return memory;
}

static BOOL freeCardMemory(struct BoardInfo* board asm("a0"), APTR memory asm("a1"))
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    struct CardDisplay* state = (APTR)board->CardData[0];
    ObtainSemaphore(&state->lock);
    struct CardAllocation* entry = *findAllocation(state, memory);
    BOOL selected = entry && entry == state->selected;
    if (selected && !selectScanout(state->scanout, NULL, 0, 0)) {
        ReleaseSemaphore(&state->lock);
        return FALSE;
    }
    BOOL result = state->release(board, memory);
    if (result && entry) {
        // The delegated callback may reenter the card while migrating memory.
        // Preserve a newly selected surface and locate the current list link.
        if (state->selected == entry) { state->selected = NULL; }
        struct CardAllocation** link = findAllocation(state, memory);
        if (*link == entry) {
            *link = entry->next;
            FreeMem(entry, sizeof(*entry));
        }
    } else if (selected && state->selected == entry) {
        selectScanout(state->scanout, &state->surface, state->x, state->y);
    }
    ReleaseSemaphore(&state->lock);
    return result;
}

static void resetCardMemory(struct BoardInfo* board asm("a0"), RGBFTYPE format asm("d0"))
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    struct CardDisplay* state = (APTR)board->CardData[0];
    ObtainSemaphore(&state->lock);
    selectScanout(state->scanout, NULL, 0, 0);
    state->selected = NULL;
    state->reset(board, format);
    while (state->allocations) {
        struct CardAllocation* entry = state->allocations;
        state->allocations = entry->next;
        FreeMem(entry, sizeof(*entry));
    }
    ReleaseSemaphore(&state->lock);
}

static UWORD calculatePitch(struct BoardInfo* board asm("a0"), UWORD width asm("d0"),
    UWORD height asm("d1"), struct ModeInfo* mode asm("a1"), RGBFTYPE format asm("d7"))
{
    (void)height; (void)mode;
    struct CardDisplay* state = (APTR)board->CardData[0];
    if (format != framebufferFormat(&state->mode)) { return 0; }
    // A longword-aligned RAM row is suitable for the P96 CPU drawing routines.
    // Physical scanout pitch is independent and retained by presentFramebuffer.
    ULONG pitch = ((ULONG)width * state->mode.pixel_bytes + 3) & ~3UL;
    return pitch <= 0xffff ? pitch : 0;
}

static void panCardDisplay(struct BoardInfo* board asm("a0"), UBYTE* memory asm("a1"),
    UWORD width asm("d0"), UWORD height asm("d3"), WORD x asm("d1"), WORD y asm("d2"),
    RGBFTYPE format asm("d7"))
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    struct CardDisplay* state = (APTR)board->CardData[0];
    ObtainSemaphore(&state->lock);
    struct CardAllocation* entry = *findAllocation(state, memory);
    ULONG pitch = calculatePitch(board, width, 0, NULL, format);
    ULONG address = (ULONG)memory;
    ULONG pool = (ULONG)board->MemoryBase;
    if (entry && pitch && x >= 0 && y >= 0 && address >= pool &&
        address - pool < board->MemorySize && entry->size <= board->MemorySize - (address - pool)) {
        // Before rtg.library 44, D3 has no defined height. Bound the surface by
        // its actual allocation instead; never infer storage from a screen size.
        struct FramebufferSurface surface;
        surface.memory = memory;
        surface.size = entry->size;
        surface.width = width;
        surface.height = state->rtg_version >= 44 ? height : entry->size / pitch;
        surface.stride = pitch;
        surface.format = format;
        if (selectScanout(state->scanout, &surface, x, y)) {
            state->selected = entry;
            state->surface = surface;
            state->x = x;
            state->y = y;
            board->XOffset = x;
            board->YOffset = y;
        }
    }
    ReleaseSemaphore(&state->lock);
}

static APTR calculateAddressLegacy(struct BoardInfo* board asm("a0"), APTR memory asm("a1"),
    struct RenderInfo* render asm("d0"), RGBFTYPE format asm("d7"))
{
    (void)board;
    (void)render;
    (void)format;

    // The render pool is ordinary guest RAM with one aperture, no byte swapping.
    return memory;
}

// Newer Picasso96 SDKs pass an extra word in D1.
static APTR calculateAddressWithD1(struct BoardInfo* board asm("a0"), APTR memory asm("a1"),
    struct RenderInfo* render asm("d0"), UWORD extra asm("d1"), RGBFTYPE format asm("d7"))
{
    (void)extra;
    return calculateAddressLegacy(board, memory, render, format);
}

static __typeof__(((struct BoardInfo*)0)->CalculateMemory) const calculateAddress =
    _Generic(((struct BoardInfo*)0)->CalculateMemory,
        __typeof__(&calculateAddressLegacy): calculateAddressLegacy,
        __typeof__(&calculateAddressWithD1): calculateAddressWithD1);

static ULONG compatibleFormats(struct BoardInfo* board asm("a0"), RGBFTYPE format asm("d7"))
{
    struct CardDisplay* state = (APTR)board->CardData[0];
    return format == framebufferFormat(&state->mode) ? 1UL << format : 0;
}

static BOOL setCardDisplay(struct BoardInfo* board asm("a0"), BOOL enabled asm("d0"))
{
    struct CardDisplay* state = (APTR)board->CardData[0];
    return displayScanout(state->scanout, enabled);
}

static void waitCardSync(struct BoardInfo* board asm("a0"), BOOL end asm("d0"))
{
    if (!end) {
        struct CardDisplay* state = (APTR)board->CardData[0];
        waitScanout(state->scanout);
    }
}

static BOOL cardSyncState(struct BoardInfo* board asm("a0"), BOOL expected asm("d0"))
{
    (void)board;
    // Documented P96 result when there is no hardware retrace indicator.
    return expected;
}

static void setCardGeometry(struct BoardInfo* board asm("a0"), struct ModeInfo* mode asm("a1"),
    BOOL border asm("d0"))
{
    struct CardDisplay* state = (APTR)board->CardData[0];
    UBYTE depth = state->mode.pixel_bytes * 8;
    // The caller publishes only the firmware-sized, direct-color mode. There
    // is no firmware mode-setting service available after boot. Timing fields
    // are neither inferred here nor applied to display registers.
    if (mode && mode->Width == state->mode.width && mode->Height == state->mode.height &&
        (mode->Depth == depth || (state->mode.format == FRAMEBUFFER_RGB555 && mode->Depth == 15)) &&
        !(mode->Flags & ~(GMF_HPOLARITY | GMF_VPOLARITY))) {
        board->ModeInfo = mode;
        board->Border = border;
    }
}

static void setCardDAC(struct BoardInfo* board asm("a0"), UWORD part asm("d0"), RGBFTYPE format asm("d7"))
{
    struct CardDisplay* state = (APTR)board->CardData[0];
    // D0 was not defined by older interfaces. This card has no split-screen
    // DAC, so it must not inspect that register even with newer rtg.library.
    (void)part;
    if (format == framebufferFormat(&state->mode)) { board->RGBFormat = format; }
}

static void setCardMemoryMode(struct BoardInfo* board asm("a0"), RGBFTYPE format asm("d7"))
{
    // One ordinary RAM aperture, with no planar or byte-switched mappings.
    // P96 requires preservation of every register in this callback.
    (void)board; (void)format;
}

static void setCardColors(struct BoardInfo* board asm("a0"), UWORD first asm("d0"), UWORD count asm("d1"))
{
    // Direct-color pixels do not use a hardware CLUT. P96 owns the software
    // palette already stored in BoardInfo; no palette or gamma ramp is changed.
    (void)board; (void)first; (void)count;
}

static BOOL setCardSwitch(struct BoardInfo* board asm("a0"), BOOL enabled asm("d0"))
{
    struct CardDisplay* state = (APTR)board->CardData[0];

    // Native graphics shares this firmware framebuffer. P96's normal switch
    // callback transfers output ownership; SetDisplay only controls blanking.
    return switchScanout(state->scanout, enabled);
}

static ULONG getCardClock(struct BoardInfo* board asm("a0"), struct ModeInfo* mode asm("a1"),
    ULONG index asm("d0"), RGBFTYPE format asm("d7"))
{
    struct CardDisplay* state = (APTR)board->CardData[0];
    if (index || !mode || format != framebufferFormat(&state->mode) ||
        !mode->HorTotal || !mode->VerTotal) { return 0; }
    // Only this simple framebuffer uses software update timing. These totals
    // describe P96 metadata, not the physical monitor or a programmable PLL.
    // Round to the nearest Hz without losing fractional update rates.
    ULONG interval = scanoutInterval(state->scanout);
    uint64_t numerator = (uint64_t)mode->HorTotal * mode->VerTotal * 1000000 + interval / 2;
    ULONG low = numerator, high = numerator >> 32;
    if (high >= interval) { return 0; }
    // 68020+ provides a 64/32 unsigned divide. The bound above guarantees the
    // quotient fits and avoids the overflow case; startScanout excludes zero.
    __asm__("divu.l %2,%1:%0" : "+d"(low), "+d"(high) : "d"(interval) : "cc");
    return low;
}

static LONG resolveCardClock(struct BoardInfo* board asm("a0"), struct ModeInfo* mode asm("a1"),
    ULONG requested asm("d0"), RGBFTYPE format asm("d7"))
{
    (void)requested;
    ULONG clock = getCardClock(board, mode, 0, format);
    if (!clock) { return -1; }
    mode->PixelClock = clock;
    mode->pll1.Clock = 0;
    mode->pll2.ClockDivide = 1;
    return 0;
}

static void setCardClock(struct BoardInfo* board asm("a0"))
{
    // The bootloader's physical clock is retained. ResolvePixelClock describes
    // the worker's fixed software cadence; selecting it changes no hardware.
    (void)board;
}

BOOL describeCardMode(struct BoardInfo* board, struct ModeInfo* mode)
{
    if (!board || !board->CardData[0] || !mode || mode == board->ModeInfo) { return FALSE; }
    struct CardDisplay* state = (APTR)board->CardData[0];
    struct ModeInfo result = {0};
    result.Active = TRUE;
    result.Width = state->mode.width;
    result.Height = state->mode.height;
    result.Depth = state->mode.pixel_bytes * 8;
    // There is no software blanking interval or sync pulse between copies.
    // These are logical frame totals for the approved software cadence, not
    // invented monitor porches. The physical boot mode remains untouched.
    result.HorTotal = result.HorSyncStart = result.Width;
    result.VerTotal = result.VerSyncStart = result.Height;
    if (resolveCardClock(board, &result, 0, framebufferFormat(&state->mode)) < 0) { return FALSE; }
    *mode = result;
    return TRUE;
}

BOOL attachCardDisplay(struct BoardInfo* board, struct Scanout* scanout,
    const struct FramebufferMode* mode, UWORD rtg_version)
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    if (!board || !scanout || !mode || !board->MemoryBase || !board->MemorySize ||
        board->MemorySize - 1 > ~0UL - (ULONG)board->MemoryBase ||
        board->CardData[0] || !board->AllocCardMem || !board->FreeCardMem ||
        !mode->width || mode->width > 0xffff || !mode->height || mode->height > 0xffff ||
        framebufferFormat(mode) == RGBFB_NONE ||
        ((mode->width * mode->pixel_bytes + 3) & ~3UL) > 0xffff) { return FALSE; }
    struct CardDisplay* state = AllocMem(sizeof(*state), MEMF_PUBLIC | MEMF_CLEAR);
    if (!state) { return FALSE; }
    state->scanout = scanout;
    state->mode = *mode;
    state->rtg_version = rtg_version;
    InitSemaphore(&state->lock);
    state->allocate = board->AllocCardMem;
    state->release = board->FreeCardMem;
    state->pan = board->SetPanning;
    state->pitch = board->CalculateBytesPerRow;
    state->address = board->CalculateMemory;
    state->compatible = board->GetCompatibleFormats;
    state->display = board->SetDisplay;
    state->wait_sync = board->WaitVerticalSync;
    state->sync_state = board->GetVSyncState;
    state->geometry = board->SetGC;
    state->dac = board->SetDAC;
    state->memory_mode = board->SetMemoryMode;
    state->colors = board->SetColorArray;
    state->video_switch = board->SetSwitch;
    state->resolve_clock = board->ResolvePixelClock;
    state->get_clock = board->GetPixelClock;
    state->set_clock = board->SetClock;
    if (rtg_version >= 42) {
        state->allocate_absolute = board->AllocCardMemAbs;
        state->reset = board->ReInitMemory;
        if (state->allocate_absolute) { board->AllocCardMemAbs = allocateCardMemoryAbsolute; }
        if (state->reset) { board->ReInitMemory = resetCardMemory; }
    }
    board->CardData[0] = (ULONG)state;
    board->AllocCardMem = allocateCardMemory;
    board->FreeCardMem = freeCardMemory;
    board->SetPanning = panCardDisplay;
    board->CalculateBytesPerRow = calculatePitch;
    board->CalculateMemory = calculateAddress;
    board->GetCompatibleFormats = compatibleFormats;
    board->SetDisplay = setCardDisplay;
    board->WaitVerticalSync = waitCardSync;
    board->GetVSyncState = cardSyncState;
    board->SetGC = setCardGeometry;
    board->SetDAC = setCardDAC;
    board->SetMemoryMode = setCardMemoryMode;
    board->SetColorArray = setCardColors;
    board->SetSwitch = setCardSwitch;
    board->ResolvePixelClock = resolveCardClock;
    board->GetPixelClock = getCardClock;
    board->SetClock = setCardClock;
    installCardCapabilities(board, mode, rtg_version, &state->capabilities);
    return TRUE;
}

BOOL detachCardDisplay(struct BoardInfo* board)
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    if (!board || !board->CardData[0]) { return FALSE; }
    struct CardDisplay* state = (APTR)board->CardData[0];
    ObtainSemaphore(&state->lock);
    // Do not overwrite a later callback owner or free state it may still chain
    // through. Normal cleanup runs while this card still owns its hooks.
    if (state->allocations || board->AllocCardMem != allocateCardMemory || board->FreeCardMem != freeCardMemory ||
        board->SetPanning != panCardDisplay || board->CalculateBytesPerRow != calculatePitch ||
        board->CalculateMemory != calculateAddress || board->GetCompatibleFormats != compatibleFormats ||
        board->SetDisplay != setCardDisplay || board->WaitVerticalSync != waitCardSync ||
        board->GetVSyncState != cardSyncState || (state->rtg_version >= 42 &&
            (board->AllocCardMemAbs != (state->allocate_absolute ? allocateCardMemoryAbsolute : NULL) ||
             board->ReInitMemory != (state->reset ? resetCardMemory : NULL))) ||
        board->SetGC != setCardGeometry || board->SetDAC != setCardDAC ||
        board->SetMemoryMode != setCardMemoryMode || board->SetColorArray != setCardColors ||
        board->SetSwitch != setCardSwitch || board->ResolvePixelClock != resolveCardClock ||
        board->GetPixelClock != getCardClock || board->SetClock != setCardClock ||
        !selectScanout(state->scanout, NULL, 0, 0)) {
        ReleaseSemaphore(&state->lock);
        return FALSE;
    }
    board->AllocCardMem = state->allocate;
    board->FreeCardMem = state->release;
    board->SetPanning = state->pan;
    board->CalculateBytesPerRow = state->pitch;
    board->CalculateMemory = state->address;
    board->GetCompatibleFormats = state->compatible;
    board->SetDisplay = state->display;
    board->WaitVerticalSync = state->wait_sync;
    board->GetVSyncState = state->sync_state;
    board->SetGC = state->geometry;
    board->SetDAC = state->dac;
    board->SetMemoryMode = state->memory_mode;
    board->SetColorArray = state->colors;
    board->SetSwitch = state->video_switch;
    board->ResolvePixelClock = state->resolve_clock;
    board->GetPixelClock = state->get_clock;
    board->SetClock = state->set_clock;
    restoreCardCapabilities(board, state->rtg_version, &state->capabilities);
    if (state->rtg_version >= 42) {
        board->AllocCardMemAbs = state->allocate_absolute;
        board->ReInitMemory = state->reset;
    }
    board->CardData[0] = 0;
    ReleaseSemaphore(&state->lock);
    FreeMem(state, sizeof(*state));
    return TRUE;
}
