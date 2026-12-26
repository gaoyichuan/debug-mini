# Debug Mini

Debug Mini is a high-speed USB debug probe built around the HPM5321ICB1. The Rev2651 board supports CMSIS-DAP v2 over SWD or JTAG, CAN FD, UART, AUX, RS-485, adjustable target power and firmware updates over USB ROM ISP.

[KiCad project](boards/core/debug_mini_core.kicad_pro) · [Firmware](firmware/) · [Command-line tool](firmware/tools/minictl.py) · [WebHID console](web/)

The application uses [`1209:0001`](https://pid.codes/1209/0001/), a shared ID for private testing. Other devices may use the same ID. **Obtain a dedicated VID/PID before manufacturing, selling or distributing devices.** Update the [device descriptor](firmware/src/probe/descriptors.h), [CLI](firmware/tools/minictl.py), [WebHID filter](web/src/hid.ts), [application rules](firmware/tools/70-debug-mini.rules) and [serial rules](firmware/tools/71-debug-mini-serial.rules) together.

## Build the firmware

Run the commands below from the repository root. First, initialize the pinned [HPM SDK v1.13.0](third_party/hpm_sdk-v1.13.0) and [CMSIS-DAP](third_party/CMSIS-DAP) submodules. The SDK includes CherryUSB.

```sh
git submodule update --init
```

Install CMake, Ninja, Python 3.10 or later and the HPM GNU RISC-V toolchain. The [SDK build scripts](https://github.com/hpmicro/hpm_sdk/blob/v1.13.0/scripts/requirements.txt) also require PyYAML and Jinja2. Add `riscv32-unknown-elf-gcc` to `PATH` or set `GNURISCV_TOOLCHAIN_PATH` to the toolchain installation directory.

```sh
./firmware/build.sh
```

The [build script](firmware/build.sh) writes the Flash XIP image `demo.bin` and the debug file `demo.elf` to `firmware/build/flash_xip/output/`.

## Program a board

For first-time programming through J101, use HPM OpenOCD with [mini_program.py](firmware/tools/mini_program.py) and the [FTDI configuration](firmware/tools/mini_ftdi.cfg). Set `OPENOCD` to select the executable. Once the application is installed, the CLI and the web console can start the ROM ISP updater.

### USB updates

Use [uv](https://docs.astral.sh/uv/getting-started/installation/) to list connected probes and inspect the selected device.

```sh
uv run firmware/tools/minictl.py list
uv run firmware/tools/minictl.py info
uv run firmware/tools/minictl.py status
```

On Linux desktops, install the udev rules for the [application](firmware/tools/70-debug-mini.rules) and [ROM ISP](firmware/tools/70-debug-mini-isp.rules).

Stop CAN traffic, debugging and serial transfers before updating. Connect one probe or pass `--serial` with the serial number shown by `list` to select a device.

```sh
uv run firmware/tools/minictl.py update firmware/build/flash_xip/output/demo.bin
```

## Target power

SW2 sets the output at power-up.

| SW2 position | VOUT at power-up | Control |
| --- | --- | --- |
| 3V3 | 3.3 V | Fixed voltage |
| 5V | 5 V | Fixed voltage |
| ADJ | Off | Set 1.8–5 V from the CLI or web console |

While the controller stays powered, VOUT remains on during a switch between the fixed voltages, an ADJ voltage change or a USB bus reset. Moving SW2 to ADJ or sending `power off` turns VOUT off.

If the target has its own supply, remove the jumper between VOUT and VREF_IO.

## WebHID console

Build the firmware first. Use Node.js 22.12 or later and run the following commands from the repository root.

```sh
cd web
npm ci
npm run stage
npm run build
npm run preview -- --host 127.0.0.1
```

The [staging script](web/scripts/stage.mjs) reads `firmware/build/flash_xip/output/demo.bin` and writes the versioned image and `latest.json` to `web/public/firmware/`. The CLI can use this manifest when you run `update` without a filename.

Serve `web/dist/` over HTTPS or on localhost. The [lockfile](web/package-lock.json) pins the frontend dependencies.

## Hardware

The [main board](boards/core/) is a 54.5 × 60 × 1.6 mm four-layer PCB with all components on the top side. See the [MCU schematic](boards/core/mcu_core.kicad_sch) for pin assignments and the [power schematic](boards/core/power_vout.kicad_sch) for the supply circuits.

The [project library](library/) contains symbols, footprints and STEP models. KiCad reads the [symbol table](boards/core/sym-lib-table) and [footprint table](boards/core/fp-lib-table) directly from the board directory.

The board uses the KiCad Nightly 10.99 file format. Install a compatible KiCad CLI and the official symbol, footprint and 3D model libraries. Set `KICAD10_SYMBOL_DIR`, `KICAD10_FOOTPRINT_DIR` and `KICAD10_3DMODEL_DIR` to override the library directories.

```sh
cmake -S boards/core -B boards/core/build -G Ninja
cmake --build boards/core/build --target erc drc pdf step production
```

`erc` checks the schematic for electrical issues. `drc` checks the PCB layout and compares the connections against the schematic. The PDF drawings, STEP assembly and production ZIP are written to `boards/core/build/`.

## Licensing

| Original work | License |
| --- | --- |
| Firmware, CLI, web console and build scripts | [MIT](LICENSES/MIT.txt) |
| Schematics, PCB layout and original hardware libraries | [CERN-OHL-P-2.0](LICENSES/CERN-OHL-P-2.0.txt) |
| README and project documentation | [CC BY 4.0](LICENSES/CC-BY-4.0.txt) |

See [LICENSE](LICENSE) for the scope of each license and third-party terms.
