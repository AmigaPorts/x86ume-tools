/* SPDX-License-Identifier: MPL-2.0 */
/*
 * Run PPCVBlank 0 and PPCVBlank 360 on separate AmigaOS 3 boots with
 * powerpc.library enabled. Both runs issue the same two PPC requests.
 * The counter measures Exec VBlank callbacks on the 68k. Compare PPC
 * external and decrementer dispatches separately in the emulator trace.
 */
#include <exec/interrupts.h>
#include <hardware/intbits.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/powerpc.h>

APTR PowerPCBase;

/* Exec supplies is_Data in A1. Return zero to continue the server chain. */
extern void recordVBlank(void);
__asm__(".text\n"
        ".align 2\n"
        "_recordVBlank:\n"
        "addq.l #1,(%a1)\n"
        "moveq #0,%d0\n"
        "rts\n");

static BOOL checkPPC(ULONG input)
{
    static const ULONG increment[] __attribute__((aligned(4))) = {
        0x38630001,  /* addi r3,r3,1 */
        0x4e800020   /* blr */
    };
    struct PPCArgs args = {0};

    args.PP_Flags = PPF_LINEAR | PPF_ASYNC;
    args.PP_Code = (APTR)increment;
    args.PP_Regs[0] = input;

    CacheClearU();
    if (RunPPC(&args) != 0 || WaitForPPC(&args) != 0) {
        return FALSE;
    }

    return args.PP_Regs[0] == input + 1;
}

int main(void)
{
    LONG *count = NULL;
    struct RDArgs *options = ReadArgs("WAITS/N", (LONG *)&count, NULL);
    if (!options) {
        PrintFault(IoErr(), "PPCVBlank");
        return RETURN_FAIL;
    }

    LONG waits = count ? *count : 360;
    FreeArgs(options);
    if (waits < 0) {
        PutStr("WAITS must be non-negative.\n");
        return RETURN_FAIL;
    }

    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!GfxBase) {
        PutStr("Cannot open graphics.library 37.\n");
        return RETURN_FAIL;
    }

    PowerPCBase = OpenLibrary(POWERPCNAME, 15);
    if (!PowerPCBase) {
        PutStr("Cannot open powerpc.library 15.\n");
        CloseLibrary((struct Library *)GfxBase);
        return RETURN_FAIL;
    }

    volatile ULONG frames = 0;
    struct Interrupt server = {0};
    server.is_Node.ln_Type = NT_INTERRUPT;
    server.is_Node.ln_Name = "PPCVBlank";
    server.is_Node.ln_Pri = 5;
    server.is_Data = (APTR)&frames;
    server.is_Code = recordVBlank;

    BOOL first = checkPPC(41);
    AddIntServer(INTB_VERTB, &server);
    for (LONG i = 0; i < waits; ++i) {
        WaitTOF();
    }
    RemIntServer(INTB_VERTB, &server);
    BOOL second = checkPPC(42);

    CloseLibrary(PowerPCBase);
    CloseLibrary((struct Library *)GfxBase);
    Printf((CONST_STRPTR)"checks=%ld,%ld waits=%ld frames=%lu\n",
           (LONG)first, (LONG)second, waits, frames);

    return first && second && frames >= (ULONG)waits ? RETURN_OK : RETURN_FAIL;
}
