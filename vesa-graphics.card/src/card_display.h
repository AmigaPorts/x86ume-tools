/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <boardinfo.h>
#include "scanout.h"

// Private InitCard/cleanup helpers. Install before P96 allocates any board
// memory, with its default memory callbacks already populated. CardData[0] is
// reserved for this per-board state. The caller owns the RAM pool and scanout.
// Pass the same mode as startScanout and the actual open rtg.library version.
// The mode must fit P96's 16-bit geometry. SetGC borrows a P96-owned ModeInfo;
// callers retain it for as long as BoardInfo refers to it. Fixed-mode controls
// require direct color and no planar or DAC-switch capability. Output selection
// shares the native framebuffer through P96's normal display-chain switch.
// Clock metadata describes scanout's software interval only. It is not the
// monitor refresh rate and never programs a hardware clock.
// Installs native-format/software-drawing capabilities and geometry limits.
// No modes or board identity are published; InitCard must supply those before
// returning success to P96. Detach restores the saved capability fields.
BOOL attachCardDisplay(struct BoardInfo* board, struct Scanout* scanout,
    const struct FramebufferMode* mode, UWORD rtg_version);

// Construct the single software-timed mode for InitCard. The caller owns the
// output; no list or display database is modified. Failure leaves it intact.
// Do not replace a ModeInfo that P96 or BoardInfo currently references.
BOOL describeCardMode(struct BoardInfo* board, struct ModeInfo* mode);

// Call after P96 has released all allocations and stopped using the callbacks.
// Failure retains the hooks and state. Stop scanout after successful detach,
// before releasing its PCI mapping/library and the card's RAM pool.
BOOL detachCardDisplay(struct BoardInfo* board);
