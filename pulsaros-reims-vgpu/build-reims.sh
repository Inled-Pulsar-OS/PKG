#!/bin/bash
# ==============================================================================
# Pulsar OS - MacOS (pulsaros-reims-vgpu) - bundled reims-ctl / reims-util
# ==============================================================================
# Rebuilds the two binaries that ship inside this package, in
# usr/lib/pulsaros-reims-vgpu/bin/. The app never downloads or builds anything at
# run time: these copies are what it executes.
#
# Upstream is pinned so a rebuild is reproducible:
#   reims-vgpu  818868564e31f9023c074f73840de97542592c91
#   reims-util  84e5c98ae7fa6b0b68e7be690525dda29697ab34  (the REV reims-ctl names)
#
# One patch is applied on top (patches/reims-ctl-qemu-device-properties.patch):
# reims-ctl's command line asks for QEMU device properties by name (`speed`,
# `width`, `input-streams`) as the QEMU reims-vgpu builds and QEMU 12 name them.
# A distro QEMU 11 has them as `x-speed`/`x-width`/`x-input-streams`, or lacks
# them, so the patch asks the QEMU at hand and spells them its way.
#
# Usage: ./build-reims.sh [--output DIR]
# Needs git, cargo, patch and network access; never needs root.
# ==============================================================================
set -euo pipefail

REIMS_VGPU_REV="818868564e31f9023c074f73840de97542592c91"
REIMS_UTIL_REV="84e5c98ae7fa6b0b68e7be690525dda29697ab34"
UPSTREAM="https://github.com/steelbrain/reims-vgpu"
UTIL_UPSTREAM="https://github.com/steelbrain/reims-util"

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUTPUT="$HERE/usr/lib/pulsaros-reims-vgpu/bin"
if [ "${1:-}" = "--output" ] && [ -n "${2:-}" ]; then
    OUTPUT="$2"
fi

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUTPUT"

echo "==> Fetching reims-vgpu at $REIMS_VGPU_REV"
git clone -q "$UPSTREAM" "$WORK/reims-vgpu"
git -C "$WORK/reims-vgpu" checkout -q "$REIMS_VGPU_REV"

# reims-ctl is a workspace of its own, but its build script reads the guest kext
# set and the graphics option ROM from the repository around it. Build from a
# copy outside the checkout so the repository's nightly-only .cargo/config.toml
# (rustc's -Zthreads front end) does not apply to a stable toolchain.
mkdir -p "$WORK/build/crates"
cp -r "$WORK/reims-vgpu/crates/reims-ctl" "$WORK/build/crates/"
cp -r "$WORK/reims-vgpu/guest" "$WORK/build/guest"
cp -r "$WORK/reims-vgpu/firmware" "$WORK/build/firmware"

PATCHES="$HERE/patches"
echo "==> Patching reims-ctl"
for p in "$PATCHES"/*.patch; do
    [ -e "$p" ] || continue
    patch -p1 -d "$WORK/build" < "$p"
done

echo "==> Building reims-ctl"
(
    cd "$WORK/build/crates/reims-ctl"
    cargo build --release --locked
)

echo "==> Fetching reims-util at $REIMS_UTIL_REV"
git clone -q "$UTIL_UPSTREAM" "$WORK/reims-util"
git -C "$WORK/reims-util" checkout -q "$REIMS_UTIL_REV"

echo "==> Building reims-util"
(
    cd "$WORK/reims-util"
    cargo build --release --locked
)

echo "==> Installing into $OUTPUT"
install -m 755 "$WORK/build/crates/reims-ctl/target/release/reims-ctl" "$OUTPUT/reims-ctl"
install -m 755 "$WORK/reims-util/target/release/reims-util" "$OUTPUT/reims-util"
strip --strip-all "$OUTPUT/reims-ctl" "$OUTPUT/reims-util" 2>/dev/null || true
"$OUTPUT/reims-ctl" --version
"$OUTPUT/reims-util" --version
