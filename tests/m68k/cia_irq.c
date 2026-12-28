/* SPDX-License-Identifier: MPL-2.0 */
// Exercise the PC CIA resources through the public NDK calls on AmigaOS 3.
#include <exec/execbase.h>
#include <dos/dosextens.h>
#include <hardware/cia.h>
#include <resources/cia.h>
#define __NOLIBBASE__
#include <proto/cia.h>
#include <proto/dos.h>
#include <proto/exec.h>

struct Source {
    struct Library* resource;
    struct Interrupt vector;
    struct Source* peer;
    WORD bit, mask;
    volatile ULONG count;
    volatile BOOL running, failed;
};

static void callback(struct Source* source asm("a1"))
{
    APTR entry;
    UWORD sr;
    __asm__ volatile ("move.l a5,%0" : "=r"(entry));
    __asm__ volatile ("move.w sr,%0" : "=d"(sr));

    if (entry != (APTR)callback || (sr & 0x700) != 0x600 || source->running ||
        source->peer->running || !(SetICR(source->resource, 0) & source->mask)) {
        source->failed = TRUE;
    }

    source->running = TRUE;
    ++source->count;

    if (source->count == 1) {
        // Acknowledge this request and raise another from inside the server.
        if (!(SetICR(source->resource, source->mask) & source->mask) ||
            (SetICR(source->resource, CIAICRF_SETCLR | source->mask) & source->mask)) {
            source->failed = TRUE;
        }
    } else if (source->count == 3) {
        // The other level-6 callback must wait until this one returns.
        SetICR(source->peer->resource, CIAICRF_SETCLR | source->peer->mask);
    }

    source->running = FALSE;
}

// The system may already own some vectors. Only claim an idle, masked bit.
static BOOL claim(struct Source* source)
{
    struct Library* cia = source->resource;
    WORD busy = AbleICR(cia, 0) | SetICR(cia, 0);

    source->vector.is_Node.ln_Type = NT_INTERRUPT;
    source->vector.is_Data = source;
    source->vector.is_Code = (APTR)callback;

    for (WORD bit = CIAICRB_TA; bit <= CIAICRB_FLG; ++bit) {
        WORD mask = 1 << bit;

        if (!(busy & mask) && !AddICRVector(cia, bit, &source->vector)) {
            source->bit = bit;
            source->mask = mask;
            return TRUE;
        }
    }

    return FALSE;
}

static void release(struct Source* source)
{
    if (source->mask) {
        AbleICR(source->resource, source->mask);
        SetICR(source->resource, source->mask);
        RemICRVector(source->resource, source->bit, &source->vector);
    }
}

static LONG exercise(struct ExecBase* SysBase, struct DosLibrary* DOSBase, struct Source* source)
{
    struct Library* cia = source->resource;
    WORD mask = source->mask;
    struct Interrupt other = source->vector;

    struct Interrupt* owner = AddICRVector(cia, source->bit, &other);

    if (!owner) {
        RemICRVector(cia, source->bit, &other);
        return 1;
    }

    if (owner != &source->vector || !(AbleICR(cia, mask) & mask)) {
        return 1;
    }

    SetICR(cia, CIAICRF_SETCLR | mask);
    Delay(2);

    if (source->count || !(SetICR(cia, 0) & mask)) {
        return 2;
    }

    Disable();
    Disable();
    AbleICR(cia, CIAICRF_SETCLR | mask);
    Enable();
    BOOL deferred = !source->count && (SetICR(cia, 0) & mask);
    Enable();
    Delay(2);

    if (!deferred || source->failed || source->count != 2 || (SetICR(cia, 0) & mask)) {
        return 3;
    }

    // A withdrawn request must not escape the disabled section.
    Disable();
    SetICR(cia, CIAICRF_SETCLR | mask);
    WORD previous = SetICR(cia, mask);
    Enable();
    Delay(2);

    if (!(previous & mask) || source->count != 2) {
        return 4;
    }

    return 0;
}

static LONG check(struct ExecBase* SysBase, struct DosLibrary* DOSBase)
{
    struct Source a = {0}, b = {0};

    a.resource = OpenResource(CIAANAME);
    b.resource = OpenResource(CIABNAME);
    a.peer = &b;
    b.peer = &a;

    if (!a.resource || !b.resource || a.resource == b.resource) {
        return 1;
    }

    LONG result = 2;

    Disable();
    BOOL ready = claim(&a) && claim(&b);
    Enable();

    if (!ready) {
        goto done;
    }

    result = exercise(SysBase, DOSBase, &a);

    if (result) {
        result += 10;
        goto done;
    }

    result = exercise(SysBase, DOSBase, &b);

    if (result) {
        result += 20;
        goto done;
    }

    // A raises B, then B raises A. Each callback must see its own
    // active bit, and both resources must drain before teardown.
    SetICR(a.resource, CIAICRF_SETCLR | a.mask);
    Delay(3);

    if (a.failed || b.failed || a.count != 4 || b.count != 3 ||
        (SetICR(a.resource, 0) & a.mask) || (SetICR(b.resource, 0) & b.mask)) {
        result = 3;
    }

done:
    Disable();
    release(&b);
    release(&a);
    Enable();
    return result;
}

LONG __attribute__((used, section(".text.entry"))) entry(void)
{
    struct ExecBase* SysBase;
    __asm__ volatile ("move.l 4.w,%0" : "=a"(SysBase));
    struct DosLibrary* DOSBase = (APTR)OpenLibrary("dos.library", 37);

    if (!DOSBase) {
        return 20;
    }

    LONG result = check(SysBase, DOSBase);

    if (result) {
        VPrintf((APTR)"FAIL CIA %ld\n", &result);
    } else {
        VPrintf((APTR)"PASS CIA-A and CIA-B\n", NULL);
    }

    Flush(Output());
    CloseLibrary((struct Library*)DOSBase);
    return result ? 20 : 0;
}
