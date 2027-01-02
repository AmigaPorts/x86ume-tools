/* SPDX-License-Identifier: MPL-2.0 */
/*
 * Run PPCPaula for the register pairs only. On PiStorm with a real chipset
 * or a pistorm16 test machine, PPCPaula LIVE also samples four VBlanks.
 * The PPC code reads Paula directly and leaves acknowledgement to AmigaOS.
 */
#include <hardware/intbits.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/powerpc.h>

extern unsigned char PaulaSample[] __attribute__((aligned(4)));
#include "PaulaSample.h"

_Static_assert(sizeof(PaulaSample) && sizeof(PaulaSample) % 4 == 0, "Invalid PPC entry code");

APTR PowerPCBase;

static LONG checkLevel(ULONG base, ULONG enable, ULONG request)
{
    struct PPCArgs args = {0};

    args.PP_Flags = PPF_LINEAR | PPF_ASYNC;
    args.PP_Code = PaulaSample;
    args.PP_Regs[0] = base;
    args.PP_Regs[1] = enable;
    args.PP_Regs[2] = request;

    if (RunPPC(&args) || WaitForPPC(&args)) {
        return -2;
    }

    return args.PP_Regs[0];
}

static BOOL sampleVBlank(void)
{
    LONG result = checkLevel(0xdff000, 0, 0);
    if (result < 0) {
        PutStr(result == -1 ? "No stable VBlank sample.\n" : "PPC request failed.\n");
        return FALSE;
    }

    ULONG active = (ULONG)result >> 8;
    ULONG level = result & 255;
    Printf((CONST_STRPTR)"Live pending %04lx IPL %ld\n", active, level);

    if (!(active & INTF_VERTB)) {
        return FALSE;
    }

    // Highest numbered active source wins. Include concurrent interrupts.
    static const UBYTE levels[] = {1, 1, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 6};
    for (int i = INTB_EXTER; i >= 0; --i) {
        if (active & (1UL << i)) {
            return level == levels[i];
        }
    }

    return FALSE;
}

int main(void)
{
    static const UWORD trials[][3] = {
        // Classic 53.70 on PiStorm16. PORTS is pending while VERTB is
        // masked. Clearing PORTS leaves no enabled source. Later, VERTB
        // is enabled and pending while BLIT is still masked.
        {0x400c, 0x0028, 2}, {0x400c, 0x0020, 0}, {0x602c, 0x0060, 3},
        // Classic CD at idle, then remove VERTB and PORTS in turn.
        {0x602c, 0x0068, 3}, {0x602c, 0x0048, 2}, {0x602c, 0x0040, 0},
        {0x202c, 0x0068, 0}, // Master disabled.
        // PiStorm16 QEMU, OS3. Clearing VERTB leaves COPER at the same IPL.
        // Clearing COPER then exposes PORTS if it was also pending.
        {0x603c, 0x0078, 3}, {0x603c, 0x0058, 3}, {0x603c, 0x0048, 2},
        {0x603c, 0x0070, 3}, {0x603c, 0x0050, 3}, {0x603c, 0x0040, 0},
        {0x7fff, 0x3fff, 6}, {0x7fff, 0x1fff, 5}, {0x7fff, 0x07ff, 4},
        {0x7fff, 0x007f, 3}, {0x7fff, 0x000f, 2}, {0x7fff, 0x0007, 1},
        {0x7fff, 0x0000, 0}
    };

    LONG live = 0;
    struct RDArgs *options = ReadArgs("LIVE/S", &live, NULL);
    if (!options) {
        PrintFault(IoErr(), "PPCPaula");
        return RETURN_FAIL;
    }

    FreeArgs(options);
    PowerPCBase = OpenLibrary(POWERPCNAME, 15);
    if (!PowerPCBase) {
        PutStr("Cannot open powerpc.library 15.\n");
        return RETURN_FAIL;
    }

    CacheClearU();
    ULONG errors = 0;
    for (unsigned i = 0; i < sizeof(trials) / sizeof(trials[0]); ++i) {
        LONG level = checkLevel(0, trials[i][0], trials[i][1]);
        Printf((CONST_STRPTR)"INTENA %04lx INTREQ %04lx IPL %ld expected %ld\n",
               (ULONG)trials[i][0], (ULONG)trials[i][1], level, (ULONG)trials[i][2]);
        errors += level != trials[i][2];
    }

    if (live && !errors) {
        for (unsigned i = 0; i < 4; ++i) {
            errors += !sampleVBlank();
        }
    }

    Printf((CONST_STRPTR)"Errors %ld\n", errors);
    CloseLibrary(PowerPCBase);
    return errors ? RETURN_FAIL : RETURN_OK;
}
