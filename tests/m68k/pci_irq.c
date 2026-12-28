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
    struct pci_dev* mask_board;
    volatile BOOL masked;
    volatile ULONG count, causes;
    volatile ULONG asserted, acknowledged;
    volatile BOOL wrong_code;
};

static ULONG observe(struct Record* record asm("a1"))
{
    struct Library* PCIEBase = record->pci;
    record->asserted |= pci_inl(record->bar + EDU_STATUS);
    record->acknowledged |= record->causes;
    return 0;
}

static ULONG acknowledge(struct Record* record asm("a1"))
{
    APTR code;
    __asm__ volatile ("move.l a5,%0" : "=r"(code));

    struct Library* PCIEBase = record->pci;
    ULONG cause = pci_inl(record->bar + EDU_STATUS);

    if (!cause) {
        return 0;
    }

    if (code != (APTR)acknowledge) {
        record->wrong_code = TRUE;
    }

    if (record->mask_board) {
        record->masked = CheckSetINTxMask(record->mask_board, -1) && !UnmaskIntVector(record->mask_board, 0);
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

// Register through the compatibility name and retire through the primary
// name. Both must refer to the same board, owner and interrupt allocation.
static BOOL addLegacy(struct ExecBase* SysBase, struct pci_dev* board, struct Interrupt* server)
{
    struct Library* PCIEBase = OpenLibrary("bcmpcie.library", 2);

    if (!PCIEBase) {
        return FALSE;
    }

    BOOL added = pci_find_device(0x1234, 0x11e8, NULL) == board && !pci_obtain_card(board) &&
        pci_add_intserver(server, board);

    CloseLibrary(PCIEBase);
    return added;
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
    struct Library* InterruptBase, struct pci_dev* board, ULONG type, BOOL legacy)
{
    struct Record record = {.pci = PCIEBase, .bar = (UBYTE*)board->base_address[0]};
    struct Interrupt server = {
        .is_Node.ln_Type = NT_INTERRUPT,
        .is_Node.ln_Pri = legacy ? -10 : 10,
        .is_Code = (APTR)acknowledge,
        .is_Data = &record
    };
    struct Interrupt observer = {
        .is_Node.ln_Type = NT_INTERRUPT,
        .is_Node.ln_Pri = legacy ? -5 : 5,
        .is_Code = (APTR)observe,
        .is_Data = &record
    };

    LONG peers = serverCount(InterruptBase, board->irq);

    if (peers < 0) {
        return 1;
    }

    if (legacy) {
        if (!addLegacy(SysBase, board, &server)) {
            return 1;
        }

        // A copy with the same callback and data does not own the vector.
        struct Interrupt other = server;
        pci_rem_intserver(&other, board);

        if (type == PCI_IRQ_INTX) {
            record.mask_board = board;
        }
    } else if (AllocIntVectors(board, 1, 1, type) != 1) {
        return 1;
    }

    LONG stage = 2;
    if (GetIntVectorType(board) != type) {
        goto release;
    }

    stage = 3;
    if (!legacy && AddIntVectorServer(board, 0, &server) != PCIE_OK) {
        goto release;
    }

    if (serverCount(InterruptBase, board->irq) != peers + (type == PCI_IRQ_INTX)) {
        stage = 4;
        goto detach;
    }

    // The observer runs after the positive-priority PCI server and before
    // the negative-priority one. Only the PCI server acknowledges EDU.
    if (type == PCI_IRQ_INTX) {
        ULONG flags;
        struct TagItem get[] = {{INTA_Flags, (ULONG)&flags}, {TAG_DONE, 0}};

        if (GetInterruptAttrsA(board->irq, get) != 1 ||
            AddInterruptServer(board->irq, flags & INTF_TRIGGER, &observer)) {
            stage = 4;
            goto detach;
        }
    }

    for (ULONG i = 0; i < 3; ++i) {
        ULONG bit = 1UL << i;
        record.masked = FALSE;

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

        // The ISR masked only EDU. The timer on the same line still woke
        // Delay(). After acknowledgement, masking must fail and unmasking
        // must restore the device for the next interrupt.
        stage = 9;
        if (record.mask_board && (!record.masked || !(pci_read_config_word(4, board) & 0x400) ||
            MaskIntVector(board, 0) || !UnmaskIntVector(board, 0) || (pci_read_config_word(4, board) & 0x400))) {
            break;
        }

        stage = 0;
    }

    if (type == PCI_IRQ_INTX) {
        RemInterruptServer(board->irq, &observer);

        if (!stage && (record.asserted != (legacy ? 7 : 0) || (!legacy && record.acknowledged != 7))) {
            stage = 50;
        }
    }

    if (!stage && record.wrong_code) {
        stage = 51;
    }

    if (!stage && !legacy && type == PCI_IRQ_INTX && !withoutTimer(SysBase, &record)) {
        stage = 7;
    }

detach:
    // Drop a still-asserted source before detaching, even on failure.
    pci_outl(15, record.bar + EDU_ACK);
    if (!legacy) {
        RemIntVectorServer(board, 0, &server);
    }

release:
    if (legacy) {
        pci_rem_intserver(&server, board);
    } else {
        FreeIntVectors(board);
    }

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
        result = exercise(SysBase, DOSBase, PCIEBase, InterruptBase, board, PCI_IRQ_INTX, FALSE);

        if (result) {
            result += 10;
        } else if (!pci_set_master(board)) {
            result = 3;
        } else {
            result = exercise(SysBase, DOSBase, PCIEBase, InterruptBase, board, PCI_IRQ_MSI, FALSE);

            if (result) {
                result += 20;
            }
        }

        if (!result) {
            result = exercise(SysBase, DOSBase, PCIEBase, InterruptBase, board, PCI_IRQ_INTX, TRUE);

            if (result) {
                result += 30;
            } else if (EnableMSI(board) != PCIE_OK) {
                result = 40;
            } else {
                result = exercise(SysBase, DOSBase, PCIEBase, InterruptBase, board, PCI_IRQ_MSI, TRUE);
                DisableMSI(board);

                if (result) {
                    result += 40;
                }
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
        VPrintf((APTR)"PASS INTx and MSI through both PCI names\n", NULL);
    }

    Flush(Output());
    CloseLibrary((struct Library*)DOSBase);
    return result ? 20 : 0;
}
