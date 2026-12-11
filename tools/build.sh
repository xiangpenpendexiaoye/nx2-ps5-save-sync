#!/usr/bin/env bash
# Builds ps5savesync.nro with the Switch 2 (libounce) toolchain inside WSL.
#
#   bash tools/build.sh   (or: wsl -d devkit -- bash tools/build.sh)
#
# Override the project directory with APP_DIR=..., or pass extra make arguments
# through MAKEFLAGS.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP_DIR="${APP_DIR:-${HERE}/../app}"

export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export DEVKITA64="${DEVKITA64:-${DEVKITPRO}/devkitA64}"
export PATH="${DEVKITPRO}/tools/bin:${DEVKITA64}/bin:${PATH}"

cd "${APP_DIR}"
make -j"$(nproc)" "$@"
ls -l "${APP_DIR}"/*.nro
