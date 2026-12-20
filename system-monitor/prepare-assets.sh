#!/bin/bash
# Pulsar OS - System Monitor package asset preparer: builds the app against the installed pulsar-uikit.
set -euo pipefail
STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ID=es.inled.pulsar.SystemMonitor
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

cmake -S "$SCRIPT_DIR" -B "$WORK_DIR/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -Wno-dev
cmake --build "$WORK_DIR/build" -j"$(nproc)"
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build"

# Compatibility desktop entry with NoDisplay=true so GNOME Shell shortcuts work without a duplicate icon
# (SKIP_SYSTEM_ALIASES=1: local installs next to a real gnome-system-monitor, which owns this name.)
[ -n "${SKIP_SYSTEM_ALIASES:-}" ] || cat << 'EOF_GSM' > "$STAGE_DIR/usr/share/applications/gnome-system-monitor.desktop"
[Desktop Entry]
Type=Application
Name=Activity Monitor
Exec=system-monitor
Icon=utilities-system-monitor
Terminal=false
NoDisplay=true
Categories=System;Monitor;
EOF_GSM

# Standard icon names so themes and shortcuts find the artwork
ICONS="$STAGE_DIR/usr/share/icons/hicolor/scalable/apps"
[ -n "${SKIP_SYSTEM_ALIASES:-}" ] || cp -f "$ICONS/$ID.svg" "$ICONS/org.gnome.SystemMonitor.svg"
cp -f "$ICONS/$ID.svg" "$ICONS/utilities-system-monitor.svg"
echo "system-monitor prepared in staging."
