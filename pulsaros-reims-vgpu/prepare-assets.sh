#!/bin/bash
# ==============================================================================
# Pulsar OS - MacOS (reims-vgpu) packaging preparation hook
# ==============================================================================
set -e

STAGE_DIR="$(realpath -m "$1")"

chmod 0755 "$STAGE_DIR/usr/bin/pulsar-macvm" 2>/dev/null || true
chmod 0755 "$STAGE_DIR/usr/lib/pulsaros-reims-vgpu/macvm_gui.py" 2>/dev/null || true
chmod 0644 "$STAGE_DIR/usr/lib/pulsaros-reims-vgpu/macvm_common.py" 2>/dev/null || true
chmod 0644 "$STAGE_DIR/usr/lib/pulsaros-reims-vgpu/reims_backend.py" 2>/dev/null || true
chmod 0644 "$STAGE_DIR/usr/share/applications/es.pulsaros.MacVM.desktop" 2>/dev/null || true
chmod 0755 "$STAGE_DIR/usr/lib/pulsaros-reims-vgpu/bin/"* 2>/dev/null || true
chmod 0755 "$STAGE_DIR/usr/lib/pulsaros-reims-vgpu/engine-update" 2>/dev/null || true
chmod 0755 "$STAGE_DIR/usr/lib/pulsaros-reims-vgpu/qemu-wrapper" 2>/dev/null || true
chmod 0644 "$STAGE_DIR/usr/share/icons/hicolor/"*x*/apps/*.png 2>/dev/null || true

# Clean pycache
find "$STAGE_DIR" -type d -name "__pycache__" -exec rm -rf {} + 2>/dev/null || true
find "$STAGE_DIR" -type f -name "*.pyc" -delete 2>/dev/null || true
