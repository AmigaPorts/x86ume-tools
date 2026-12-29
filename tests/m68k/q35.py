#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Exercise the installed 68k PC interrupt drivers across an AmigaOS warm reboot."""
import argparse
from contextlib import ExitStack
import gzip
import json
import os
from pathlib import Path
import re
import shutil
import socket
import struct
import subprocess
import tempfile
import time


MODES = {
    "intx": ("msi=off,msix=off", 1, 2),
    "msi": ("msi=on,msix=off", 2, 1),
    "msix": ("msi=off,msix=on", 4, 1),
}


def make_disk(work, binaries, doorbell):
    # All state including the one-shot reboot marker stays on a new FFS partition.
    (work / "Startup-Sequence").write_text("""FailAt 100
If Exists SYS:Q35-IRQ-Reboot-Once
  If Exists SYS:MSIXCheck
    SYS:MSIXCheck >SYS:PairBefore
  EndIf
  SYS:CIACheck >SYS:CIABefore
  SYS:PCIIRQCheck >SYS:Before
Else
  If Exists SYS:MSIXCheck
    SYS:MSIXCheck >SYS:PairAfter
  EndIf
  SYS:CIACheck >SYS:CIAAfter
  SYS:PCIIRQCheck >SYS:After
EndIf
SYS:APICCheck
SYS:Q35IRQReboot
""")
    (work / "Q35-IRQ-Reboot-Once").write_text("once\n")
    subprocess.run(["rdbtool", "test.raw", "create", "size=64Mi", "+", "init", "rdb_cyls=32",
                    "+", "add", "name=DH0", "bootable=true", "dostype=DOS1"], cwd=work, check=True)
    extra = ["+", "write", binaries / "MSIXCheck", "MSIXCheck"] if doorbell else []
    subprocess.run(["xdftool", "test.raw", "open", "part=DH0", "+", "format", "IRQCheck", "ffs",
                    "+", "makedir", "S", "+", "write", "Startup-Sequence", "S/Startup-Sequence",
                    "+", "write", "Q35-IRQ-Reboot-Once", "Q35-IRQ-Reboot-Once",
                    "+", "write", binaries / "APICCheck", "APICCheck",
                    "+", "write", binaries / "CIACheck", "CIACheck",
                    "+", "write", binaries / "PCIIRQCheck", "PCIIRQCheck",
                    "+", "write", binaries / "Q35IRQReboot", "Q35IRQReboot", *extra], cwd=work, check=True)


def qmp(stream, command, **args):
    stream.write(json.dumps({"execute": command, "arguments": args}).encode() + b"\n")
    while True:
        response = json.loads(stream.readline())
        if "error" in response:
            raise RuntimeError(response["error"])
        if "return" in response:
            return response["return"]


def wait_for(predicate, description, timeout):
    deadline = time.monotonic() + timeout
    while not predicate():
        if time.monotonic() >= deadline:
            raise RuntimeError("Timed out waiting for " + description)
        time.sleep(0.1)


def hid_report(stream, trace, slot, event):
    offset = trace.stat().st_size
    complete = rb"usb_xhci_queue_event .*ER_TRANSFER, CC_SUCCESS, .*c 0x%02x038001" % slot
    request = rb"usb_xhci_xfer_start .*slotid %d, epid 3," % slot
    qmp(stream, "input-send-event", events=[event])
    wait_for(lambda: re.search(complete + rb"[\s\S]*?" + request, trace.read_bytes()[offset:]),
             f"slot {slot} HID completion and resubmission", 10)


def exercise_usb(work, stream):
    serial = work / "serial"
    trace = work / "trace"
    wait_for(lambda: serial.read_bytes().count(b"[Emu68] Search done.") == 2, "second ROM scan", 120)

    # QEMU enumerates the keyboard first and the mouse second. Check the
    # transfer event and a fresh request on the same slot and endpoint.
    request = rb"usb_xhci_xfer_start .*slotid 2, epid 3,"

    def ready():
        data = trace.read_bytes()
        stop = data.rfind(b"usb_xhci_stop")
        start = data.rfind(b"usb_xhci_run ")
        return start > stop >= 0 and re.search(request, data[start:])

    wait_for(ready, "USB mouse after reboot", 30)
    if not any(m["current"] and m["name"] == "QEMU HID Mouse" for m in qmp(stream, "query-mice")):
        raise RuntimeError("USB mouse is not active")

    motion = {"type": "rel", "data": {"axis": "x", "value": 13}}
    for _ in range(4):
        hid_report(stream, trace, 2, motion)

    # The next free xHCI slot is 3. Wait for the guest to bind the new HID
    # and submit a read before sending an absolute pointer event.
    offset = trace.stat().st_size
    qmp(stream, "device_add", driver="usb-tablet", bus="usb.0", id="tablet")
    wait_for(lambda: re.search(rb"usb_xhci_xfer_start .*slotid 3, epid 3,", trace.read_bytes()[offset:]),
             "tablet interrupt request", 10)
    hid_report(stream, trace, 3, {"type": "abs", "data": {"axis": "x", "value": 12000}})

    offset = trace.stat().st_size
    qmp(stream, "device_del", id="tablet")
    wait_for(lambda: b"usb_xhci_slot_disable slotid 3\n" in trace.read_bytes()[offset:],
             "tablet slot release", 10)
    hid_report(stream, trace, 2, motion)

    # Allow the second Shell pass to finish and FFS to flush its files.
    time.sleep(6)


def setup_doorbell(stack, args):
    # QEMU ivshmem protocol v0, one peer (ID zero) ringing its own
    # doorbells. Pass the descriptors before QEMU starts. No listener.
    # https://www.qemu.org/docs/master/specs/ivshmem-spec.html
    server, device = socket.socketpair()
    stack.enter_context(server)
    stack.enter_context(device)
    server.sendall(struct.pack("<qq", 0, 0))

    with tempfile.TemporaryFile() as memory:
        memory.truncate(1024 * 1024)
        socket.send_fds(server, [struct.pack("<q", -1)], [memory.fileno()])

    for _ in range(2):
        event = os.eventfd(0, os.EFD_NONBLOCK)
        try:
            socket.send_fds(server, [struct.pack("<q", 0)], [event])
        finally:
            os.close(event)

    args.extend(["-chardev", f"socket,id=loop,fd={device.fileno()}",
                 "-device", "ivshmem-doorbell,chardev=loop,vectors=2,addr=06.0"])
    return (device.fileno(),)


def check_ahci_handoff(trace):
    # SeaBIOS starts both controllers. Each subsequent startup must follow
    # a shutdown of both controllers, including across the warm reboot.
    changes = {b"19.0": [], b"1f.2": []}
    command = re.compile(rb"pci_cfg_write ich9-ahci 00:(\S+) @0x4 <- (0x[0-9a-fA-F]+)")
    with trace.open("rb") as log:
        for line, event in enumerate(log, 1):
            match = command.search(event)
            if match and match[1] in changes:
                edges = changes[match[1]]
                if bool(int(match[2], 16) & 4) != bool(len(edges) % 2):
                    edges.append(line)

    if any(len(edges) != 5 for edges in changes.values()):
        raise RuntimeError(f"Expected firmware start and two AHCI stop/start cycles: {changes}")

    for stop in (1, 3):
        if max(edges[stop - 1] for edges in changes.values()) > min(edges[stop] for edges in changes.values()):
            raise RuntimeError(f"Expected both AHCI controllers active before handoff: {changes}")
        if max(edges[stop] for edges in changes.values()) > min(edges[stop + 1] for edges in changes.values()):
            raise RuntimeError(f"AHCI bus mastering resumed before both controllers stopped: {changes}")


def boot(work, mode, accel, doorbell, dual_ahci):
    cpu = "max" if accel == "tcg" else "host,host-phys-bits=off,phys-bits=38"
    if doorbell and accel == "tcg":
        # Keep the 64-bit shared memory BAR within the PC physical window.
        cpu = "max,phys-bits=38"

    flags = "enable_cache kickstart=kick.rom"
    if accel == "tcg":
        flags += " ppc_enable"
    args = [
        "qemu-system-x86_64", "-machine", "q35", "-accel", accel, "-cpu", cpu,
        "-m", "4G", "-smp", "4", "-vga", "std", "-display", "none", "-nic", "none",
        "-device", "qemu-xhci,id=usb,addr=1a.0," + MODES[mode][0], "-device", "edu,addr=1b.0",
        "-device", "usb-kbd,bus=usb.0", "-device", "usb-mouse,bus=usb.0",
        "-kernel", "Emu68.img", "-initrd", "AROSBootstrap,kick.rom,q35.dtb", "-append", flags,
        "-drive", "file=test.raw,format=raw,if=none,id=test",
        "-device", "ide-hd,drive=test,bus=ide.0" + (",bootindex=1" if dual_ahci else ""),
        "-serial", "file:serial", "-monitor", "none", "-no-reboot", "-qmp", "stdio",
        "-trace", "enable=usb_xhci_*",
    ]
    if dual_ahci:
        args.extend(["-device", "ich9-ahci,id=extra,addr=19.0",
                     "-drive", "file=null-co://,if=none,id=blank,format=raw",
                     "-device", "ide-hd,drive=blank,bus=extra.0,bootindex=2",
                     "-trace", "enable=pci_cfg_write"])

    host, guest = socket.socketpair()
    with host, guest, (work / "trace").open("wb") as log, ExitStack() as stack:
        fds = setup_doorbell(stack, args) if doorbell else ()
        vm = stack.enter_context(subprocess.Popen(args, cwd=work, stdin=guest, stdout=guest,
                                                  stderr=log, pass_fds=fds))
        guest.close()
        try:
            host.settimeout(10)
            with host.makefile("rwb", buffering=0) as stream:
                if "QMP" not in json.loads(stream.readline()):
                    raise RuntimeError("Missing QMP greeting")
                qmp(stream, "qmp_capabilities")
                exercise_usb(work, stream)
                qmp(stream, "quit")
            if vm.wait(timeout=10):
                raise RuntimeError("QEMU failed")
        finally:
            if vm.poll() is None:
                vm.kill()


def check(work, mode, doorbell):
    _, vector, peers = MODES[mode]
    serial = (work / "serial").read_bytes()
    if serial.count(b"Build ID:") != 1 or serial.count(b"[Emu68] Search done.") != 2:
        raise RuntimeError("Expected two AmigaOS sessions in one PC boot")

    for phase in ("Before", "After"):
        reports = [
            ("APICBefore" if phase == "Before" else "APICResult", "PASS"),
            ("CIA" + phase, "PASS CIA-A and CIA-B"),
            (phase, f"INTx IRQ 48, existing servers {peers}\nPASS INTx and MSI through both PCI names"),
            ("Drivers" + phase, f"xHCI type {vector} IRQ 48, AHCI MSI, EDU released"),
        ]
        if doorbell:
            reports.append(("Pair" + phase,
                            "PASS MSI-X pair, server replacement, callback registers and reallocation"))

        for name, expected in reports:
            subprocess.run(["xdftool", "test.raw", "open", "part=DH0", "+", "read", name, name],
                           cwd=work, check=True)
            actual = (work / name).read_text().strip()
            if actual != expected:
                raise RuntimeError(f"{name} expected {expected!r}, got {actual!r}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("binaries", "kernel", "bootstrap", "kickstart", "dtb"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--mode", choices=MODES)
    parser.add_argument("--accel", choices=("tcg", "kvm"), default="tcg")
    parser.add_argument("--doorbell", action="store_true", help="also check a pair of MSI-X vectors on Linux")
    parser.add_argument("--dual-ahci", action="store_true", help="check PCI bus master ordering with two SATA controllers")
    args = parser.parse_args()

    if args.doorbell and not hasattr(os, "eventfd"):
        parser.error("--doorbell requires Linux with Python 3.10 or later")

    for mode in ([args.mode] if args.mode else MODES):
        print(f"Testing xHCI {mode} on {args.accel}", flush=True)
        with tempfile.TemporaryDirectory(prefix="q35-irq-") as directory:
            work = Path(directory)
            with gzip.open(args.kernel, "rb") as kernel, (work / "Emu68.img").open("wb") as output:
                shutil.copyfileobj(kernel, output)
            shutil.copyfile(args.bootstrap, work / "AROSBootstrap")
            shutil.copyfile(args.kickstart, work / "kick.rom")
            shutil.copyfile(args.dtb, work / "q35.dtb")
            make_disk(work, args.binaries.resolve(), args.doorbell)
            try:
                boot(work, mode, args.accel, args.doorbell, args.dual_ahci)
                if args.dual_ahci:
                    check_ahci_handoff(work / "trace")
                check(work, mode, args.doorbell)
            except Exception:
                for name in ("serial", "trace"):
                    log = work / name
                    if log.exists():
                        print(log.read_bytes()[-800:].decode(errors="replace"), flush=True)
                raise
            pair = ", MSI-X pair" if args.doorbell else ""
            if args.dual_ahci:
                pair += ", dual AHCI handoff"
            print(f"PASS {mode} on {args.accel}, APIC, CIA and PCI{pair} on both boots, "
                  "tablet hotplug and mouse input before and after removal", flush=True)


if __name__ == "__main__":
    main()
