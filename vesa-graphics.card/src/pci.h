/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <common/framebuffer.h>
#include <libraries/openpci.h>

struct Library;
struct FramebufferMapping {
    struct pci_dev* device;
    struct Node* owner;
    APTR memory;
};

// Borrow the caller's open pcie.library and stable owner node. The caller must
// keep both alive until releaseFramebuffer. A zeroed mapping is required.
BOOL claimFramebuffer(struct Library* pci_base, const struct FramebufferMode* mode,
    struct Node* owner, struct FramebufferMapping* mapping);
BOOL releaseFramebuffer(struct Library* pci_base, struct FramebufferMapping* mapping);
