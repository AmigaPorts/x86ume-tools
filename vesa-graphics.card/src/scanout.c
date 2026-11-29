/* SPDX-License-Identifier: MPL-2.0 */
#include "scanout.h"
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/semaphores.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <stdint.h>
#define __NOLIBBASE__
#include <proto/exec.h>
#include <proto/timer.h>

struct Scanout {
    struct Library* pci_base;
    struct Device* timer_base;
    uint64_t wait_seconds_ticks, wait_fraction;
    ULONG frequency;
    struct FramebufferMapping mapping;
    struct FramebufferMode mode;
    struct FramebufferSurface source;
    struct SignalSemaphore lock;
    ULONG x, y, interval;
    BOOL selected, enabled, active, ready, failed, stopping;
    struct Task* reply_task;
    ULONG reply_signal;
    struct Task task;
    ULONG stack[2048];
};

static void scanoutTask(void)
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    struct Scanout* scanout = FindTask(NULL)->tc_UserData;
    struct MsgPort* port = CreateMsgPort();
    struct timerequest* timer = port ? (struct timerequest*)CreateIORequest(port, sizeof(*timer)) : NULL;
    BOOL opened = timer && !OpenDevice(TIMERNAME, UNIT_MICROHZ, &timer->tr_node, 0);
    if (opened) {
        struct Device* TimerBase = timer->tr_node.io_Device;
        struct EClockVal clock;
        ULONG frequency = ReadEClock(&clock);
        scanout->timer_base = TimerBase;
        scanout->frequency = frequency;
        scanout->wait_seconds_ticks = (uint64_t)frequency * (scanout->interval / 1000000);
        scanout->wait_fraction = (uint64_t)frequency * (scanout->interval % 1000000);
        scanout->ready = TRUE;
        Signal(scanout->reply_task, scanout->reply_signal);
        BOOL pending = FALSE;
        for (;;) {
            ObtainSemaphore(&scanout->lock);
            BOOL stopping = scanout->stopping;
            BOOL failed = scanout->failed;
            ReleaseSemaphore(&scanout->lock);
            if (stopping) { break; }
            if (!failed && !pending) {
                timer->tr_node.io_Command = TR_ADDREQUEST;
                timer->tr_time.tv_secs = scanout->interval / 1000000;
                timer->tr_time.tv_micro = scanout->interval % 1000000;
                SendIO(&timer->tr_node);
                pending = TRUE;
            }
            Wait(SIGBREAKF_CTRL_C | (1UL << port->mp_SigBit));
            if (pending && CheckIO(&timer->tr_node)) {
                LONG error = WaitIO(&timer->tr_node);
                pending = FALSE;
                ObtainSemaphore(&scanout->lock);
                if (error) { scanout->failed = TRUE; }
                if (!scanout->stopping && !scanout->failed && scanout->active &&
                    scanout->enabled && scanout->selected &&
                    !presentFramebuffer(scanout->pci_base, &scanout->mapping, &scanout->mode,
                        &scanout->source, scanout->x, scanout->y)) {
                    scanout->failed = TRUE;
                }
                ReleaseSemaphore(&scanout->lock);
            }
        }
        if (pending) {
            if (!CheckIO(&timer->tr_node)) { AbortIO(&timer->tr_node); }
            WaitIO(&timer->tr_node);
        }
        CloseDevice(&timer->tr_node);
    }
    if (timer) { DeleteIORequest(&timer->tr_node); }
    if (port) { DeleteMsgPort(port); }
    // The caller owns task/stack memory. It cannot run and free them between
    // this notification and removal of the current task from Exec's lists.
    Forbid();
    Signal(scanout->reply_task, scanout->reply_signal);
    RemTask(NULL);
}

struct Scanout* startScanout(struct Library* pci_base, const struct FramebufferMapping* mapping,
    const struct FramebufferMode* mode, ULONG interval)
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    if (!pci_base || !interval || !framebufferModeValid(mapping, mode)) { return NULL; }
    BYTE signal = AllocSignal(-1);
    if (signal < 0) { return NULL; }
    struct Scanout* scanout = AllocMem(sizeof(*scanout), MEMF_PUBLIC | MEMF_CLEAR);
    if (scanout) {
        scanout->pci_base = pci_base;
        scanout->mapping = *mapping;
        scanout->mode = *mode;
        scanout->interval = interval;
        scanout->enabled = TRUE;
        scanout->reply_task = FindTask(NULL);
        scanout->reply_signal = 1UL << signal;
        InitSemaphore(&scanout->lock);
        struct Task* task = &scanout->task;
        task->tc_Node.ln_Type = NT_TASK;
        task->tc_Node.ln_Name = "vesa-graphics scanout";
        task->tc_UserData = scanout;
        task->tc_SPLower = scanout->stack;
        task->tc_SPUpper = scanout->stack + sizeof(scanout->stack) / sizeof(scanout->stack[0]);
        task->tc_SPReg = task->tc_SPUpper;
        task->tc_MemEntry.lh_Head = (struct Node*)&task->tc_MemEntry.lh_Tail;
        task->tc_MemEntry.lh_TailPred = (struct Node*)&task->tc_MemEntry.lh_Head;
        SetSignal(0, scanout->reply_signal);
        AddTask(task, scanoutTask, NULL);
        Wait(scanout->reply_signal);
        if (!scanout->ready) {
            FreeMem(scanout, sizeof(*scanout));
            scanout = NULL;
        }
    }
    FreeSignal(signal);
    return scanout;
}

BOOL selectScanout(struct Scanout* scanout, const struct FramebufferSurface* source, ULONG x, ULONG y)
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    if (!scanout) { return FALSE; }
    ObtainSemaphore(&scanout->lock);
    BOOL valid = !scanout->stopping && (!source || (!scanout->failed &&
        framebufferSurfaceValid(&scanout->mapping, &scanout->mode, source, x, y)));
    if (valid) {
        if (source) { scanout->source = *source; }
        scanout->selected = source != NULL;
        scanout->x = x;
        scanout->y = y;
    }
    ReleaseSemaphore(&scanout->lock);
    return valid;
}

BOOL displayScanout(struct Scanout* scanout, BOOL enabled)
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;

    if (!scanout) {
        return FALSE;
    }

    ObtainSemaphore(&scanout->lock);
    BOOL valid = !scanout->stopping && !scanout->failed;

    if (valid && scanout->active) {
        valid = enabled && scanout->selected ?
            presentFramebuffer(scanout->pci_base, &scanout->mapping, &scanout->mode,
                &scanout->source, scanout->x, scanout->y) :
            blankFramebuffer(scanout->pci_base, &scanout->mapping, &scanout->mode);
    }

    if (valid) {
        scanout->enabled = enabled;
    }

    ReleaseSemaphore(&scanout->lock);
    return valid;
}

BOOL switchScanout(struct Scanout* scanout, BOOL active)
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;

    if (!scanout) {
        return FALSE;
    }

    // Taking the copy lock drains an in-flight frame before the next display
    // owner can draw. Switching away must neither copy nor blank its output.
    ObtainSemaphore(&scanout->lock);
    BOOL previous = scanout->active;
    scanout->active = active != FALSE;

    if (scanout->active && !scanout->stopping && !scanout->failed) {
        BOOL success = scanout->enabled && scanout->selected ?
            presentFramebuffer(scanout->pci_base, &scanout->mapping, &scanout->mode,
                &scanout->source, scanout->x, scanout->y) :
            blankFramebuffer(scanout->pci_base, &scanout->mapping, &scanout->mode);

        if (!success) {
            scanout->failed = TRUE;
        }
    }

    ReleaseSemaphore(&scanout->lock);
    return previous;
}

ULONG scanoutInterval(const struct Scanout* scanout)
{
    return scanout->interval;
}

void waitScanout(struct Scanout* scanout)
{
    // A firmware framebuffer supplies no retrace indicator. P96 permits a
    // best-effort delay in that case. Use the software presentation interval,
    // without claiming a physical refresh rate or a tear-free update.
    // ReadEClock works with task scheduling/interrupt delivery excluded; do
    // not wait for worker progress, take its semaphore or submit timer I/O.
    // As with other calls, the owner must exclude concurrent destruction.
    struct Device* TimerBase = scanout->timer_base;
    struct EClockVal clock;
    ReadEClock(&clock);
    uint64_t start = ((uint64_t)clock.ev_hi << 32) | clock.ev_lo;
    for (;;) {
        ReadEClock(&clock);
        uint64_t elapsed = (((uint64_t)clock.ev_hi << 32) | clock.ev_lo) - start;
        if (elapsed >= scanout->wait_seconds_ticks) {
            elapsed -= scanout->wait_seconds_ticks;
            // Compare the fractional second without rounding away a tick or
            // overflowing after a long preemption. This also needs no 64-bit
            // division runtime in the freestanding card.
            if (elapsed >= scanout->frequency ||
                elapsed * 1000000 >= scanout->wait_fraction) { break; }
        }
    }
}

BOOL stopScanout(struct Scanout* scanout)
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    if (!scanout) { return FALSE; }
    BYTE signal = AllocSignal(-1);
    if (signal < 0) { return FALSE; }
    ULONG mask = 1UL << signal;
    SetSignal(0, mask);
    ObtainSemaphore(&scanout->lock);
    scanout->reply_task = FindTask(NULL);
    scanout->reply_signal = mask;
    scanout->stopping = TRUE;
    Signal(&scanout->task, SIGBREAKF_CTRL_C);
    ReleaseSemaphore(&scanout->lock);
    Wait(mask);
    FreeSignal(signal);
    FreeMem(scanout, sizeof(*scanout));
    return TRUE;
}
