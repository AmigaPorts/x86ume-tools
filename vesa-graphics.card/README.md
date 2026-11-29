# vesa-graphics.card

A Picasso96 driver for the linear framebuffer selected by PC firmware or the
bootloader. It reads the mode and pixel format through `devicetree.resource`
and uses `pcie.library` for PCI resources. The firmware mode stays active while
the driver presents the Picasso96 screen.

Build the `vesa-graphics.card` target from the tools project. The install location
is `LIBS:Picasso96/vesa-graphics.card`.

The driver is licensed under MPL-2.0. Its Resident layout follows Michal Schulz’s
[VideoCore.card](https://github.com/michalsc/VideoCore.card/tree/8deb024c6991be89c5f389f405fa4f39660e73ce).
The card interface is documented in the [Picasso96 driver guide](https://wiki.icomp.de/wiki/P96_Driver_Development).
