# Emu68 PC tools

This checkout builds the 68k drivers, resources and extension ROM for Emu68 on PC.
Initialize the pinned dependencies with `git submodule update --init --recursive`.

With the GCC 16.2 Amiga cross-toolchain active, configure a Release build and
select the modules you need. For example, to build the bootstrap and graphics drivers:

```sh
cmake -S . -B build -DM68K_CPU=custom -DM68K_FPU=custom -DM68K_CRT=custom \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-fomit-frame-pointer -finline-stringops=memcpy"
cmake --build build --target AROSBootstrap graphics.library_header vesa-graphics.card_header matrox.card nvidia.card
```

The USB stack has a separate CMake entry point in `rondoval/`. Its Poseidon and xHCI modules retain their respective licenses.

## AmigaOS 3 interrupt tests on Q35

Build the two Shell commands with the 68k toolchain from the tools checkout.

```sh
cmake -S tests/m68k -B build-irq -DCMAKE_BUILD_TYPE=Release \
    -DM68K_CPU=custom -DM68K_FPU=custom -DM68K_CRT=custom
cmake --build build-irq --target m68k-interrupt-tests
```

Use a disposable AmigaOS 3 disk in QEMU with the current PC extension ROM.
Copy `build-irq/APICCheck` and `build-irq/PCIIRQCheck` to `SYS:`. Add
`-device edu,addr=1a.0` to the Q35 command line, leaving slot 1a free for
[QEMU’s EDU test device](https://www.qemu.org/docs/master/specs/edu.html).
Run these commands from the AmigaDOS Shell.

```text
SYS:APICCheck
Type SYS:APICResult
SYS:PCIIRQCheck
```

`APICCheck` writes `PASS` to `SYS:APICResult` after testing software delivery
and server chaining. Run `PCIIRQCheck` **only in the QEMU test guest**.
It programs EDU and briefly stops and restarts the system timer.

On the tested Q35 configuration, slot 1a prints `INTx IRQ 48, existing servers 1`.
That line already serves HPET. For comparison, boot with `-device edu,addr=06.0`
instead to exercise an unshared input. Both runs should print `PASS INTx and MSI`
and return zero. The test checks deferred delivery across Exec Disable/Enable,
repeated acknowledgement, INTx while the timer is stopped, and vector cleanup.

## AmigaOS 4 driver tests

Use the AmigaOS 4 PowerPC toolchain with Newlib and the
[SFDC build for named interfaces](https://github.com/AmigaPorts/sfdc/tree/f81a6a728cae1e18a382a19785303bbe7b1cab00)
on the build host's PATH. From the tools checkout, run

```sh
cmake -S . -B build-os4 -DCMAKE_BUILD_TYPE=Release -DPPC_CRT=custom \
    -DSFDC_EXECUTABLE="$(command -v sfdc)" \
    -DCMAKE_TOOLCHAIN_FILE=/opt/ppc-amigaos/lib/ppc-amigaos.cmake
cmake --build build-os4 --target os4-tests --parallel
```

Run the programs in `build-os4/tests/os4/` from AmigaOS 4. For example,
`pcie_control` tests PCI commands and function reset with simulated configuration
space. Each program returns zero on success. The tests use simulated devices
and Exec interfaces and stay out of the default build and installation.

`nvidia_pci` needs no input files. For `nvidia_board`, supply a GTX 960 VBIOS
and an HDMI EDID advertising 1080p60 (VIC 16) in that order. For example,
run `nvidia_board GTX960.rom HDMI.edid` in the AmigaOS shell.

### Checking the running interrupt modules

Build the separate PC integration test with
`cmake --build build-os4 --target interrupt_live`. In the OS4 KickLayout,
load these modules in order, adjusting the volume and path to your setup.

```text
MODULE Kickstart/devicetree.resource.kmod
MODULE Kickstart/interrupt.library.kmod
MODULE Kickstart/apic.intc.kmod
MODULE Kickstart/pcie.library.kmod
```

Boot that configuration and run `build-os4/tests/os4/interrupt_live` from
AmigaOS 4. It compares the same I/O APIC route through the legacy `main` v1
and shared `interrupt` v2 interfaces. It also reserves and releases local
APIC vectors for MSI and MSI-X. It leaves PCI devices untouched and does
not test interrupt delivery. Success prints `PC interrupt interfaces passed`
and returns zero.
