---
name: debug-mini
description: Control a connected Debug Mini USB debug probe. Use for device discovery, VOUT control, voltage and current measurements, UART/RS-485/AUX port identification, CAN and debug status, and Debug Mini firmware updates over USB ISP.
---

# Debug Mini

Run commands from this skill's directory. Use `uv run` for Python 3.10+ and HIDAPI, or use `python` with `hidapi` installed. In a repository checkout, substitute `../../firmware/tools/minictl.py` for `scripts/minictl.py`. The downloadable ZIP includes both scripts.

## Identify and inspect

Disconnect the WebHID console before taking control. Start by listing probes and reading the selected device.

```sh
uv run scripts/minictl.py list
uv run scripts/inspect_probe.py --serial SERIAL
```

Replace `SERIAL` with the 32 hexadecimal digits returned by `list`. Match the user's intended device and use its serial for every write. If several probes match the request, ask which one to use. A shared VID/PID alone is ambiguous.

- `inspect_probe.py` reports firmware, power, references, faults and CAN state in JSON. On Linux it also maps USB interfaces to device nodes by serial. Use these names for the UART, RS-485, AUX and SocketCAN tools. For SWD/JTAG select the probe's CMSIS-DAP v2 interface and check `dap_ref_ok`.
- `vtref_mv` is the J2 debug reference. `vref_mv` is the J3 I/O reference. Check `uart_ref_ok` for UART/AUX. See the [pinout](https://gaoyichuan.github.io/debug-mini/#pinout) for wiring.
- If access fails on Linux, the package includes application and ROM HID rules in `udev/` and an optional serial alias rule. With permission, install the relevant rules under `/etc/udev/rules.d/`, reload udev and reconnect. Reconnecting can change target power.

## Measure

```sh
uv run scripts/minictl.py info --serial SERIAL
uv run scripts/minictl.py status --serial SERIAL
uv run scripts/inspect_probe.py --serial SERIAL --samples 30
uv run scripts/minictl.py monitor --serial SERIAL --count 30
```

Use the summary for min/mean/max, or the bounded monitor for JSON Lines. Report measured mV and mA separately from the target. Raw `current_ua` is signed microamps. State the valid sample count and any faults. Roughly 10 samples/s captures sampled peaks only. Faster transients require an oscilloscope.

## Control J3 power

Use a power command only for an authorized change. Establish the target's supply source and permitted voltage before enabling output. With external target power, keep VOUT off and isolate VOUT from VREF_IO. The board's rated output is 500 mA.

Read `status` first. SW2 is a physical selector. The 3V3 and 5V positions enable their fixed voltage at startup. ADJ starts off and accepts 1800–5000 mV. Moving to ADJ turns output off. If the switch conflicts with the request, ask the user to move it and recheck.

```sh
uv run scripts/minictl.py on --serial SERIAL --mv MILLIVOLTS
uv run scripts/minictl.py off --serial SERIAL
uv run scripts/minictl.py status --serial SERIAL
```

Use the requested integer voltage, including 3300 or 5000 for a matching fixed position. The same `on` command adjusts live ADJ output. VOUT stays on after the CLI exits and across USB bus resets while the controller remains powered.

- Verify `switch`, `target_mv`, `vout_enabled`, `vout_mv`, `power_slewing` and `power_fault`. On a fault or failed command, read back the state, report the problem and stop automatic retries.
- For an authorized power cycle, confirm the intended restore voltage, turn output off, and wait for measured VOUT to reach 150 mV or less before restarting. If it stays high, check for external power. A disabled output may still have residual voltage.
- For temporary power, restore the agreed final state and report the last measurement.

## Update the probe

For a version check use `info`. The `update` command can write flash. Run it only when the user requests a probe firmware update. Stop debug, CAN and serial activity, disconnect the target load and use ADJ for an off-at-restart state. Connect one probe during ROM ISP.

```sh
uv run scripts/minictl.py update --serial SERIAL --manifest https://gaoyichuan.github.io/debug-mini/firmware/latest.json
```

An equal version returns `updated: false`. A successful write returns `updated: true` and `verified: true` after flash readback and re-enumeration. Recheck the serial, version and power state. An explicit BIN path forces installation, including same-version reinstalls. For an interrupted update, identify the sole Boot ROM device before using `update --from-rom` with the same manifest. ROM has no application serial for selection.
