#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = ["hidapi>=0.14,<1"]
# ///
"""Debug Mini HID control for macOS, Windows and Linux. Device control and firmware updates."""

import argparse
import json
import os
import re
import struct
import sys
import time
from contextlib import closing
from pathlib import Path
from urllib.parse import urljoin
from urllib.request import urlopen

# Shared USB ID. Match the product, UUID and HID collection.
VID, PID = 0x1209, 0x0001
PRODUCT = "Debug Mini"
UUID = re.compile(r"[0-9a-f]{32}")


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def matches_product(name, revision):
    # Older product strings include a model suffix.
    return name == PRODUCT or (
        0x0300 <= revision <= 0x0310 and (name or "").startswith(PRODUCT + " ")
    )


def decode_status(raw):
    """DM01 is 64 bytes on USB. HIDAPI can include the zero report ID."""
    raw = bytes(raw)
    if len(raw) == 65 and raw[0] == 0:
        raw = raw[1:]
    check(len(raw) == 64 and raw[:4] == b"DM01", f"unknown report {raw[:8].hex()}")
    words = struct.unpack("<6Ii9I", raw)
    fields = [
        "magic",
        "uptime_ms",
        "flags",
        "vtref_mv",
        "vref_mv",
        "vout_mv",
        "current_ua",
        "cpu_hz",
        "mcan_hz",
        "can_state",
        "can_fault",
        "sent",
        "received",
        "gpio_a",
        "gpio_b",
        "gpio_y",
    ]
    result = dict(zip(fields, words))
    for i, name in enumerate(
        (
            "adc_ok",
            "ina_ok",
            "dap_ref_ok",
            "uart_ref_ok",
            "dap_enabled",
            "vout_enabled",
            "alert",
        )
    ):
        result[name] = bool(words[2] & (1 << i))
    result["switch"] = ("ADJ", "5V", "3V3", "invalid")[(words[2] >> 8) & 3]
    result["power_slewing"] = bool(words[2] & (1 << 15))
    result["power_armed"] = bool(words[2] & 1024)
    result["current_warning"] = bool(words[2] & 4096)
    result["timer_ok"] = bool(words[2] & 2048)
    result["power_continuous"] = bool(words[2] & (1 << 13))
    result["power_pending"] = bool(words[2] & (1 << 14))
    result["power_fault"] = (words[2] >> 16) & 15
    result["gpio_y"] = (words[15] & 63) << 2
    result["pwm_high_ticks"] = (words[15] >> 7) & 0xFFF
    result["target_mv"] = words[15] >> 19
    return result


def on_request(switch, mv):
    fixed = {"5V": 5000, "3V3": 3300}
    check(switch in ("ADJ", "5V", "3V3"), "invalid SW2 position")
    if switch == "ADJ":
        check(mv is not None and 1800 <= mv <= 5000, "ADJ requires --mv 1800..5000")
    else:
        check(mv is None or mv == fixed[switch], "voltage does not match SW2")
        mv = fixed[switch]
    return mv, ("ADJ", "5V", "3V3").index(switch)


def power_report(command, mv, arg):
    # HIDAPI and hidraw prepend the zero report ID.
    return struct.pack("<B4sII52x", 0, command, mv, arg)


def prepare_output(st, mv):
    mv, mode = on_request(st["switch"], mv)
    check(
        st["ina_ok"]
        and st["timer_ok"]
        and not st["alert"]
        and st["power_fault"] not in (2, 4),
        f"check power monitor and alert (fault={st['power_fault']})",
    )
    if st["power_armed"]:
        check(st["target_mv"] == mv or mode == 0, "voltage switch mismatch")
    else:
        check(st["vout_mv"] <= 150, "check external power or wait for VOUT <= 150 mV")
    return mv, mode


def wait_output(read, switch, mv):
    deadline = time.monotonic() + 30
    while True:
        st = read()
        check(
            st["ina_ok"] and not st["alert"] and not st["power_fault"],
            f"power monitor or fault (fault={st['power_fault']})",
        )
        check(st["switch"] == switch and st["target_mv"] == mv, "SW2 or target changed")
        check(
            st["power_pending"] or (st["power_armed"] and st["power_continuous"]),
            "output cancelled",
        )
        if (
            st["vout_enabled"]
            and not st["power_slewing"]
            and abs(st["vout_mv"] - mv) <= 120
        ):
            return st
        check(time.monotonic() < deadline, "VOUT verification timed out")
        time.sleep(0.02)


def is_control(info):
    # Identify interface 8 by number or vendor usage.
    interface = info.get("interface_number", -1)
    usage = (info.get("usage_page", 0), info.get("usage", 0))
    return (
        (info["vendor_id"], info["product_id"]) == (VID, PID)
        and matches_product(info["product_string"], info["release_number"])
        and UUID.fullmatch((info.get("serial_number") or "").lower()) is not None
        and interface in (-1, 8)
        and (usage == (0xFF31, 1) or (usage == (0, 0) and interface == 8))
    )


def identity(info):
    return {
        "product": PRODUCT,
        "serial": info["serial_number"].lower(),
        "bcdDevice": f"{info['release_number']:04x}",
    }


def snapshot(dev):
    # GET_REPORT is fresh even if old interrupt reports are queued.
    return decode_status(dev.get_feature_report(0, 65))


def send(dev, command, mv, arg):
    data = power_report(command, mv, arg)
    n = dev.send_feature_report(data)
    check(n == len(data), f"{command.decode()} feature write failed ({n}/65)")


def off(dev):
    send(dev, b"VOUT", 0, 0)
    st = snapshot(dev)
    check(
        not any(st[k] for k in ("vout_enabled", "power_armed", "power_pending")),
        "VOUT shutdown not confirmed",
    )
    return st


def enable(dev, initial, mv):
    mv, mode = prepare_output(initial, mv)
    try:
        send(dev, b"VON1", mv, mode)
        return wait_output(lambda: snapshot(dev), initial["switch"], mv)
    except BaseException as error:
        # A short or failed write can still have reached the device.
        try:
            off(dev)
        except (OSError, RuntimeError, ValueError) as cleanup:
            raise RuntimeError(
                f"{error}. VOUT shutdown unconfirmed ({cleanup})"
            ) from error
        raise


def read_info(dev, board):
    # Only a single Feature GET is redirected. Old versions stall INFO.
    try:
        send(dev, b"INFO", 0, 0)
        raw = bytes(dev.get_feature_report(0, 65))
        if len(raw) == 65 and raw[0] == 0:
            raw = raw[1:]
        check(len(raw) == 64 and raw[:4] == b"INFO", "missing INFO response")
    except (OSError, RuntimeError):
        if int(board["bcdDevice"], 16) >= 0x0312:
            raise
        return {**board, "version": None, "source": "USB"}
    product = raw[4:16].rstrip(b"\0").decode("ascii")
    version = raw[16:32].rstrip(b"\0").decode("ascii")
    serial = raw[32:64].decode("ascii")
    check(product == PRODUCT and serial == board["serial"], "INFO device mismatch")
    return {**board, "version": version, "source": "INFO"}


ROM_ID = (0x34B7, 0x0005)
XPI0 = 0x10000
FLASH_BASE = 0x80000000
OFFSET = 0x400
SECTOR = 4096


def load_update(filename, manifest):
    def fetch(location):
        if location.startswith(("https://", "http://")):
            with urlopen(location, timeout=20) as r:
                return r.read((1 << 20) + 1)
        return Path(location).read_bytes()

    release = None
    if not filename:
        manifest = manifest or os.environ.get("DEBUG_MINI_MANIFEST")
        if not manifest:
            here = Path(__file__).resolve().parent
            paths = [
                here / "firmware/latest.json",
                Path("firmware/latest.json"),
                here / "../../web/public/firmware/latest.json",
            ]
            manifest = next((str(p) for p in paths if p.is_file()), None)
        check(manifest, "specify --manifest URL, DEBUG_MINI_MANIFEST or a .bin file")
        release = json.loads(fetch(manifest))
        check(
            isinstance(release, dict)
            and release.get("product") == PRODUCT
            and isinstance(release.get("file"), str),
            "invalid Debug Mini release",
        )
        filename = (
            urljoin(manifest, release["file"])
            if manifest.startswith(("https://", "http://"))
            else str(Path(manifest).parent / release["file"])
        )
    image = fetch(filename)
    check(
        0x2C00 < len(image) <= (1 << 20) - OFFSET
        and struct.unpack_from("<4I", image) == (0xFCF90002, 5, 0x1000, 0)
        and struct.unpack_from("<I", image, 0xC14)[0] + 0x2C00 == len(image)
        and b"Debug Mini\0" in image
        and b"DMUPISP1" in image,
        "expected Debug Mini XIP BIN",
    )
    tag = re.search(rb"2651-(0\.\d+\.\d+-isp)\x00", image)
    check(tag, "missing firmware version")
    version = tag[1].decode("ascii")
    if release:
        check(
            release.get("version") == version
            and release.get("size", len(image)) == len(image),
            "BIN does not match latest.json",
        )
    return image, version


class Rom:
    """HPM5300 USB HID ISP. Report IDs 1/2, 515 data bytes, little-endian."""

    def __init__(self, dev):
        self.dev = dev

    def output(self, kind, payload=b""):
        report = struct.pack("<BBH", 1, kind, len(payload)) + payload
        report = report.ljust(516, b"\0")
        check(self.dev.write(report) == len(report), "ROM write failed")

    def receive(self, kind):
        raw = bytes(self.dev.read(516, 6000))
        check(
            len(raw) >= 4 and raw[0] == 2 and raw[1] == kind,
            f"ROM expected {kind:02x}, received {raw[:8].hex() or 'timeout'}",
        )
        n = int.from_bytes(raw[2:4], "little")
        check(n <= len(raw) - 4, "short ROM report")
        if kind == 0xA5:
            self.output(0xA1)
        return raw[4 : 4 + n]

    def command(self, op, args, kind=0, data=b""):
        packet = (
            bytes([op, len(args), kind, 0])
            + struct.pack(f"<{len(args)}I", *args)
            + data
        )
        self.output(0xA5, packet)
        self.receive(0xA1)

    def response(self, op):
        packet = self.receive(0xA5)
        check(
            len(packet) >= 8 and packet[0] == op,
            f"unexpected ROM response {packet[:8].hex()}",
        )
        status = struct.unpack_from("<I", packet, 4)[0]
        check(status == 0, f"ROM command {op} failed (status {status:#x})")

    def write(self, address, memory, data):
        # First packet has three arguments (496 bytes left), then 508 each.
        self.command(4, (address, len(data), memory), data=data[:496])
        for i in range(496, len(data), 508):
            self.command(4, (), 1, data[i : i + 508])
        self.response(4)

    def configure(self):
        self.write(0x200, 0, struct.pack("<III", 0xFCF90002, 5, 0x1000))
        self.command(3, (XPI0, 0x200), 2)
        self.response(3)

    def read(self, size):
        self.command(5, (FLASH_BASE, size, XPI0))
        self.response(5)
        result = bytearray()
        while len(result) < size:
            data = self.receive(0xA5)[4:]
            check(0 < len(data) <= size - len(result), "invalid ROM read length")
            result.extend(data)
        return result

    def program(self, image):
        self.configure()
        end = OFFSET + len(image)
        span = (end + SECTOR - 1) // SECTOR * SECTOR
        print("Reading affected sectors…", file=sys.stderr)
        expected = self.read(span)
        expected[OFFSET:end] = image
        print(f"Writing {len(image)} bytes at XPI0 + 0x400…", file=sys.stderr)
        self.write(FLASH_BASE + OFFSET, XPI0, expected[OFFSET:])
        print("Verifying…", file=sys.stderr)
        check(
            self.read(span) == expected,
            "Flash readback mismatch. Retry with --from-rom",
        )
        self.command(8, (0,), 1)
        self.response(8)


def wait_device(hid, usb_id, match, label):
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline:
        devices = [item for item in hid.enumerate(*usb_id) if match(item)]
        check(len(devices) < 2, f"multiple {label} devices")
        if devices:
            return devices[0]
        time.sleep(0.15)
    raise RuntimeError(f"waiting for {label} timed out. Check USB and HID permissions")


def enter_rom(dev, serial):
    st = snapshot(dev)
    if st["uptime_ms"] < 500:
        time.sleep((500 - st["uptime_ms"]) / 1000)
        st = snapshot(dev)
    check(
        not st["dap_enabled"] and st["can_state"] == 4,
        "stop DAP and CAN before updating",
    )
    payload = struct.pack(
        "<B8s32sI20x", 0, b"DMUPISP1", serial.encode(), st["uptime_ms"]
    )
    check(
        dev.send_feature_report(payload) == 65,
        "ROM entry rejected. Close CDC, DAP and CAN clients",
    )


def update(hid, args, info):
    image, version = load_update(args.parameter, args.manifest)
    sn = args.serial
    if info:
        sn = identity(info)["serial"]
        check(not hid.enumerate(*ROM_ID), "disconnect other HPM boot ROM devices first")
        with closing(hid.device()) as dev:
            open_app(dev, info)
            if not args.parameter:
                current = read_info(dev, identity(info))
                if current["version"] == version:
                    print(json.dumps({**current, "updated": False}))
                    return
            enter_rom(dev, sn)
    rom = wait_device(
        hid, ROM_ID, lambda i: i["product_string"] == "Boot ROM Open", "Boot ROM Open"
    )
    with closing(hid.device()) as dev:
        dev.open_path(rom["path"])
        Rom(dev).program(image)
    app = wait_device(
        hid,
        (VID, PID),
        lambda i: is_control(i) and (sn is None or identity(i)["serial"] == sn),
        PRODUCT,
    )
    with closing(hid.device()) as dev:
        open_app(dev, app)
        result = read_info(dev, identity(app))
        check(
            result["version"] == version
            or (
                result["version"] is None
                and result["bcdDevice"]
                == "".join(c.zfill(2) for c in version[:-4].split(".")[1:])
            ),
            "unexpected running version after reset",
        )
        print(json.dumps({**result, "updated": True, "verified": True}, indent=2))


def open_app(dev, info):
    dev.open_path(info["path"])
    check(
        dev.get_product_string() == info["product_string"]
        and dev.get_serial_number_string().lower() == identity(info)["serial"],
        "device changed during open",
    )


def run(hid, args):
    if args.from_rom:
        update(hid, args, None)
        return
    matches = [
        info
        for info in hid.enumerate(VID, PID)
        if is_control(info)
        and (args.serial is None or identity(info)["serial"] == args.serial)
    ]
    if args.action == "list":
        print(json.dumps([identity(info) for info in matches], indent=2))
        return
    check(
        matches,
        "no matching Debug Mini HID. Check USB, product name and HID permissions",
    )
    check(len(matches) == 1, "multiple devices. Use list and specify a unique --serial")
    info = matches[0]
    board = identity(info)
    if args.action == "update":
        update(hid, args, info)
        return
    with closing(hid.device()) as dev:
        open_app(dev, info)
        if args.action == "info":
            print(json.dumps(read_info(dev, board), indent=2))
            return
        if args.action == "watch":
            left = args.count
            while left is None or left > 0:
                data = dev.read(65, 2000)
                check(data, "timed out waiting for DM01")
                print(json.dumps({**board, **decode_status(data)}), flush=True)
                if left is not None:
                    left -= 1
            return
        st = snapshot(dev)
        if args.action == "on":
            check(info["release_number"] >= 0x0309, "on requires 0.3.9-isp or newer")
            st = enable(dev, st, args.mv)
        elif args.action == "off":
            st = off(dev)
        print(json.dumps({**board, **st}, indent=2))


def parse_args(argv=None):
    p = argparse.ArgumentParser(
        description=__doc__,
        allow_abbrev=False,
        epilog="on remains enabled after exit. Use off to disable. Select ADJ before plugging in for default off.",
    )
    p.add_argument(
        "action",
        choices=(
            "list",
            "info",
            "status",
            "watch",
            "monitor",
            "on",
            "off",
            "power",
            "update",
        ),
        nargs="?",
        default="status",
        help="default: status. watch emits JSON Lines",
    )
    p.add_argument(
        "--serial",
        type=str.lower,
        help="32 hex digits, required for multi-board selection and direct on/off",
    )
    p.add_argument("--mv", type=int, help="1800..5000 mV, required for ADJ on")
    p.add_argument("--count", type=int, help="watch only, stop after N reports")
    p.add_argument(
        "parameter", nargs="?", help="power on|off|set, or update [file.bin]"
    )
    p.add_argument("value", nargs="?", type=int, help="power set voltage in mV")
    p.add_argument(
        "--manifest", help="latest.json URL or path (or DEBUG_MINI_MANIFEST)"
    )
    p.add_argument(
        "--from-rom",
        action="store_true",
        help="update an already selected Boot ROM device",
    )
    a = p.parse_intermixed_args(argv)
    if a.action != "update" and (a.manifest or a.from_rom):
        p.error("--manifest and --from-rom are only for update")
    if a.action == "update" and a.parameter and a.manifest:
        p.error("choose a BIN file or --manifest")
    if a.action not in ("power", "update") and a.parameter is not None:
        p.error("unexpected argument")
    if a.value is not None and (a.action != "power" or a.parameter != "set"):
        p.error("only power set accepts a voltage argument")
    if a.action == "monitor":
        a.action = "watch"
    if a.action == "power":
        if a.parameter == "set":
            if a.value is None or a.mv is not None:
                p.error("use power set MILLIVOLTS")
            a.action, a.mv = "on", a.value
        elif a.parameter in ("on", "off"):
            a.action = a.parameter
        else:
            p.error("use power on, power off or power set MILLIVOLTS")

    if a.serial is not None and not UUID.fullmatch(a.serial):
        p.error("--serial must contain exactly 32 hex digits")
    if a.action in ("on", "off") and not a.serial and not a.parameter:
        p.error(f"{a.action} requires --serial")
    if a.mv is not None and (a.action != "on" or not 1800 <= a.mv <= 5000):
        p.error("--mv requires on and 1800..5000 mV")
    if a.count is not None and (a.action != "watch" or a.count < 1):
        p.error("--count is only for watch and must be positive")
    return a


def main():
    args = parse_args()
    try:
        import hid

        if not hasattr(hid, "device"):
            raise ImportError("incompatible hid module")
    except ImportError as error:
        sys.exit(
            f"Install hidapi with '{sys.executable} -m pip install hidapi' ({error})"
        )
    try:
        run(hid, args)
    except (RuntimeError, OSError, ValueError) as error:
        sys.exit(f"minictl: {error}")
    except KeyboardInterrupt:
        sys.exit(130)


if __name__ == "__main__":
    main()
