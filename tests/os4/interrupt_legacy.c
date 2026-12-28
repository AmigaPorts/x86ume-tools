// SPDX-License-Identifier: MPL-2.0
#include <interfaces/interrupt.h>

// Use the legacy header only in this translation unit.
BOOL checkLegacyRoute(struct Interface* legacy, APTR key, const ULONG* cells, ULONG number)
{
    struct InterruptIFace* irq = (APTR)legacy;
    struct InterruptRoute route;

    return !irq->ResolveInterrupt(key, (const UBYTE*)cells, 2, &route) &&
        route.irq == number && route.active_low && !route.edge;
}
