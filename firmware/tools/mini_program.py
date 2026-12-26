#!/usr/bin/env python3
"""Program Debug Mini Rev2651 through J101. Each invocation needs a new log directory."""

import argparse
import hashlib
import os
import re
import struct
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.getenv("HPM_SDK_BASE", ROOT.parent / "third_party/hpm_sdk-v1.13.0"))
OCD = os.getenv("OPENOCD", "openocd")
SIZE = 1 << 20
OFFSET = 0x400
SECTOR = 4096


def require(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def sha(blob):
    return hashlib.sha256(blob).hexdigest()


def compose(before, image):
    require(len(before) == SIZE, "backup is not 1 MiB")
    require(0x2C00 < len(image) <= SIZE - OFFSET, "unexpected image size")
    require(
        struct.unpack_from("<4I", image) == (0xFCF90002, 5, 0x1000, 0),
        "wrong NOR option block",
    )
    require(image[0xC00:0xC04] == bytes.fromhex("bf109000"), "boot header missing")
    require(struct.unpack_from("<I", image, 0xC20)[0] == 0x80003000, "unexpected entry")
    result = bytearray(before)
    result[OFFSET : OFFSET + len(image)] = image
    return bytes(result)


def run(o):
    work = o.output.resolve()
    work.mkdir(mode=0o700, parents=True, exist_ok=False)
    env = {**os.environ, "DM_FTDI_SERIAL": o.ftdi, "DM_OUT": str(work)}

    def ocd(label, commands, *, flash=False, speed=6000):
        argv = [
            OCD,
            "-s",
            str(SDK / "boards/openocd"),
            "-f",
            str(ROOT / "tools/mini_ftdi.cfg"),
        ]
        if flash:
            argv += [
                "-f",
                "boards/hpm5300evk.cfg",
                "-c",
                "hpm5321.cpu0 configure -work-area-phys 0 -work-area-size 0x20000 -work-area-backup 1",
            ]
        steps = ["set dir $::env(DM_OUT)", f"adapter speed {speed}", "init", "halt"]
        if o.uuid:
            for i in range(4):
                expected = o.uuid[8 * i : 8 * i + 8]
                steps.append(
                    f'if {{[read_memory {0xF3050160 + i * 4:#x} 32 1] != 0x{expected}}} {{resume; error "UUID mismatch"}}'
                )
        if flash:
            steps += [
                "init_clock",
                "flash probe 0",
                "set bank [lindex [flash list] 0]",
                'if {[dict get $bank size] != 0x100000 || [dict get $bank base] != 0x80000000 || [dict get $bank driver] ne "hpm_xpi"} {error "flash geometry mismatch"}',
            ]
        for step in steps + commands + ["shutdown"]:
            argv.extend(["-c", step])
        result = subprocess.run(
            argv,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            check=False,
            timeout=90,
        )
        (work / f"{label}.log").write_text(result.stdout)
        require(
            result.returncode == 0
            and "Error:" not in result.stdout
            and "0x1000563d" in result.stdout.lower(),
            result.stdout[-1800:],
        )
        return result.stdout

    if o.action == "identify":
        text = ocd(
            "identify",
            ["reg pc", "reg misa", "mdw 0xf3050100", "mdw 0xf3050160 4", "resume"],
            speed=1000,
        )
        print(text)
        return
    (work / "uuid.txt").write_text(o.uuid + "\n")

    def reset():
        ocd(
            "reboot",
            ["mww 0xf410001c 12000000", "mdw 0xf410001c", "resume"],
            speed=1000,
        )
        time.sleep(1.6)

    if o.action == "reset":
        reset()
        return
    if o.action == "flash":
        image = (ROOT / "build/flash_xip/output/demo.bin").read_bytes()
        compose(bytes(SIZE), image)
        (work / "application.bin").write_bytes(image)
    if o.action == "restore":
        restored = o.restore_dir.resolve()
        require(
            (restored / "uuid.txt").read_text().strip() == o.uuid,
            "backup belongs to a different board",
        )
        backup = (restored / "original.bin").read_bytes()
        require(
            len(backup) == SIZE
            and sha(backup) == (restored / "original.sha256").read_text().strip(),
            "invalid backup",
        )
    # Reset the application before OpenOCD uses its work area.
    reset()
    ocd(
        "backup",
        [
            "flash read_bank 0 $dir/original.bin 0 1048576",
            "flash read_bank 0 $dir/check.bin 0 1048576",
        ],
        flash=True,
    )
    before = (work / "original.bin").read_bytes()
    require(
        len(before) == SIZE and before == (work / "check.bin").read_bytes(),
        "two backup reads did not match",
    )
    (work / "original.sha256").write_text(sha(before) + "\n")
    print(f"Backup verified {sha(before)}", flush=True)
    if o.action == "backup":
        reset()
        return
    target = compose(before, image) if o.action == "flash" else backup
    if target != before:
        # Preserve the first KiB and the last sector's suffix on application installs.
        end = (
            SIZE
            if o.action == "restore"
            else (len(image) + OFFSET + SECTOR - 1) // SECTOR * SECTOR
        )
        (work / "sectors.bin").write_bytes(target[:end])
        ocd(
            "program",
            [
                "flash write_image erase $dir/sectors.bin 0x80000000 bin",
                "flash read_bank 0 $dir/after.bin 0 1048576",
            ],
            flash=True,
        )
        actual = (work / "after.bin").read_bytes()
        require(actual == target, "full flash comparison failed, CPU held for recovery")
        print(
            f"Verified readback {len(actual)} bytes, span {end}, sha256 {sha(actual)}"
        )
    else:
        print("Image already matches, skipping erase and write")
    reset()


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument(
        "action",
        choices=["identify", "backup", "flash", "restore", "reset"],
    )
    p.add_argument("--ftdi", required=True)
    p.add_argument("--uuid")
    p.add_argument("--output", required=True, type=Path)
    p.add_argument("--restore-dir", type=Path)
    p.add_argument("--write-flash", action="store_true")
    a = p.parse_args()
    if a.action != "identify" and not re.fullmatch("[0-9A-Fa-f]{32}", a.uuid or ""):
        p.error("supply the probe board's 32-hex-digit --uuid")
    if a.action in ("flash", "restore") and not a.write_flash:
        p.error("explicit --write-flash required")
    if a.action == "restore" and not a.restore_dir:
        p.error("supply --restore-dir from the original backup")
    if a.uuid:
        a.uuid = a.uuid.lower()
    os.umask(0o077)
    run(a)
