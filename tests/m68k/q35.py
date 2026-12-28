#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Exercise the installed 68k PC interrupt drivers across an AmigaOS warm reboot."""
import argparse
import gzip
import json
from pathlib import Path
import re
import shutil
import socket
import subprocess
import tempfile
import time


MODES = {
    "intx": ("msi=off,msix=off", 1, 2),
    "msi": ("msi=on,msix=off", 2, 1),
    "msix": ("msi=off,msix=on", 4, 1),
}


def make_disk(work, binaries):
    # All state including the one-shot reboot marker stays on a new FFS partition.
    (work / "Startup-Sequence").write_text("""FailAt 100
If Exists SYS:Q35-IRQ-Reboot-Once
  SYS:CIACheck >SYS:CIABefore
  SYS:PCIIRQCheck >SYS:Before
Else
  SYS:CIACheck >SYS:CIAAfter
  SYS:PCIIRQCheck >SYS:After
EndIf
SYS:Q35IRQReboot
""")
    (work / "Q35-IRQ-Reboot-Once").write_text("once\n")
    subprocess.run(["rdbtool", "test.raw", "create", "size=64Mi", "+", "init", "rdb_cyls=32",
                    "+", "add", "name=DH0", "bootable=true", "dostype=DOS1"], cwd=work, check=True)
    subprocess.run(["xdftool", "test.raw", "open", "part=DH0", "+", "format", "IRQCheck", "ffs",
                    "+", "makedir", "S", "+", "write", "Startup-Sequence", "S/Startup-Sequence",
                    "+", "write", "Q35-IRQ-Reboot-Once", "Q35-IRQ-Reboot-Once",
                    "+", "write", binaries / "CIACheck", "CIACheck",
                    "+", "write", binaries / "PCIIRQCheck", "PCIIRQCheck",
                    "+", "write", binaries / "Q35IRQReboot", "Q35IRQReboot"], cwd=work, check=True)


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


def exercise_usb(work, stream):
    serial = work / "serial"
    trace = work / "trace"
    wait_for(lambda: serial.read_bytes().count(b"[Emu68] Search done.") == 2, "second ROM scan", 120)

    # QEMU enumerates the keyboard first and the mouse second. Check the
    # transfer event and a fresh request on the same slot and endpoint.
    request = rb"usb_xhci_xfer_start .*slotid 2, epid 3,"
    complete = rb"usb_xhci_queue_event .*ER_TRANSFER, CC_SUCCESS, .*c 0x02038001"

    def ready():
        data = trace.read_bytes()
        stop = data.rfind(b"usb_xhci_stop")
        start = data.rfind(b"usb_xhci_run ")
        return start > stop >= 0 and re.search(request, data[start:])

    wait_for(ready, "USB mouse after reboot", 30)
    if not any(m["current"] and m["name"] == "QEMU HID Mouse" for m in qmp(stream, "query-mice")):
        raise RuntimeError("USB mouse is not active")

    for _ in range(4):
        offset = trace.stat().st_size
        qmp(stream, "input-send-event", events=[{"type": "rel", "data": {"axis": "x", "value": 13}}])
        wait_for(lambda: re.search(complete + rb"[\s\S]*?" + request, trace.read_bytes()[offset:]),
                 "mouse completion and resubmission", 10)

    # Allow the second Shell pass to finish and FFS to flush its files.
    time.sleep(6)


def boot(work, mode, accel):
    cpu = "max" if accel == "tcg" else "host,host-phys-bits=off,phys-bits=38"
    flags = "enable_cache kickstart=kick.rom"
    if accel == "tcg":
        flags += " ppc_enable"
    args = [
        "qemu-system-x86_64", "-machine", "q35", "-accel", accel, "-cpu", cpu,
        "-m", "4G", "-smp", "4", "-vga", "std", "-display", "none", "-nic", "none",
        "-device", "qemu-xhci,id=usb,addr=1a.0," + MODES[mode][0], "-device", "edu,addr=1b.0",
        "-device", "usb-kbd,bus=usb.0", "-device", "usb-mouse,bus=usb.0",
        "-kernel", "Emu68.img", "-initrd", "AROSBootstrap,kick.rom,q35.dtb", "-append", flags,
        "-drive", "file=test.raw,format=raw,if=none,id=test", "-device", "ide-hd,drive=test,bus=ide.0",
        "-serial", "file:serial", "-monitor", "none", "-no-reboot", "-qmp", "stdio",
        "-trace", "enable=usb_xhci_*",
    ]
    host, guest = socket.socketpair()
    with host, guest, (work / "trace").open("wb") as log, subprocess.Popen(
            args, cwd=work, stdin=guest, stdout=guest, stderr=log) as vm:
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


def check(work, mode):
    _, vector, peers = MODES[mode]
    serial = (work / "serial").read_bytes()
    if serial.count(b"Build ID:") != 1 or serial.count(b"[Emu68] Search done.") != 2:
        raise RuntimeError("Expected two AmigaOS sessions in one PC boot")

    for phase in ("Before", "After"):
        for name, expected in (
            ("CIA" + phase, "PASS CIA-A and CIA-B"),
            (phase, f"INTx IRQ 48, existing servers {peers}\nPASS INTx and MSI"),
            ("Drivers" + phase, f"xHCI type {vector} IRQ 48, AHCI MSI, EDU released"),
        ):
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
    args = parser.parse_args()

    for mode in ([args.mode] if args.mode else MODES):
        print(f"Testing xHCI {mode} on {args.accel}", flush=True)
        with tempfile.TemporaryDirectory(prefix="q35-irq-") as directory:
            work = Path(directory)
            with gzip.open(args.kernel, "rb") as kernel, (work / "Emu68.img").open("wb") as output:
                shutil.copyfileobj(kernel, output)
            shutil.copyfile(args.bootstrap, work / "AROSBootstrap")
            shutil.copyfile(args.kickstart, work / "kick.rom")
            shutil.copyfile(args.dtb, work / "q35.dtb")
            make_disk(work, args.binaries.resolve())
            try:
                boot(work, mode, args.accel)
                check(work, mode)
            except Exception:
                for name in ("serial", "trace"):
                    log = work / name
                    if log.exists():
                        print(log.read_bytes()[-800:].decode(errors="replace"), flush=True)
                raise
            print(f"PASS {mode} on {args.accel}, CIA and PCI on both boots, four USB reports", flush=True)


if __name__ == "__main__":
    main()
