/* SPDX-License-Identifier: MPL-2.0 */
// Companion to q35.py. Only its disposable disk carries the one-shot marker.
#include <exec/execbase.h>
#include <dos/dosextens.h>
#include <libraries/pci_constants.h>
#define __NOLIBBASE__
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/pcie.h>

static BOOL checkDrivers(struct DosLibrary* DOSBase, struct Library* PCIEBase, BOOL first)
{
    struct pci_dev* usb = pci_find_class(0x0c0330, NULL);
    struct pci_dev* sata = pci_find_class(0x010601, NULL);
    struct pci_dev* edu = pci_find_device(0x1234, 0x11e8, NULL);

    if (!usb || !sata || !edu || GetIntVectorType(edu) || GetIntVectorType(sata) != PCI_IRQ_MSI) {
        return FALSE;
    }

    ULONG mode = GetIntVectorType(usb);

    if (mode != PCI_IRQ_MSIX && mode != PCI_IRQ_MSI && mode != PCI_IRQ_INTX) {
        return FALSE;
    }

    if (mode == PCI_IRQ_INTX && usb->irq != edu->irq) {
        return FALSE;
    }

    BPTR file = Open((CONST_STRPTR)(first ? "SYS:DriversBefore" : "SYS:DriversAfter"), MODE_NEWFILE);

    if (!file) {
        return FALSE;
    }

    ULONG args[] = {mode, usb->irq};
    LONG result = VFPrintf(file, (APTR)"xHCI type %ld IRQ %ld, AHCI MSI, EDU released\n", args);

    return Close(file) && result >= 0;
}

LONG __attribute__((used, section(".text.entry"))) entry(void)
{
    struct ExecBase* SysBase;
    __asm__ volatile ("move.l 4.w,%0" : "=a"(SysBase));
    struct DosLibrary* DOSBase = (APTR)OpenLibrary("dos.library", 37);

    if (!DOSBase) {
        return 20;
    }

    CONST_STRPTR marker = (CONST_STRPTR)"SYS:Q35-IRQ-Reboot-Once";
    BPTR lock = Lock(marker, ACCESS_READ);

    if (lock) {
        UnLock(lock);
    }

    struct Library* PCIEBase = OpenLibrary("pcie.library", 2);
    BOOL passed = FALSE;

    if (PCIEBase) {
        passed = checkDrivers(DOSBase, PCIEBase, lock != 0);
        CloseLibrary(PCIEBase);
    }

    if (passed && lock) {
        passed = FALSE;

        // APICCheck writes the same file on each boot. Preserve this
        // result and require the second session to create a fresh one.
        if (Rename((CONST_STRPTR)"SYS:APICResult", (CONST_STRPTR)"SYS:APICBefore") && DeleteFile(marker)) {
            // Give FFS time to commit the result and marker deletion.
            Delay(250);
            ColdReboot();
        }
    }

    CloseLibrary((struct Library*)DOSBase);
    return passed ? 0 : 20;
}
