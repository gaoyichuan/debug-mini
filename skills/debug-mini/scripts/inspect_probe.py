#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = ["hidapi>=0.14,<1"]
# ///
"""Read Debug Mini identity, interfaces and sampled power telemetry as JSON."""

import argparse
import json
import sys
import time
from contextlib import closing
from pathlib import Path
from statistics import fmean

# The ZIP places the release CLI beside this script.
HERE = Path(__file__).resolve().parent
TOOLS = HERE if (HERE / "minictl.py").is_file() else HERE / "../../../firmware/tools"
if not (TOOLS / "minictl.py").is_file():
    sys.exit("Extract the complete Debug Mini skill ZIP, including scripts/minictl.py")
sys.path.insert(0, str(TOOLS))
import minictl as mini

POWER_FAULTS = ("ok", "alert", "overvoltage", "monitor", "timer", "overcurrent", "undervoltage")
CAN_STATES = ("active", "warning", "passive", "bus_off", "stopped", "rejoining")
CAN_FAULTS = ("ok", "timeout", "off_bus", "bad_event", "event_lost", "usb_failed", "tx_failed")


def label(names, code):
    return names[code] if 0 <= code < len(names) else f"unknown_{code}"


def linux_ports(serial, usb=Path("/sys/bus/usb/devices")):
    ports = {}
    for node in usb.glob("*/serial"):
        try:
            if node.read_text().strip().lower() != serial:
                continue
            for interface in node.parent.glob("*:*/interface"):
                name = interface.read_text().strip()
                if name in ("Debug Mini UART", "Debug Mini AUX", "Debug Mini RS485"):
                    for tty in interface.parent.glob("tty/ttyACM*"):
                        ports[name.split()[-1]] = "/dev/" + tty.name
                elif name == "gs_usb":
                    ports["CAN"] = sorted(p.name for p in interface.parent.glob("net/*"))
        except OSError:
            continue
    return ports


def stats(values):
    return {"min": min(values), "mean": round(fmean(values), 3), "max": max(values)}


def summarize(samples):
    last = samples[-1]
    valid = [s for s in samples if s["ina_ok"]]
    result = {
        "samples": len(samples),
        "valid_samples": len(valid),
        "elapsed_ms": (last["uptime_ms"] - samples[0]["uptime_ms"]) % (1 << 32),
        "switch": last["switch"],
        "target_mv": last["target_mv"],
        "vout_enabled": last["vout_enabled"],
        "power_slewing": last["power_slewing"],
        "vout_mv": stats([s["vout_mv"] for s in valid]) if valid else None,
        "current_ma": stats([s["current_ua"] / 1000 for s in valid]) if valid else None,
        "power_faults": sorted(
            {label(POWER_FAULTS, s["power_fault"]) for s in samples if s["power_fault"]}
        ),
        "alert": any(s["alert"] for s in samples),
        "current_warning": any(s["current_warning"] for s in samples),
        "can_state": label(CAN_STATES, last["can_state"]),
        "can_fault": label(CAN_FAULTS, last["can_fault"]),
    }
    for key in (
        "vtref_mv",
        "vref_mv",
        "dap_ref_ok",
        "uart_ref_ok",
        "dap_enabled",
        "adc_ok",
        "ina_ok",
        "timer_ok",
        "sent",
        "received",
    ):
        result[key] = last[key]
    return result


def inspect(hid, serial, count):
    matches = [
        dev
        for dev in hid.enumerate(mini.VID, mini.PID)
        if mini.is_control(dev) and (serial is None or mini.identity(dev)["serial"] == serial)
    ]
    mini.check(matches, "No matching Debug Mini. Check the USB connection and HID permissions.")
    mini.check(len(matches) == 1, "Multiple probes. Select one with --serial.")
    selected = matches[0]
    with closing(hid.device()) as dev:
        mini.open_app(dev, selected)
        board = mini.read_info(dev, mini.identity(selected))
        samples = [mini.snapshot(dev)]
        for _ in range(count - 1):
            time.sleep(0.1)
            samples.append(mini.snapshot(dev))
    result = {**board, **summarize(samples)}
    if sys.platform.startswith("linux"):
        result["linux_ports"] = linux_ports(board["serial"])
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--serial", type=str.lower, help="32-digit hexadecimal probe serial")
    parser.add_argument("--samples", type=int, default=1, help="1 to 600 samples at about 10 Hz")
    args = parser.parse_args()
    if args.serial is not None and not mini.UUID.fullmatch(args.serial):
        parser.error("--serial requires 32 hexadecimal digits")
    if not 1 <= args.samples <= 600:
        parser.error("--samples must be between 1 and 600")
    try:
        import hid

        mini.check(hasattr(hid, "device"), "Install the hidapi Python package.")
        print(json.dumps(inspect(hid, args.serial, args.samples), indent=2))
    except (ImportError, OSError, RuntimeError, ValueError) as error:
        sys.exit(json.dumps({"error": str(error)}))


if __name__ == "__main__":
    main()
