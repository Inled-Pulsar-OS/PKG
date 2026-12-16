#!/bin/bash
# ==============================================================================
# Pulsar OS - MacOS (pulsaros-reims-vgpu) - bundled reims-ctl / reims-util
# ==============================================================================
# Rebuilds the two binaries that ship inside this package, in
# usr/lib/pulsaros-reims-vgpu/bin/ (plus engine.json beside it), at pinned upstream
# revisions so a rebuild is reproducible. The patches in
# usr/lib/pulsaros-reims-vgpu/patches/ are applied on top (QEMU device property
# names across QEMU versions; zoom-to-fit for the fullscreen display).
# The same builder (engine-update) powers the app's "update engine" button.
#
# Usage: ./build-reims.sh [--output DIR]
# Needs git, cargo, patch and network access; never needs root.
# ==============================================================================
set -euo pipefail

REIMS_VGPU_REV="818868564e31f9023c074f73840de97542592c91"
REIMS_UTIL_REV="84e5c98ae7fa6b0b68e7be690525dda29697ab34"

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUTPUT="$HERE/usr/lib/pulsaros-reims-vgpu/bin"
if [ "${1:-}" = "--output" ] && [ -n "${2:-}" ]; then
    OUTPUT="$2"
fi
exec "$HERE/usr/lib/pulsaros-reims-vgpu/engine-update" \
    --vgpu-rev "$REIMS_VGPU_REV" --util-rev "$REIMS_UTIL_REV" \
    --patches "$HERE/usr/lib/pulsaros-reims-vgpu/patches" --output "$OUTPUT"
