#!/bin/bash
# Pulsar OS - Video Player package asset preparer: builds the app against the installed pulsar-uikit.
set -euo pipefail
STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

cmake -S "$SCRIPT_DIR" -B "$WORK_DIR/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -Wno-dev
cmake --build "$WORK_DIR/build" -j"$(nproc)"
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build"

# Legacy GNOME Totem id so the system finds this as the default video player (hidden duplicate)
cat << 'EOF_TOTEM' > "$STAGE_DIR/usr/share/applications/org.gnome.Totem.desktop"
[Desktop Entry]
Type=Application
Name=QuickTime Player
Exec=video_player %F
Icon=quicktime-player
Terminal=false
NoDisplay=true
Categories=AudioVideo;Player;Video;
EOF_TOTEM

# Icons across standard resolutions
for sz in 16x16 24x24 32x32 48x48 64x64 96x96 128x128 256x256 512x512; do
    src="$SCRIPT_DIR/data/icons/${sz}/quicktime-player.png"
    [ -f "$src" ] || continue
    install -Dm644 "$src" "$STAGE_DIR/usr/share/icons/hicolor/${sz}/apps/quicktime-player.png"
    install -Dm644 "$src" "$STAGE_DIR/usr/share/icons/hicolor/${sz}/apps/video-player.png"
done
mkdir -p "$STAGE_DIR/usr/share/icons/MacTahoe-blue/apps/scalable"
if [ -f "$SCRIPT_DIR/data/icons/512x512/quicktime-player.png" ]; then
    install -Dm644 "$SCRIPT_DIR/data/icons/512x512/quicktime-player.png" \
        "$STAGE_DIR/usr/share/icons/MacTahoe-blue/apps/scalable/quicktime-player.png"
    ln -sf quicktime-player.png "$STAGE_DIR/usr/share/icons/MacTahoe-blue/apps/scalable/video-player.png"
fi
echo "video-player prepared in staging."
