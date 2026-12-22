#!/bin/bash
set -e

STAGE_DIR="$(realpath -m "$1")"
SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "🚀 Preparing Pulsar HBlock assets for staging in $STAGE_DIR..."

cd "$SRC_DIR"

mkdir -p "$STAGE_DIR/usr/bin" \
         "$STAGE_DIR/usr/lib/pulsaros-hblock" \
         "$STAGE_DIR/usr/share/pulsaros-hblock" \
         "$STAGE_DIR/usr/share/applications" \
         "$STAGE_DIR/usr/share/icons/hicolor/scalable/apps"

# Launcher
cp -f usr/bin/pulsaros-hblock "$STAGE_DIR/usr/bin/pulsaros-hblock"
chmod 755 "$STAGE_DIR/usr/bin/pulsaros-hblock"

# Root helper (run through pkexec) and its polkit policy
cp -f usr/lib/pulsaros-hblock/hblock-helper "$STAGE_DIR/usr/lib/pulsaros-hblock/hblock-helper"
chmod 755 "$STAGE_DIR/usr/lib/pulsaros-hblock/hblock-helper"
mkdir -p "$STAGE_DIR/usr/share/polkit-1/actions"
cp -f usr/share/polkit-1/actions/*.policy "$STAGE_DIR/usr/share/polkit-1/actions/"

# App itself
cp -rf usr/share/pulsaros-hblock/. "$STAGE_DIR/usr/share/pulsaros-hblock/"
chmod -R 755 "$STAGE_DIR/usr/share/pulsaros-hblock"

# Desktop + icon
cp -f usr/share/applications/*.desktop "$STAGE_DIR/usr/share/applications/"
cp -rf usr/share/icons/. "$STAGE_DIR/usr/share/icons/"

# Clean pycache from staging
find "$STAGE_DIR" -type d -name "__pycache__" -exec rm -rf {} + 2>/dev/null || true
find "$STAGE_DIR" -type f -name "*.pyc" -delete 2>/dev/null || true

echo "✅ Pulsar HBlock staging complete."