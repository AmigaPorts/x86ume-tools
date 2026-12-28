/* SPDX-License-Identifier: MPL-2.0 */
// AmigaOS 3 integration test for QEMU's EDU PCI device.
// https://www.qemu.org/docs/master/specs/edu.html
#include <exec/execbase.h>
#include <dos/dosextens.h>
#include <devices/timer.h>
#include <libraries/pci_constants.h>
#define __NOLIBBASE__
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/pcie.h>
#include <proto/interrupt.h>

enum { EDU_STATUS = 0x24, EDU_RAISE = 0x60, EDU_ACK = 0x64 };

struct Record {
    struct Library* pci;
    UBYTE* bar;
    volatile ULONG count, causes;
};

static ULONG acknowledge(struct Record* record asm("a1"))
{
    struct Library* PCIEBase = record->pci;
    ULONG cause = pci_inl(record->bar + EDU_STATUS);

    if (!cause) {
        return 0;
    }

    pci_outl(cause, record->bar + EDU_ACK);
    record->causes |= cause;
    ++record->count;
    return 1;
}

static LONG serverCount(struct Library* InterruptBase, ULONG irq)
{
    ULONG count;
    struct TagItem tags[] = {{INTA_Servers, (ULONG)&count}, {TAG_DONE, 0}};

    return GetInterruptAttrsA(irq, tags) == 1 ? (LONG)count : -1;
}

// QEMU test guests only. Stop the comparator briefly and prove the PCI
// interrupt can arrive without a timer tick. Never wait on a stopped timer.
static BOOL withoutTimer(struct ExecBase* SysBase, struct Record* record)
{
    struct Library* PCIEBase = record->pci;
    struct timerequest timer = {0};
    struct IORequest* request = &timer.tr_node;
    BOOL delivered = FALSE;

    if (OpenDevice(TIMERNAME, UNIT_MICROHZ, request, 0)) {
        return FALSE;
    }

    Forbid();
    request->io_Command = CMD_STOP;

    if (!DoIO(request)) {
        pci_outl(8, record->bar + EDU_RAISE);

        for (ULONG i = 0; i < 4096 && record->count == 3; ++i) {
            (void)pci_inl(record->bar + EDU_STATUS);
        }

        delivered = record->count == 4 && record->causes == 15 && !pci_inl(record->bar + EDU_STATUS);
        request->io_Command = CMD_START;

        if (DoIO(request)) {
            delivered = FALSE;
        }
    }

    Permit();
    CloseDevice(request);
    return delivered;
}

static LONG exercise(struct ExecBase* SysBase, struct DosLibrary* DOSBase, struct Library* PCIEBase,
    struct Library* InterruptBase, struct pci_dev* board, ULONG type)
{
    struct Record record = {.pci = PCIEBase, .bar = (UBYTE*)board->base_address[0]};
    struct Interrupt server = {
        .is_Node.ln_Type = NT_INTERRUPT,
        .is_Code = (APTR)acknowledge,
        .is_Data = &record
    };

    LONG peers = serverCount(InterruptBase, board->irq);

    if (peers < 0 || AllocIntVectors(board, 1, 1, type) != 1) {
        return 1;
    }

    LONG stage = 2;
    if (GetIntVectorType(board) != type) {
        goto release;
    }

    stage = 3;
    if (AddIntVectorServer(board, 0, &server) != PCIE_OK) {
        goto release;
    }

    if (type == PCI_IRQ_INTX && serverCount(InterruptBase, board->irq) != peers + 1) {
        stage = 4;
        goto detach;
    }

    for (ULONG i = 0; i < 3; ++i) {
        ULONG bit = 1UL << i;

        Disable();
        pci_outl(bit, record.bar + EDU_RAISE);
        BOOL deferred = pci_inl(record.bar + EDU_STATUS) == bit && record.count == i;
        Enable();

        stage = 5;
        if (!deferred) {
            break;
        }

        Delay(3);
        stage = 6;
        if (record.count != i + 1 || record.causes != (bit << 1) - 1 ||
            pci_inl(record.bar + EDU_STATUS)) {
            break;
        }

        stage = 0;
    }

    if (!stage && type == PCI_IRQ_INTX && !withoutTimer(SysBase, &record)) {
        stage = 7;
    }

detach:
    // Drop a still-asserted source before detaching, even on failure.
    pci_outl(15, record.bar + EDU_ACK);
    RemIntVectorServer(board, 0, &server);

release:
    FreeIntVectors(board);
    if (GetIntVectorType(board) || serverCount(InterruptBase, board->irq) != peers) {
        return 8;
    }

    return stage;
}

static LONG check(struct ExecBase* SysBase, struct DosLibrary* DOSBase, struct Library* PCIEBase,
    struct Library* InterruptBase)
{
    struct pci_dev* board = pci_find_device(0x1234, 0x11e8, NULL);
    if (!board || !pci_obtain_card(board)) {
        return 1;
    }

    LONG result = 2;
    UBYTE* bar = (UBYTE*)board->base_address[0];
    UWORD command = pci_read_config_word(4, board);

    if (bar && (board->base_size[0] & ~15UL) == 0xfff00000UL && (command & 2) &&
        (pci_inl(bar) & 0xffff) == 0xed && !pci_inl(bar + EDU_STATUS) &&
        !(pci_inl(bar + 0x98) & 1) && !GetIntVectorType(board)) {
        ULONG info[] = {board->irq, serverCount(InterruptBase, board->irq)};
        VPrintf((APTR)"INTx IRQ %ld, existing servers %ld\n", info);
        result = exercise(SysBase, DOSBase, PCIEBase, InterruptBase, board, PCI_IRQ_INTX);

        if (result) {
            result += 10;
        } else if (!pci_set_master(board)) {
            result = 3;
        } else {
            result = exercise(SysBase, DOSBase, PCIEBase, InterruptBase, board, PCI_IRQ_MSI);

            if (result) {
                result += 20;
            }
        }

        pci_write_config_word(4, command, board);
        if (pci_read_config_word(4, board) != command) {
            result = 4;
        }
    }

    pci_release_card(board);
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

    struct Library* PCIEBase = OpenLibrary("pcie.library", 2);
    LONG result = 5;

    if (PCIEBase) {
        struct Library* InterruptBase = OpenLibrary(INTERRUPTNAME, INTERRUPT_VERSION);

        if (InterruptBase) {
            result = check(SysBase, DOSBase, PCIEBase, InterruptBase);
            CloseLibrary(InterruptBase);
        }

        CloseLibrary(PCIEBase);
    }

    if (result) {
        VPrintf((APTR)"FAIL %ld\n", &result);
    } else {
        VPrintf((APTR)"PASS INTx and MSI\n", NULL);
    }

    Flush(Output());
    CloseLibrary((struct Library*)DOSBase);
    return result ? 20 : 0;
}
