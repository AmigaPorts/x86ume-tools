/* SPDX-License-Identifier: MPL-2.0 */
#include "pci.h"
#include <stdint.h>
#include <libraries/pcitags.h>
#define __NOLIBBASE__
#include <proto/pcie.h>

BOOL claimFramebuffer(struct Library* PCIEBase, const struct FramebufferMode* mode,
    struct Node* owner, struct FramebufferMapping* mapping)
{
    if (!PCIEBase || !mode || !owner || !mapping || mapping->device || mapping->memory || mapping->owner ||
        !mode->size || mode->size - 1 > UINT32_MAX - mode->address) { return FALSE; }
    struct TagItem filter[2];
    filter[0].ti_Tag = PRM_Class;
    filter[0].ti_Data = 3;
    filter[1].ti_Tag = TAG_DONE;
    filter[1].ti_Data = 0;
    struct pci_dev* device = NULL;
    struct pci_dev* found = NULL;
    // Match the described interval to a display device's translated BARs. No
    // vendor, device, bus, slot, BAR index or physical address is assumed.
    while ((device = FindBoardA(device, filter))) {
        for (unsigned bar = 0; bar < 6; ++bar) {
            ULONG address = 0, size = 0, flags = 0;
            struct TagItem tags[] = {
                {PRM_MemoryAddr0 + bar, (ULONG)(uintptr_t)&address},
                {PRM_MemorySize0 + bar, (ULONG)(uintptr_t)&size},
                {PRM_MemoryFlags0 + bar, (ULONG)(uintptr_t)&flags}, {TAG_DONE, 0}
            };
            if (GetBoardAttrsA(device, tags) != 3) { return FALSE; }
            if ((flags & 1) || !size || mode->address < address ||
                mode->address - address >= size || mode->size > size - (mode->address - address)) { continue; }
            if (found) { return FALSE; }
            found = device;
        }
    }
    if (!found || !(pci_read_config_word(4, found) & 2)) { return FALSE; }
    struct TagItem ownership[] = {{PRM_BoardOwner, (ULONG)(uintptr_t)owner}, {TAG_DONE, 0}};
    if (!SetBoardAttrsA(found, ownership)) { return FALSE; }
    APTR bus = pci_logic_to_physic_addr((APTR)(uintptr_t)mode->address, found);
    APTR memory = bus ? ObtainPCIRegion(found, (ULONG)(uintptr_t)bus, mode->size) : NULL;
    if (memory != (APTR)(uintptr_t)mode->address) {
        if (memory) { ReleasePCIRegion(found, memory); }
        ownership[0].ti_Data = 0;
        SetBoardAttrsA(found, ownership);
        return FALSE;
    }
    *mapping = (struct FramebufferMapping) {found, owner, memory};
    return TRUE;
}

BOOL releaseFramebuffer(struct Library* PCIEBase, struct FramebufferMapping* mapping)
{
    if (!PCIEBase || !mapping || !mapping->device || !mapping->owner || !mapping->memory) { return FALSE; }
    ULONG owner = 0;
    struct TagItem tags[] = {{PRM_BoardOwner, (ULONG)(uintptr_t)&owner}, {TAG_DONE, 0}};
    if (GetBoardAttrsA(mapping->device, tags) != 1 || owner != (ULONG)(uintptr_t)mapping->owner) { return FALSE; }
    ReleasePCIRegion(mapping->device, mapping->memory);
    tags[0].ti_Data = 0;
    if (!SetBoardAttrsA(mapping->device, tags)) { return FALSE; }
    *mapping = (struct FramebufferMapping) {0};
    return TRUE;
}
