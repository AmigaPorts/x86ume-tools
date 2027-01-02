/* SPDX-License-Identifier: MPL-2.0 */
#include <exec/types.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>

/* Decode one snapshot. Bit 14 is the master enable, not a source. */
static inline unsigned paulaLevel(unsigned enable, unsigned request)
{
    if (!(enable & INTF_INTEN)) {
        return 0;
    }

    unsigned pending = enable & request & 0x3fff;

    if (pending & INTF_EXTER) {
        return 6;
    }
    if (pending & (INTF_DSKSYNC | INTF_RBF)) {
        return 5;
    }
    if (pending & (INTF_AUD0 | INTF_AUD1 | INTF_AUD2 | INTF_AUD3)) {
        return 4;
    }
    if (pending & (INTF_BLIT | INTF_VERTB | INTF_COPER)) {
        return 3;
    }
    if (pending & INTF_PORTS) {
        return 2;
    }

    return pending != 0; /* SOFTINT, DSKBLK, TBE */
}

/* In the live case the caller supplies the real custom chip base. Read only.
 * Otherwise use the caller's pair of captured register values. */
unsigned checkLevel(volatile const struct Custom *chip, unsigned enable, unsigned request)
{
    if (chip) {
        for (unsigned i = 0; i < 32768; ++i) {
            unsigned before = chip->intenar;
            unsigned sample = chip->intreqr;
            if (!(sample & INTF_VERTB)) {
                continue;
            }

            unsigned after = chip->intenar;
            if (before != after || sample != chip->intreqr ||
                (after & (INTF_INTEN | INTF_VERTB)) != (INTF_INTEN | INTF_VERTB)) {
                continue;
            }

            // VBlank is not the highest priority source when audio, serial,
            // disk sync or EXTER is also pending. Report the full mask.
            return ((after & sample & 0x3fff) << 8) | paulaLevel(after, sample);
        }

        return 0xffffffff;
    }

    return paulaLevel(enable, request);
}
