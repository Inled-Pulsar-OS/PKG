#!/bin/bash
# Pulsar OS - System Settings package asset preparer: builds the app against the installed pulsar-uikit.
set -euo pipefail
STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ID=es.inled.pulsar.Settings
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

cmake -S "$SCRIPT_DIR" -B "$WORK_DIR/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -Wno-dev
cmake --build "$WORK_DIR/build" -j"$(nproc)"
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build"

# The system looks for these names when opening "Settings".
# (SKIP_SYSTEM_ALIASES=1: local installs next to a real gnome-control-center, which owns these names.)
if [ -z "${SKIP_SYSTEM_ALIASES:-}" ]; then
    ln -sf system-settings "$STAGE_DIR/usr/bin/gnome-control-center"
    ln -sf system-settings.desktop "$STAGE_DIR/usr/share/applications/gnome-control-center.desktop"
    ln -sf system-settings.desktop "$STAGE_DIR/usr/share/applications/org.gnome.Settings.desktop"
fi

mkdir -p "$STAGE_DIR/usr/share/system-settings/icons"
cp -r "$SCRIPT_DIR/icons/"*.png "$SCRIPT_DIR/icons/providers" "$STAGE_DIR/usr/share/system-settings/icons/"
install -Dm644 "$SCRIPT_DIR/NOTICE" "$STAGE_DIR/usr/share/licenses/system-settings/NOTICE"
echo "system-settings prepared in staging."
