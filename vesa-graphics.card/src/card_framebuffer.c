/* SPDX-License-Identifier: MPL-2.0 */
#include "card_framebuffer.h"
#include "format.h"
#include <exec/execbase.h>
#include <exec/memory.h>
#include <common/devicetree_address.h>
#define __NOLIBBASE__
#include <proto/devicetree.h>
#include <proto/exec.h>

BOOL acquireCardFramebuffer(APTR DeviceTreeBase, struct Library* pci_base, struct Node* owner,
    ULONG render_size, struct CardFramebuffer* framebuffer)
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    if (!DeviceTreeBase || !pci_base || !owner || !framebuffer || !render_size ||
        framebuffer->mapping.device || framebuffer->mapping.memory || framebuffer->mapping.owner ||
        framebuffer->render_memory || framebuffer->render_size) { return FALSE; }
    APTR chosen = DT_OpenKey((CONST_STRPTR)"/chosen");
    if (!chosen) { return FALSE; }
    struct CardFramebuffer pending = {0};
    APTR key = dtFindCompatible(DeviceTreeBase, chosen, NULL, "simple-framebuffer");
    BOOL valid = key && readFramebuffer(DeviceTreeBase, key, &pending.mode) &&
        !dtFindCompatible(DeviceTreeBase, chosen, key, "simple-framebuffer");
    DT_CloseKey(chosen);
    if (!valid || framebufferFormat(&pending.mode) == RGBFB_NONE ||
        pending.mode.width > 0xffff || pending.mode.height > 0xffff) { return FALSE; }
    // P96 renders into longword-aligned RAM rows, independently of the
    // firmware's scanout pitch. At least one complete visible frame must fit.
    ULONG pitch = (pending.mode.width * pending.mode.pixel_bytes + 3) & ~3UL;
    if (!pitch || pitch > 0xffff || pending.mode.height > render_size / pitch) { return FALSE; }
    pending.render_memory = AllocMem(render_size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!pending.render_memory) { return FALSE; }
    pending.render_size = render_size;
    // Allocate before claiming PCI so there is no fallible operation between
    // acquiring ownership and publishing the complete state to the caller.
    if (!claimFramebuffer(pci_base, &pending.mode, owner, &pending.mapping)) {
        FreeMem(pending.render_memory, render_size);
        return FALSE;
    }
    *framebuffer = pending;
    return TRUE;
}

BOOL releaseCardFramebuffer(struct Library* pci_base, struct CardFramebuffer* framebuffer)
{
    struct ExecBase* SysBase = *(struct ExecBase**)4;
    if (!framebuffer || !framebuffer->render_memory || !framebuffer->render_size ||
        !releaseFramebuffer(pci_base, &framebuffer->mapping)) { return FALSE; }
    FreeMem(framebuffer->render_memory, framebuffer->render_size);
    *framebuffer = (struct CardFramebuffer) {0};
    return TRUE;
}
