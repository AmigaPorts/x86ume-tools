# Common Amiga client code

`amiga_common` reads register ranges and interrupt descriptors through the public
`devicetree.resource` API. The `framebuffer/` target decodes the firmware-selected
display for the boot framebuffer card.

The client helpers are licensed under MPL-2.0.
