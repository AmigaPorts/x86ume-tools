/* SPDX-License-Identifier: MPL-2.0 */
// Only for the private, two-vector QEMU loopback fixture in q35.py.
// https://www.qemu.org/docs/master/specs/ivshmem-spec.html
#include <exec/execbase.h>
#include <dos/dosextens.h>
#include <libraries/pci_constants.h>
#define __NOLIBBASE__
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/pcie.h>

enum { IV_POSITION = 8, DOORBELL = 12, PCI_CAP_MSIX = 0x11 };

struct Counter {
    volatile ULONG count, irq;
    APTR expected;
    volatile BOOL wrong_entry;
};

// Read the entry registers in the server itself, before any library calls.
static inline __attribute__((always_inline)) ULONG recordDelivery(ULONG irq, struct Counter* counter, APTR handler)
{
    APTR code;
    UBYTE valid_exec;
    __asm__ volatile ("move.l a5,%0\n\tcmpa.l 4.w,a6\n\tseq %1"
                      : "=a"(code), "=d"(valid_exec) : : "cc");

    if (handler != counter->expected || code != handler || !valid_exec ||
        (counter->count && irq != counter->irq)) {
        counter->wrong_entry = TRUE;
    }

    counter->irq = irq;
    ++counter->count;
    return 1;
}

static ULONG receive(ULONG irq asm("d0"), struct Counter* counter asm("a1"))
{
    return recordDelivery(irq, counter, (APTR)receive);
}

static ULONG receiveReplacement(ULONG irq asm("d0"), struct Counter* counter asm("a1"))
{
    return recordDelivery(irq, counter, (APTR)receiveReplacement);
}

static LONG exercise(struct DosLibrary* DOSBase, struct Library* PCIEBase, struct pci_dev* board, APTR pending)
{
    UBYTE* bar = (UBYTE*)board->base_address[0];
    struct Counter counters[2] = {0};
    struct Interrupt servers[2] = {0};
    ULONG attached = 0;
    LONG stage = 4;
    LONG allocated = AllocIntVectors(board, 2, 2, PCI_IRQ_MSIX);

    if (allocated <= 0) {
        return stage;
    }

    if (allocated != 2 || GetIntVectorType(board) != PCI_IRQ_MSIX) {
        goto done;
    }

    stage = 5;
    for (ULONG i = 0; i < 2; ++i) {
        counters[i].expected = (APTR)receive;
        servers[i].is_Node.ln_Type = NT_INTERRUPT;
        servers[i].is_Code = (APTR)receive;
        servers[i].is_Data = &counters[i];

        if (AddIntVectorServer(board, i, &servers[i]) != PCIE_OK) {
            goto done;
        }

        ++attached;
    }

    // Only the unmasked vector may arrive. Releasing its peer's mask
    // must deliver the pending message without a second doorbell write.
    for (ULONG round = 0; round < 2; ++round) {
        ULONG held = round;
        ULONG live = held ^ 1;

        stage = 6 + round * 3;

        if (!MaskIntVector(board, held)) {
            goto done;
        }

        pci_outl(held, bar + DOORBELL);
        pci_outl(live, bar + DOORBELL);
        Delay(3);

        ++stage;

        if (counters[held].count != round || counters[live].count != round + 1 ||
            (pci_inl(pending) & 3) != (1UL << held)) {
            goto done;
        }

        ++stage;

        if (!UnmaskIntVector(board, held)) {
            goto done;
        }

        Delay(3);

        if (counters[0].count != round + 1 || counters[1].count != round + 1 ||
            counters[0].irq == counters[1].irq || (pci_inl(pending) & 3)) {
            goto done;
        }
    }

    stage = 12;
    RemIntVectorServer(board, 1, &servers[1]);
    --attached;

    if (UnmaskIntVector(board, 1)) {
        goto done;
    }

    // Signal the vacant vector only after detaching its idle server.
    // The device must hold the message while its peer keeps running.
    pci_outl(1, bar + DOORBELL);
    pci_outl(0, bar + DOORBELL);
    Delay(3);

    if (counters[0].count != 3 || counters[1].count != 2 || (pci_inl(pending) & 3) != 2) {
        goto done;
    }

    struct Counter next = { .expected = (APTR)receiveReplacement };
    struct Interrupt replacement = {
        .is_Node.ln_Type = NT_INTERRUPT,
        .is_Code = (APTR)receiveReplacement,
        .is_Data = &next,
    };

    stage = 16;
    if (AddIntVectorServer(board, 1, &replacement) != PCIE_OK) {
        goto done;
    }

    Delay(3);
    stage = 17;

    if (next.count != 1 || next.irq != counters[1].irq || counters[1].count != 2 ||
        counters[0].count != 3 || (pci_inl(pending) & 3)) {
        goto remove_replacement;
    }

    // A late removal by the previous owner must leave the new server intact.
    RemIntVectorServer(board, 1, &servers[1]);
    pci_outl(1, bar + DOORBELL);
    pci_outl(0, bar + DOORBELL);
    Delay(3);
    stage = 18;

    if (next.count == 2 && next.irq == counters[1].irq && counters[1].count == 2 &&
        counters[0].count == 4 && !(pci_inl(pending) & 3)) {
        stage = counters[0].wrong_entry || counters[1].wrong_entry || next.wrong_entry ? 19 : 0;
    }

remove_replacement:
    RemIntVectorServer(board, 1, &replacement);

done:
    while (attached) {
        --attached;
        RemIntVectorServer(board, attached, &servers[attached]);
    }

    FreeIntVectors(board);
    return GetIntVectorType(board) ? 13 : stage;
}

static LONG check(struct DosLibrary* DOSBase, struct Library* PCIEBase)
{
    struct pci_dev* board = pci_find_device(0x1af4, 0x1110, NULL);

    if (!board || !pci_obtain_card(board)) {
        return 1;
    }

    LONG result = 2;
    UBYTE* bar = (UBYTE*)board->base_address[0];
    ULONG cap = FindCapability(board, PCI_CAP_MSIX);
    ULONG pba = cap && cap <= 244 ? pci_read_config_long(cap + 8, board) : 0;
    ULONG size = 0UL - (board->base_size[1] & ~15UL);
    UWORD command = pci_read_config_word(4, board);

    // Peer zero is the only participant. BAR2 holds no test data.
    if (bar && board->base_address[1] && (command & 2) && pci_read_config_byte(8, board) == 1 &&
        (pba & 7) == 1 && (pba & ~7UL) < size && (pci_read_config_word(cap + 2, board) & 0x87ff) == 1 &&
        pci_inl(bar + IV_POSITION) == 0 && !GetIntVectorType(board)) {
        result = 3;

        if (pci_set_master(board)) {
            APTR pending = (UBYTE*)board->base_address[1] + (pba & ~7UL);
            result = exercise(DOSBase, PCIEBase, board, pending);
        }

        pci_write_config_word(4, command, board);

        if (pci_read_config_word(4, board) != command || (pci_read_config_word(cap + 2, board) & 0x8000)) {
            result = 14;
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
    LONG result = 15;

    if (PCIEBase) {
        result = check(DOSBase, PCIEBase);
        CloseLibrary(PCIEBase);
    }

    if (result) {
        VPrintf((APTR)"FAIL MSI-X %ld\n", &result);
    } else {
        VPrintf((APTR)"PASS MSI-X pair, server replacement and callback registers\n", NULL);
    }

    Flush(Output());
    CloseLibrary((struct Library*)DOSBase);
    return result ? 20 : 0;
}
