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

Build the test commands with the 68k toolchain from the tools checkout.

```sh
cmake -S tests/m68k -B build-irq -DCMAKE_BUILD_TYPE=Release \
    -DM68K_CPU=custom -DM68K_FPU=custom -DM68K_CRT=custom
cmake --build build-irq --target m68k-interrupt-tests
```

Use a disposable AmigaOS 3 disk in QEMU with the current PC extension ROM.
Copy `APICCheck`, `CIACheck` and `PCIIRQCheck` from `build-irq/` to `SYS:`. Add
`-device edu,addr=1a.0` to the Q35 command line, leaving slot 1a free for
[QEMU’s EDU test device](https://www.qemu.org/docs/master/specs/edu.html).
Run these commands from the AmigaDOS Shell.

```text
SYS:APICCheck
Type SYS:APICResult
SYS:CIACheck
SYS:PCIIRQCheck
```

`APICCheck` calls `interrupt.library` directly. It resolves an I/O APIC
route and allocates four aligned MSI vectors. It queues an interrupt on
a masked vector before adding a higher-priority server. On unmask, that
server must run first and claim the interrupt. The other server must
still run. A second request queued before removing the higher-priority
server must reach only the remaining server.

It also checks that changing the CPU route, pending bit or active bit
on an idle vector leaves it free for reuse after release. A successful
run writes `PASS` to `SYS:APICResult`.

Return message vectors through the API that allocated them. The legacy
names `apic.intc` and `gic400.library` share allocations with each other.
`APICCheck` verifies that neither can release a vector reserved through
`interrupt.library` v2 and that v2 leaves legacy allocations intact.

`CIACheck` uses an idle vector on each of `ciaa.resource` and `ciab.resource`.
It checks vector ownership, masking, cancellation, nested Exec Disable/Enable,
callback registers and level-6 delivery. Each callback raises a second request.
The test then passes a request from CIA-A to CIA-B and back. Expect
`PASS CIA-A and CIA-B`. The PC resources use local software interrupts
16–31 through `apic.intc`. They do not consume PCI message vectors.

Run `PCIIRQCheck` **only in the QEMU test guest**.
It programs EDU and briefly stops and restarts the system timer.

On the tested Q35 configuration, slot 1a prints `INTx IRQ 48, existing servers 1`.
That line already serves HPET. For comparison, boot with `-device edu,addr=06.0`
instead to exercise an unshared input. Both runs should print
`PASS INTx and MSI through both PCI names` and return zero. The test checks
deferred delivery across Exec Disable/Enable, repeated acknowledgement,
INTx while the timer is stopped, and vector cleanup.

The compatibility check obtains EDU through `pcie.library`, registers a
server through `bcmpcie.library` and closes the alias. Both INTx and MSI
must still work until the original server is removed through `pcie.library`.
The callback checks that A5 contains its own entry address. On the shared
INTx line, an observer checks that the PCI server acknowledges EDU before
or after the observer runs, according to the server's Exec priority.
For INTx the handler masks EDU while its request is pending. The task
checks that it can unmask EDU after acknowledgement.

### USB interrupts across a warm reboot

The automated test creates a fresh 64 MiB disk for each xHCI interrupt
mode. It runs `CIACheck`, `PCIIRQCheck` and `APICCheck` before and after
Exec ColdReboot and checks the installed xHCI and SATA drivers through
`pcie.library`. The reboot command saves the first APIC result as
`SYS:APICBefore` so each boot must produce its own passing result.

In INTx mode the USB controller, HPET and EDU share IRQ 48. After reboot,
four USB mouse reports must each complete and prompt another transfer.
The runner then connects a USB tablet, sends an absolute pointer event
and checks that the guest submits another read. After unplugging the
tablet it checks that xHCI releases the slot and the original mouse
still responds. This test runs from the Shell without Workbench or MUI.

Run from the tools checkout with the emulator checkout one directory above.
Use a current PC build with USB enabled and supply your own Kickstart.
The host needs Python 3, amitools (`rdbtool` and `xdftool`), `dtc` and
`qemu-system-x86_64` with xHCI tracing. Tested with QEMU 11.1.3 and
amitools 0.11.0.

```sh
dtc -I dts -O dtb -o build-irq/q35.dtb ../scripts/q35-black.dts
python3 tests/m68k/q35.py --binaries build-irq --dtb build-irq/q35.dtb \
    --kernel ../build-q35-bootstrap/Emu68.img.gz \
    --bootstrap ../build-amigaos/AROSBootstrap-runtime/AROSBootstrap \
    --kickstart ../build-amigaos/A1200.47.115.q35.rom
```

The default runs INTx, MSI and MSI-X under TCG with PPC enabled. Use
`--mode msix` for one mode or `--accel kvm` for a 68k-only KVM run.
Keep `Q35IRQReboot` on the disposable test disk. The script creates the
one-shot file that arms it and deletes the temporary disk on exit.

On Linux with Python 3.10 or later and QEMU's `ivshmem-doorbell` device,
add `--doorbell` to test two MSI-X vectors alongside any xHCI mode.
The runner connects the device to itself using private file descriptors.
Under TCG it sets `-cpu max,phys-bits=38` to keep the device's 64-bit BAR
within the PC address range.

On each boot, `MSIXCheck` masks one vector and signals both. Only the
other vector should fire. The masked vector must show up in the pending
bit array and fire once when unmasked. The test then swaps the vectors.

After both vectors drain, the test removes one server and signals both
vectors again. The remaining server should keep running. The replacement
uses a different callback and data pointer. It must receive the pending
interrupt once on the original IRQ. A late removal request from the old
server must leave the new one active. Each callback checks the IRQ in D0,
its data in A1, its entry address in A5 and ExecBase in A6.

Finally the test frees the drained pair with both servers still attached
and allocates a single vector. The unused entry must stay masked. The new
server must remain idle until signalled and then receive one interrupt.
None of the previous servers should run again.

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
APIC vectors for MSI and MSI-X. It sets `INTA_Pending` on a reserved vector
and checks masking, deferred delivery through Exec, and the callback order
with one and two servers. PCI devices remain untouched. Hardware interrupt
delivery needs a separate test. Success prints `PC interrupt interfaces passed`
and returns zero.
