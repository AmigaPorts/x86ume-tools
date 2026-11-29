/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "present.h"

struct Scanout;

// Private card implementation, called in task context with multitasking enabled.
// PCI library, mapping and owner remain live until stopScanout succeeds. The
// interval is software presentation policy in microseconds, not monitor timing.
struct Scanout* startScanout(struct Library* pci_base, const struct FramebufferMapping* mapping,
    const struct FramebufferMode* mode, ULONG interval);

// Descriptor is copied; pixel storage remains borrowed. Successful replacement
// or detachment (source == NULL) waits for any copy using the previous storage.
// The owner must detach before freeing or moving that bitmap. Drawing may race
// presentation (tearing), but allocation/selection must obey this lifetime rule.
BOOL selectScanout(struct Scanout* scanout, const struct FramebufferSurface* source, ULONG x, ULONG y);
BOOL displayScanout(struct Scanout* scanout, BOOL enabled);

// P96 output selection, separate from blanking. Returns the previous state.
// Switching away waits for the last copy and leaves the framebuffer untouched.
BOOL switchScanout(struct Scanout* scanout, BOOL active);

// P96's best-effort retrace fallback: delay by the software update interval
// using timer.device's E-clock, including while display output is blanked.
// Does not wait for the worker or report a hardware retrace.
void waitScanout(struct Scanout* scanout);

// Immutable software update interval, in microseconds. Not monitor timing.
ULONG scanoutInterval(const struct Scanout* scanout);

// Serialise destruction against other API callers. Failure leaves the instance
// live: a reply signal could not be allocated. Success drains timer I/O, removes
// the worker and releases all its memory before returning; no PCI release here.
BOOL stopScanout(struct Scanout* scanout);
