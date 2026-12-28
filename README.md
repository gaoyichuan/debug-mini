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

## AI agent skill

[Download the Debug Mini skill ZIP](https://gaoyichuan.github.io/debug-mini/debug-mini-skill.zip) or open **CLI** in the [web console](https://gaoyichuan.github.io/debug-mini/#cli). The ZIP includes [SKILL.md](skills/debug-mini/SKILL.md), the same CLI served by the console, a diagnostic script and Linux udev rules.

For Codex, extract the archive into [`~/.agents/skills/`](https://developers.openai.com/codex/skills/) so the entry point is `~/.agents/skills/debug-mini/SKILL.md`. Other agents can use their own skills directory. Try this prompt in a new session.

> Use $debug-mini to identify the probe, report its firmware and SW2 position, and summarize 30 voltage and current samples. Leave target power unchanged.

The scripts use Python 3.10+ and HIDAPI. From the extracted `debug-mini/` directory, run `uv run scripts/inspect_probe.py --samples 30` for a JSON summary. With multiple probes, choose a serial from `uv run scripts/minictl.py list` and pass `--serial` to the diagnostic script.

## WebHID console

The console opens in English by default. Select **EN** or **中文** in the header to switch languages without reloading. The browser remembers the selection for this site.

For a local preview with a development image, build the firmware first. The console uses Node.js 22.12 or later and Python 3 to [package the skill](web/scripts/pack_skill.py). Set `PYTHON` to select a Python executable. Run these commands from the repository root.

```sh
cd web
npm ci
npm run stage
npm run build
npm run preview -- --host 127.0.0.1
```

The [staging script](web/scripts/stage.mjs) reads `firmware/build/flash_xip/output/demo.bin` and writes the versioned image and `latest.json` to `web/public/firmware/`. The CLI can use this manifest when you run `update` without a filename. To supply release notes in both languages, run `npm run stage -- "中文更新说明" "English release notes"`. With one argument, both languages use the same text.

Serve `web/dist/` over HTTPS or on localhost. The [lockfile](web/package-lock.json) pins the frontend dependencies.

## Hardware

The [main board](boards/core/) is a 54.5 × 60 × 1.6 mm four-layer PCB with all components on the top side. See the [MCU schematic](boards/core/mcu_core.kicad_sch) for pin assignments and the [power schematic](boards/core/power_vout.kicad_sch) for the supply circuits.

The [project library](library/) contains symbols, footprints and STEP models. KiCad reads the [symbol table](boards/core/sym-lib-table) and [footprint table](boards/core/fp-lib-table) directly from the board directory.

The board uses the KiCad Nightly 10.99 file format. Install a compatible KiCad CLI and the official symbol, footprint and 3D model libraries. Set `KICAD10_SYMBOL_DIR`, `KICAD10_FOOTPRINT_DIR` and `KICAD10_3DMODEL_DIR` to override the library directories.

```sh
cmake -S boards/core -B boards/core/build -G Ninja
cmake --build boards/core/build --target erc drc pdf step production
```

`erc` checks the schematic for electrical issues. `drc` checks the layout and compares the PCB connections with the schematic.

### Production package

The `production` target runs both checks and writes `boards/core/build/debug_mini_core_production.zip`. The archive contains two directories.

| Directory | Contents |
| --- | --- |
| `fabrication/` | Gerbers for four copper layers, solder mask, paste, silkscreen and board outline, plus separate plated and non-plated Excellon drills |
| `assembly/` | `bom.csv` with references, values, footprints, quantities, manufacturers and MPNs, plus `positions.csv` for all populated parts |

The assembly files include surface-mount and through-hole parts. Both exports omit DNP parts and items excluded from the BOM. Fabrication and placement use the board's drill/place origin, at the board center on Rev2651. Coordinates are in millimeters. Placement uses KiCad footprint anchors and native rotations. Check the placement preview against the assembly provider's rotation conventions, especially for the right-angle headers.

## GitHub Actions and releases

The workflows run on GitHub-hosted Linux runners. Pull requests run checks, and pushes to `main` build the affected components. Use **Run workflow** for a manual build. Firmware and hardware builds retain downloadable artifacts for 14 days. Only a matching tag push publishes a [GitHub Release](https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases).

| Workflow | Release tag | Published files |
| --- | --- | --- |
| [Firmware](.github/workflows/firmware.yml) | `vX.Y.Z` | Flash XIP BIN, ELF, map and `SHA256SUMS` |
| [Hardware](.github/workflows/hardware.yml) | `pcb-revNNNN` | Production ZIP, schematic and PCB PDFs, assembly STEP and `SHA256SUMS` |
| [Web console](.github/workflows/pages.yml) | Deploys from `main` | Static console, CLI, AI agent skill, udev rules and the latest stable firmware |

### Publish a version

Tag the commit that passed review and any required board tests. The firmware tag must match the embedded firmware version, so `0.3.15-isp` uses `v0.3.15`. Hardware tags use the revision in the PCB title block, so `Rev2651` uses `pcb-rev2651`. Push each tag independently.

```sh
git tag -a v0.3.15 -m "Debug Mini firmware 0.3.15"
git push origin v0.3.15
```

```sh
git tag -a pcb-rev2651 -m "Debug Mini hardware Rev2651"
git push origin pcb-rev2651
```

### Deploy the web console

1. In **Settings → Pages**, set **Source** to **GitHub Actions**.
2. If the `github-pages` environment restricts deployments, allow `main`.
3. Push to `main` or run **Web console** manually. The deployment job reports the HTTPS site URL.

A successful firmware release dispatches the Pages workflow on `main`. It builds the console and selects the highest numeric `vX.Y.Z` among published, non-prerelease firmware releases. It downloads the BIN and `SHA256SUMS` from that release, verifies the checksum, image headers and embedded version, and then writes `firmware/latest.json` alongside the BIN on the site.

Before the first stable release, the console supports local image selection. A missing asset or failed check stops deployment and leaves the previous site in place. After deployment, the workflow downloads the public manifest and BIN and verifies both SHA-256 digests. Local `npm run stage` output and CI build artifacts stay separate from online updates.

## Licensing

| Original work | License |
| --- | --- |
| Firmware, CLI, web console and build scripts | [MIT](LICENSES/MIT.txt) |
| Schematics, PCB layout and original hardware libraries | [CERN-OHL-P-2.0](LICENSES/CERN-OHL-P-2.0.txt) |
| README and project documentation | [CC BY 4.0](LICENSES/CC-BY-4.0.txt) |

See [LICENSE](LICENSE) for the scope of each license and third-party terms.
