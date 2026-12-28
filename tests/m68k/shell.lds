/* SPDX-License-Identifier: MPL-2.0 */
ENTRY(_entry)
SECTIONS
{
    .text 0 :
    {
        KEEP(*(.text.entry))
        *(.text .text.* .rodata .rodata.*)
    }
    ASSERT(_entry == 0, "The AmigaDOS Shell starts at the first instruction")
}
