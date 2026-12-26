#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
if (( $# )); then
    echo "Usage: $0" >&2
    exit 2
fi
export HPM_SDK_BASE="${HPM_SDK_BASE:-$PWD/../third_party/hpm_sdk-v1.13.0}"
if [[ -z "${GNURISCV_TOOLCHAIN_PATH:-}" ]]; then
    compiler=$(command -v riscv32-unknown-elf-gcc) || {
        echo "Set GNURISCV_TOOLCHAIN_PATH or add the HPM toolchain bin directory to PATH" >&2
        exit 1
    }
    export GNURISCV_TOOLCHAIN_PATH="$(cd "$(dirname "$compiler")/.." && pwd)"
fi
export CCACHE_DIR="${CCACHE_DIR:-$PWD/build/ccache}"
cmake -G Ninja -S . -B build/flash_xip
cmake --build build/flash_xip -j 4
