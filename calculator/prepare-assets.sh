#!/bin/bash
# Pulsar OS - Calculator package asset preparer: builds the app against the installed pulsar-uikit.
set -euo pipefail
STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ID=es.inled.pulsar.Calculator
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

cmake -S "$SCRIPT_DIR" -B "$WORK_DIR/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -Wno-dev
cmake --build "$WORK_DIR/build" -j"$(nproc)"
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build"

# Standard names so the system finds the app as the default calculator.
APPS="$STAGE_DIR/usr/share/applications"
ICONS="$STAGE_DIR/usr/share/icons/hicolor/scalable/apps"
cat > "$APPS/org.gnome.Calculator.desktop" <<EOD
[Desktop Entry]
Type=Application
Name=Calculator
Exec=calculator %U
Icon=$ID
Terminal=false
NoDisplay=true
EOD
ln -sf "$ID.svg" "$ICONS/calculator.svg"
ln -sf "$ID.svg" "$ICONS/org.gnome.Calculator.svg"
echo "calculator prepared in staging."
