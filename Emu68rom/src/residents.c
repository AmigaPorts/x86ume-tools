/* SPDX-License-Identifier: MPL-2.0 */
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <libraries/configvars.h>
#include <libraries/configregs.h>
#include <stddef.h>
#define __NOLIBBASE__
#include <proto/exec.h>
#include <proto/expansion.h>
#include "modules.h"

static BOOL initializeResources(struct ConfigDev* board, const UBYTE* end, BYTE priority, struct ExecBase* SysBase)
{
    struct Library* ExpansionBase = OpenLibrary("expansion.library", 0);

    if (!ExpansionBase) {
        return FALSE;
    }

    struct CurrentBinding previous;
    struct CurrentBinding binding = {0};
    const UBYTE* start = board->cd_BoardAddr;
    BOOL success = TRUE;
    UBYTE configme = board->cd_Flags & CDF_CONFIGME;

    ObtainConfigBinding();
    GetCurrentBinding(&previous, sizeof(previous));
    binding.cb_ConfigDev = board;
    SetCurrentBinding(&binding, sizeof(binding));

    // Board resources precede the OS Residents that consume them. Their
    // initializers retain the same binding contract as the later ROM scan.
    for (const UBYTE* cursor = start + MODULE_OFFSET + sizeof(ULONG);
         cursor + sizeof(struct Resident) <= end; cursor += 2) {
        const struct Resident* resident = (APTR)cursor;

        if (resident->rt_MatchWord != RTC_MATCHWORD || resident->rt_MatchTag != resident) {
            continue;
        }

        if (resident->rt_Type == NT_RESOURCE && resident->rt_Pri >= priority &&
            (resident->rt_Flags & RTF_COLDSTART) && !OpenResource(resident->rt_Name)) {
            if (!InitResident(resident, NULL)) {
                success = FALSE;
                break;
            }
        }

        if ((const UBYTE*)resident->rt_EndSkip > cursor &&
            (const UBYTE*)resident->rt_EndSkip <= end) {
            cursor = (const UBYTE*)resident->rt_EndSkip - 2;
        }
    }

    // A resource may claim its board. Other modules still need the board's
    // normal ROM initializer, so preserve its pending configuration flag.
    board->cd_Flags = (board->cd_Flags & ~CDF_CONFIGME) | configme;
    SetCurrentBinding(&previous, sizeof(previous));
    ReleaseConfigBinding();
    CloseLibrary(ExpansionBase);

    return success;
}

// Exec must be able to scan names before expansion configures the board again.
// Preserve descriptors only; module code and data continue to live in the ROM.
struct BoardResidents {
    struct MemList memory;
    struct Resident marker;
    ULONG serial;
    UWORD manufacturer;
    UBYTE product;
    ULONG count;
};

static const char residentName[] = "Emu68 board residents";
static const char residentId[] = "Emu68 board residents 1.0";

static BOOL sameName(const char* first, const char* second)
{
    while (*first && *first == *second) {
        ++first;
        ++second;
    }

    return *first == *second;
}

static ULONG stringSize(const char* text, const UBYTE* start, const UBYTE* end)
{
    if ((const UBYTE*)text < start || (const UBYTE*)text >= end) {
        return 0;
    }

    const char* position = text;

    while ((const UBYTE*)position < end) {
        if (!*position++) {
            return position - text;
        }
    }

    return 0;
}

static const struct Resident* nextResident(const UBYTE** cursor, const UBYTE* start,
    const UBYTE* end, BYTE diagnostic_priority)
{
    while (*cursor + sizeof(struct Resident) <= end) {
        const struct Resident* resident = (APTR)*cursor;
        *cursor += 2;

        if (resident->rt_MatchWord != RTC_MATCHWORD || resident->rt_MatchTag != resident ||
            resident->rt_Pri >= diagnostic_priority ||
            !stringSize(resident->rt_Name, start, end) ||
            !stringSize(resident->rt_IdString, start, end)) {
            continue;
        }

        if ((const UBYTE*)resident->rt_EndSkip >= *cursor &&
            (const UBYTE*)resident->rt_EndSkip <= end) {
            *cursor = resident->rt_EndSkip;
        }

        return resident;
    }

    return NULL;
}

BOOL publishResidents(struct ConfigDev* board asm("a3"), struct ExecBase* SysBase asm("a6"))
{
    // This is the public motherboard diagnostic Resident, not a ROM address.
    // Only modules scheduled after board configuration can execute in its ROM.
    const struct Resident* diagnostic = FindResident("diag init\r\n");

    if (!diagnostic) {
        return FALSE;
    }

    const UBYTE* start = board->cd_BoardAddr;
    const UBYTE* end = moduleEnd(board);
    if (!end) {
        return FALSE;
    }

    const UBYTE* cursor = start + MODULE_OFFSET + sizeof(ULONG);
    const struct Resident* resident;
    const struct Resident* marker = FindResident((STRPTR)residentName);

    if (marker) {
        struct BoardResidents* saved = (APTR)((UBYTE*)marker - offsetof(struct BoardResidents, marker));

        if (saved->manufacturer != board->cd_Rom.er_Manufacturer ||
            saved->product != board->cd_Rom.er_Product || saved->serial != board->cd_Rom.er_SerialNumber) {
            return FALSE;
        }

        struct Resident* entries = (APTR)(saved + 1);
        ULONG count = 0;

        while ((resident = nextResident(&cursor, start, end, diagnostic->rt_Pri))) {
            if (count >= saved->count || !sameName(entries[count].rt_Name, resident->rt_Name) ||
                entries[count].rt_Version != resident->rt_Version ||
                entries[count].rt_Flags != resident->rt_Flags || entries[count].rt_Pri != resident->rt_Pri) {
                return FALSE;
            }

            // AutoConfig may assign a different address on this boot.
            entries[count++].rt_Init = resident->rt_Init;
        }

        SysBase->KickCheckSum = (APTR)SumKickData();
        return count == saved->count && initializeResources(board, end, diagnostic->rt_Pri, SysBase);
    }

    ULONG count = 0;
    ULONG strings = sizeof(residentName) + sizeof(residentId);

    while ((resident = nextResident(&cursor, start, end, diagnostic->rt_Pri))) {
        ++count;
        strings += stringSize(resident->rt_Name, start, end) + stringSize(resident->rt_IdString, start, end);
    }

    if (!count) {
        return initializeResources(board, end, diagnostic->rt_Pri, SysBase);
    }

    ULONG size = sizeof(struct BoardResidents) + count * sizeof(struct Resident) +
        (count + 2) * sizeof(ULONG) + strings;
    struct BoardResidents* saved = AllocMem(size, MEMF_KICK | MEMF_PUBLIC | MEMF_CLEAR | MEMF_REVERSE);

    if (!saved) {
        return FALSE;
    }

    saved->memory.ml_NumEntries = 1;
    saved->memory.ml_ME[0].me_Addr = saved;
    saved->memory.ml_ME[0].me_Length = size;
    saved->manufacturer = board->cd_Rom.er_Manufacturer;
    saved->product = board->cd_Rom.er_Product;
    saved->serial = board->cd_Rom.er_SerialNumber;
    saved->count = count;

    struct Resident* entries = (APTR)(saved + 1);
    ULONG* tags = (APTR)(entries + count);
    char* text = (APTR)(tags + count + 2);

    saved->marker.rt_MatchWord = RTC_MATCHWORD;
    saved->marker.rt_MatchTag = &saved->marker;
    saved->marker.rt_EndSkip = (UBYTE*)saved + size;
    saved->marker.rt_Version = 1;
    saved->marker.rt_Type = NT_UNKNOWN;
    saved->marker.rt_Name = text;
    CopyMem((APTR)residentName, text, sizeof(residentName));
    text += sizeof(residentName);
    saved->marker.rt_IdString = text;
    CopyMem((APTR)residentId, text, sizeof(residentId));
    text += sizeof(residentId);
    tags[0] = (ULONG)&saved->marker;

    cursor = start + MODULE_OFFSET + sizeof(ULONG);
    count = 0;

    while ((resident = nextResident(&cursor, start, end, diagnostic->rt_Pri))) {
        struct Resident* entry = &entries[count];
        *entry = *resident;
        entry->rt_MatchTag = entry;
        entry->rt_EndSkip = entry + 1;
        entry->rt_Name = text;
        ULONG length = stringSize(resident->rt_Name, start, end);
        CopyMem(resident->rt_Name, text, length);
        text += length;
        entry->rt_IdString = text;
        length = stringSize(resident->rt_IdString, start, end);
        CopyMem(resident->rt_IdString, text, length);
        text += length;
        tags[++count] = (ULONG)entry;
    }

    Forbid();
    saved->memory.ml_Node.ln_Succ = (APTR)SysBase->KickMemPtr;
    tags[count + 1] = SysBase->KickTagPtr ? (ULONG)SysBase->KickTagPtr | 0x80000000UL : 0;
    SysBase->KickMemPtr = &saved->memory;
    SysBase->KickTagPtr = (APTR)tags;
    SysBase->KickCheckSum = (APTR)SumKickData();
    CacheClearU();
    Permit();
    ColdReboot();

    return FALSE;
}
