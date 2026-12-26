/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include <libraries/configvars.h>

// The length includes its own longword and the page padding after the modules.
#define MODULE_OFFSET 0x1000

static inline const UBYTE* moduleEnd(const struct ConfigDev* board)
{
    const UBYTE* base = board->cd_BoardAddr;
    ULONG size = board->cd_BoardSize;

    if (size < MODULE_OFFSET + sizeof(ULONG)) {
        return NULL;
    }

    ULONG length = *(const ULONG*)(base + MODULE_OFFSET);
    if (length < sizeof(ULONG) || length > size - MODULE_OFFSET) {
        return NULL;
    }

    return base + MODULE_OFFSET + length;
}
