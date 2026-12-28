/* SPDX-License-Identifier: MPL-2.0 */
// Standard P96 card library. Resident/library layout follows VideoCore.card;
// framebuffer discovery and all PCI ownership use public Amiga resources.
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <dos/dos.h>
#include <graphics/gfxbase.h>
#include <graphics/displayinfo.h>
#include <settings.h>
#define __NOLIBBASE__
#include <proto/exec.h>
#include <proto/graphics.h>
#include "card_display.h"
#include "card_framebuffer.h"

LONG __attribute__((used, no_reorder)) _start(void) { return -1; }

struct FramebufferCard {
    struct Node node;
    struct Node owner;
    struct CardFramebuffer framebuffer;
    struct BoardInfo* board;
    struct Scanout* scanout;
    struct LibResolution* resolution;
    struct ModeInfo* mode;
    struct Library* pci;
    BOOL initialized;
};

struct FramebufferBase {
    // P96 reads the standard CardBase, including Name, beyond Library.
    struct CardBase card;
    struct List boards;
};

extern const char deviceEnd;
static const char device_name[] = "vesa-graphics.card";
static const char device_id[] = VERSION_STRING;
static const char board_name[] = "Firmware framebuffer";
static const ULONG init_table[];

const struct Resident cardResident __attribute__((used)) = {
    RTC_MATCHWORD, (struct Resident*)&cardResident, (APTR)&deviceEnd,
    // Publish the boot-ROM library before DOS loads the P96 monitor. Hardware
    // discovery and display ownership still belong to FindCard/InitCard.
    RTF_AUTOINIT | RTF_COLDSTART, 1, NT_LIBRARY, 0,
    (APTR)device_name, (APTR)device_id, (APTR)init_table
};

static struct FramebufferCard* findInstance(struct FramebufferBase* base, struct BoardInfo* board)
{
    for (struct Node* node = base->boards.lh_Head; node->ln_Succ; node = node->ln_Succ) {
        struct FramebufferCard* instance = (APTR)node;
        if (instance->board == board) { return instance; }
    }
    return NULL;
}

static BOOL releaseInstance(struct FramebufferBase* base, struct FramebufferCard* instance)
{
    struct ExecBase* SysBase = base->card.ExecBase;
    // P96 retains BoardInfo and mode pointers after InitCard. Closing the
    // library alone is not evidence that its display database released them.
    if (instance->initialized) { return FALSE; }
    if (instance->scanout) {
        if (!stopScanout(instance->scanout)) { return FALSE; }
        instance->scanout = NULL;
    }
    if (!releaseCardFramebuffer(instance->pci, &instance->framebuffer)) { return FALSE; }
    CloseLibrary(instance->pci);
    Remove(&instance->node);
    FreeMem(instance, sizeof(*instance));
    return TRUE;
}

static BOOL findCard(struct BoardInfo* board asm("a0"), struct FramebufferBase* base asm("a6"))
{
    struct ExecBase* SysBase = base->card.ExecBase;
    if (!board || findInstance(base, board)) { return FALSE; }
    APTR tree = OpenResource("devicetree.resource");
    if (!tree) { return FALSE; }
    struct Library* pci = OpenLibrary("pcie.library", 2);
    if (!pci) {
        pci = OpenLibrary("bcmpcie.library", 2);
    }

    if (!pci) { return FALSE; }
    struct FramebufferCard* instance = AllocMem(sizeof(*instance), MEMF_PUBLIC | MEMF_CLEAR);
    if (!instance) { CloseLibrary(pci); return FALSE; }
    instance->owner.ln_Name = (APTR)device_name;
    // Software render-pool policy, not a claim about physical video memory.
    // The firmware buffer remains separately owned and is never resized.
    if (!acquireCardFramebuffer(tree, pci, &instance->owner, 32UL * 1024 * 1024,
            &instance->framebuffer)) {
        FreeMem(instance, sizeof(*instance));
        CloseLibrary(pci);
        return FALSE;
    }
    instance->board = board;
    instance->pci = pci;
    board->MemoryBase = instance->framebuffer.render_memory;
    board->MemorySize = instance->framebuffer.render_size;
    board->MemorySpaceBase = board->MemoryBase;
    board->MemorySpaceSize = board->MemorySize;
    AddTail(&base->boards, &instance->node);
    return TRUE;
}

static BOOL initCard(struct BoardInfo* board asm("a0"), const char** tool_types asm("a1"),
    struct FramebufferBase* base asm("a6"))
{
    struct ExecBase* SysBase = base->card.ExecBase;
    (void)tool_types;
    struct FramebufferCard* instance = findInstance(base, board);
    if (!instance || instance->initialized || instance->scanout) { return FALSE; }
    struct Library* rtg = OpenLibrary("rtg.library", 40);
    if (!rtg) { return FALSE; }
    UWORD version = rtg->lib_Version;
    CloseLibrary(rtg);
    struct GfxBase* GfxBase = (APTR)OpenLibrary("graphics.library", 39);
    if (!GfxBase) { return FALSE; }

    // P96 settings use the 0x50000000 display family with 0x1000 marking
    // public resolutions. Pick an unused monitor family through graphics;
    // P96 adds its depth-specific IDs when installing this resolution.
    ULONG display_id = INVALID_ID;
    for (ULONG family = 0x50000000UL; family < 0x60000000UL; family += 0x10000) {
        ULONG id = INVALID_ID;
        BOOL occupied = FALSE;
        while ((id = NextDisplayInfo(id)) != (ULONG)INVALID_ID) {
            // A board may publish only a direct-color ID, leaving the base
            // CLUT ID absent. Reserve a whole unused family, not one depth.
            if ((id & 0xffff0000UL) == family) { occupied = TRUE; break; }
        }
        if (!occupied) { display_id = family | 0x1000; break; }
    }
    CloseLibrary((struct Library*)GfxBase);
    if (display_id == (ULONG)INVALID_ID ||
        board->ResolutionsList.mlh_Head != (APTR)&board->ResolutionsList.mlh_Tail) { return FALSE; }

    struct LibResolution* resolution = AllocVec(sizeof(*resolution), MEMF_PUBLIC | MEMF_CLEAR);
    struct ModeInfo* mode = AllocVec(sizeof(*mode), MEMF_PUBLIC | MEMF_CLEAR);
    if (!resolution || !mode) { FreeVec(mode); FreeVec(resolution); return FALSE; }
    // Only the copy-worker cadence is described by this mode's timing fields.
    instance->scanout = startScanout(instance->pci, &instance->framebuffer.mapping,
        &instance->framebuffer.mode, 16667);
    if (!instance->scanout) { FreeVec(mode); FreeVec(resolution); return FALSE; }
    if (!attachCardDisplay(board, instance->scanout, &instance->framebuffer.mode, version)) {
        if (stopScanout(instance->scanout)) { instance->scanout = NULL; }
        FreeVec(mode); FreeVec(resolution);
        return FALSE;
    }
    if (!describeCardMode(board, mode)) {
        detachCardDisplay(board);
        if (stopScanout(instance->scanout)) { instance->scanout = NULL; }
        FreeVec(mode); FreeVec(resolution);
        return FALSE;
    }

    board->CardBase = &base->card;
    board->ExecBase = SysBase;
    board->BoardName = (APTR)board_name;
    // No hardware-specific identity is borrowed. Assignment of a dedicated
    // BoardType remains necessary before distributing this new card driver.
    board->BoardType = BT_NoBoard;
    board->PaletteChipType = PCT_Unknown;
    board->GraphicsControllerType = GCT_Unknown;
    board->BitsPerCannon = 8;
    resolution->P96ID[0] = 'P'; resolution->P96ID[1] = '9'; resolution->P96ID[2] = '6';
    resolution->P96ID[3] = '-'; resolution->P96ID[4] = '0' + board->BoardNum; resolution->P96ID[5] = ':';
    resolution->Node.ln_Name = resolution->P96ID;
    for (unsigned i = 0; i < sizeof(board_name); ++i) { resolution->Name[i] = board_name[i]; }
    resolution->DisplayID = display_id;
    resolution->Width = mode->Width;
    resolution->Height = mode->Height;
    resolution->Flags = P96F_PUBLIC;
    resolution->BoardInfo = board;
    unsigned bytes = instance->framebuffer.mode.pixel_bytes;
    resolution->Modes[bytes == 2 ? HICOLOR : bytes == 3 ? TRUECOLOR : TRUEALPHA] = mode;
    instance->resolution = resolution;
    instance->mode = mode;
    AddTail((struct List*)&board->ResolutionsList, &resolution->Node);
    instance->initialized = TRUE;
    return TRUE;
}

static APTR openLib(ULONG version asm("d0"), struct FramebufferBase* base asm("a6"))
{
    (void)version;
    ++base->card.LibBase.lib_OpenCnt;
    base->card.LibBase.lib_Flags &= ~LIBF_DELEXP;
    return base;
}

static BPTR expungeLib(struct FramebufferBase* base asm("a6"))
{
    struct ExecBase* SysBase = base->card.ExecBase;
    base->card.LibBase.lib_Flags |= LIBF_DELEXP;
    if (base->card.LibBase.lib_OpenCnt) { return 0; }
    while (base->boards.lh_Head->ln_Succ) {
        if (!releaseInstance(base, (APTR)base->boards.lh_Head)) { return 0; }
    }
    BPTR seglist = (ULONG)base->card.SegList;
    Remove(&base->card.LibBase.lib_Node);
    ULONG negative = base->card.LibBase.lib_NegSize;
    FreeMem((UBYTE*)base - negative, negative + base->card.LibBase.lib_PosSize);
    return seglist;
}

static BPTR closeLib(struct FramebufferBase* base asm("a6"))
{
    if (base->card.LibBase.lib_OpenCnt) { --base->card.LibBase.lib_OpenCnt; }
    return base->card.LibBase.lib_Flags & LIBF_DELEXP ? expungeLib(base) : 0;
}

static ULONG reserved(void) { return 0; }

static APTR initLib(struct FramebufferBase* base asm("d0"), BPTR seglist asm("a0"),
    struct ExecBase* SysBase asm("a6"))
{
    base->card.ExecBase = SysBase;
    base->card.SegList = (__typeof__(base->card.SegList))seglist;
    base->card.Name = (APTR)board_name;
    base->boards.lh_Head = (APTR)&base->boards.lh_Tail;
    base->boards.lh_TailPred = (APTR)&base->boards.lh_Head;
    return base;
}

static const APTR functions[] = {openLib, closeLib, expungeLib, reserved, findCard, initCard, (APTR)-1};
static const ULONG init_table[] = {sizeof(struct FramebufferBase), (ULONG)functions, 0, (ULONG)initLib};
