# Debug Mini

Debug Mini is a high-speed USB debug probe built around the HPM5321ICB1. The Rev2651 board supports CMSIS-DAP v2 over SWD or JTAG, CAN FD, UART, AUX, RS-485, adjustable target power and firmware updates over USB ROM ISP.

[KiCad project](boards/core/debug_mini_core.kicad_pro) · [Firmware](firmware/) · [Command-line tool](firmware/tools/minictl.py) · [WebHID console](web/)

## Dependencies

From the repository root, initialize the pinned [HPM SDK v1.13.0](third_party/hpm_sdk-v1.13.0) and [CMSIS-DAP](third_party/CMSIS-DAP) submodules. The SDK includes CherryUSB.

```sh
git submodule update --init
```

## Firmware

Install CMake, Ninja, Python 3 and the HPM GNU RISC-V toolchain. Add `riscv32-unknown-elf-gcc` to `PATH` or set `GNURISCV_TOOLCHAIN_PATH` to the toolchain installation directory.

```sh
./firmware/build.sh
```

The [build script](firmware/build.sh) writes the Flash XIP image `demo.bin` and the debug file `demo.elf` to `firmware/build/flash_xip/output/`.

For first-time programming through J101, use HPM OpenOCD with [mini_program.py](firmware/tools/mini_program.py) and the [FTDI configuration](firmware/tools/mini_ftdi.cfg). Set `OPENOCD` to select the executable. Once the application is installed, the CLI and the web console can start the ROM ISP updater.

## Command-line interface

Run the CLI with uv.

```sh
uv run firmware/tools/minictl.py list
uv run firmware/tools/minictl.py info
uv run firmware/tools/minictl.py status
```

On Linux desktops, install the udev rules for the [application](firmware/tools/70-debug-mini.rules) and [ROM ISP](firmware/tools/70-debug-mini-isp.rules).

Stop CAN traffic, debugging and serial transfers before updating. Connect one probe or use `--serial` to select the application serial number when multiple probes are connected.

```sh
uv run firmware/tools/minictl.py update firmware/build/flash_xip/output/demo.bin
```

## Target power

SW2 selects the power-up behavior. The 3V3 and 5V positions enable VOUT automatically. ADJ starts with VOUT off and lets the host set 1.8–5 V.

While the controller remains powered, VOUT stays enabled when switching between 3V3 and 5V, changing the voltage in ADJ or resetting the USB bus. Moving SW2 to ADJ or sending `power off` disables VOUT. Remove the jumper between VOUT and VREF_IO when the target has its own supply.

## WebHID console

Build the firmware first. Use Node.js 22.12 or later and run the following commands from the repository root.

```sh
cd web
npm ci
npm run stage
npm run build
npm run preview -- --host 127.0.0.1
```

`npm run stage` reads the version from the firmware image and writes the update manifest. Serve the static files in `web/dist/` over HTTPS or on localhost. The [lockfile](web/package-lock.json) pins the frontend dependencies.

## Hardware

The [main board](boards/core/) is a 54.5 × 60 × 1.6 mm four-layer PCB with all components on the top side.

The [project library](library/) contains symbols, footprints and STEP models.

Install KiCad Nightly with the official symbol, footprint and 3D model libraries.

```sh
cmake -S boards/core -B boards/core/build -G Ninja
cmake --build boards/core/build --target erc drc pdf step production
```

Build outputs, manufacturing files and verification records stay local.

The `SW_SPDT_PCM12_Edge` footprint adapts [KiCad's SW_SPDT_PCM12](https://gitlab.com/kicad/libraries/kicad-footprints/-/blob/master/Button_Switch_SMD.pretty/SW_SPDT_PCM12.kicad_mod). The renamed footprint omits five slider silkscreen segments that extend past the board edge. It retains the original pads, locating holes, model and [KiCad library license and exception](https://www.kicad.org/libraries/license/).
