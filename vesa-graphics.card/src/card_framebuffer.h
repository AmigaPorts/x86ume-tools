/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "pci.h"

struct CardFramebuffer {
    struct FramebufferMode mode;
    struct FramebufferMapping mapping;
    APTR render_memory;
    ULONG render_size;
};

// Private FindCard support. The caller supplies its render-memory budget and
// a zeroed state, and retains the public PCI library and owner until release.
// Discover exactly one enabled /chosen simple-framebuffer. Failures retain the
// caller's state and acquire no PCI resource or render memory.
BOOL acquireCardFramebuffer(APTR tree_base, struct Library* pci_base, struct Node* owner,
    ULONG render_size, struct CardFramebuffer* framebuffer);

// Only after P96 and scanout have released all references to the render pool.
// Ownership failure retains state and memory so callers can resolve it safely.
BOOL releaseCardFramebuffer(struct Library* pci_base, struct CardFramebuffer* framebuffer);
