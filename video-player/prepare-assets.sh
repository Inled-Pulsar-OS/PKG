#!/bin/bash
# ==============================================================================
# Pulsar OS - Video Player (QuickTime) Package Asset Preparer
# ==============================================================================
set -euo pipefail

STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

FORMA_COMMIT="${FORMA_COMMIT:-e0a23a7348f5846e50872b829278d188a4288b5f}"
FORMA_REPO="${FORMA_REPO:-https://github.com/skjsbsnq/Forma.git}"
APP_COMPONENT="video_player"

WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

if [ -n "${FORMA_SRC:-}" ] && [ -d "$FORMA_SRC" ]; then
    echo "📂 Using local Forma checkout: $FORMA_SRC"
    cp -r "$FORMA_SRC" "$WORK_DIR/forma"
elif [ -d "/tmp/forma" ]; then
    echo "📂 Reusing /tmp/forma checkout"
    cp -r "/tmp/forma" "$WORK_DIR/forma"
else
    echo "📥 Fetching Forma at $FORMA_COMMIT..."
    git clone -q --filter=blob:none "$FORMA_REPO" "$WORK_DIR/forma"
    git -C "$WORK_DIR/forma" checkout -q "$FORMA_COMMIT"
fi

FORMA_DIR="$WORK_DIR/forma"

if [ -d "$SCRIPT_DIR/overlay" ]; then
    echo "🎨 Applying Pulsar OS customizations from overlay..."
    cp -rf "$SCRIPT_DIR/overlay/"* "$FORMA_DIR/"
fi

echo "🔨 Compiling Video Player..."
if [ -f "$FORMA_DIR/src/platform/sdl_platform.cpp" ] && ! grep -q "ifdef SDL_EVENT_PINCH_UPDATE" "$FORMA_DIR/src/platform/sdl_platform.cpp"; then
    python3 -c 'p="'"$FORMA_DIR"'/src/platform/sdl_platform.cpp"; s=open(p).read(); o="        case SDL_EVENT_PINCH_UPDATE:\n            out.type = EventType::Pinch;\n            out.window = e.pinch.windowID;\n            out.scale = e.pinch.scale;\n            return true;"; s=s.replace(o,"#ifdef SDL_EVENT_PINCH_UPDATE\n"+o+"\n#endif") if o in s else s; open(p,"w").write(s)'
fi
cmake -S "$FORMA_DIR" -B "$WORK_DIR/build" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DMAYONNAISE_BUILD_APPS=ON \
    -DMAYONNAISE_BUILD_TESTS=OFF \
    -DMAYONNAISE_USE_SYSTEM_DEPS=ON \
    -DCMAKE_EXE_LINKER_FLAGS="-Wl,--allow-shlib-undefined" \
    -Wno-dev
cmake --build "$WORK_DIR/build" --target "$APP_COMPONENT" -j"$(nproc)"

echo "🚀 Installing $APP_COMPONENT into staging..."
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build" --component "$APP_COMPONENT"

# Install desktop entry and aliases
mkdir -p "$STAGE_DIR/usr/share/applications"
if [ -f "$STAGE_DIR/usr/share/applications/io.github.egely1337.Mayonnaise.VideoPlayer.desktop" ]; then
    mv "$STAGE_DIR/usr/share/applications/io.github.egely1337.Mayonnaise.VideoPlayer.desktop" \
       "$STAGE_DIR/usr/share/applications/video-player.desktop"
    rm -f "$STAGE_DIR/usr/share/applications/io.github.egely1337.Mayonnaise.VideoPlayer.desktop"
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
fi

# Install icons
for sz in 16x16 24x24 32x32 48x48 64x64 96x96 128x128 256x256 512x512; do
    if [ -f "$FORMA_DIR/applications/video_player/data/icons/${sz}/quicktime-player.png" ]; then
        install -Dm644 "$FORMA_DIR/applications/video_player/data/icons/${sz}/quicktime-player.png" \
            "$STAGE_DIR/usr/share/icons/hicolor/${sz}/apps/quicktime-player.png"
        install -Dm644 "$FORMA_DIR/applications/video_player/data/icons/${sz}/quicktime-player.png" \
            "$STAGE_DIR/usr/share/icons/hicolor/${sz}/apps/video-player.png"
        install -Dm644 "$FORMA_DIR/applications/video_player/data/icons/${sz}/quicktime-player.png" \
            "$STAGE_DIR/usr/share/icons/hicolor/${sz}/apps/io.github.egely1337.Mayonnaise.VideoPlayer.png"
    fi
done

mkdir -p "$STAGE_DIR/usr/share/icons/MacTahoe-blue/apps/scalable"
if [ -f "$FORMA_DIR/applications/video_player/data/icons/512x512/quicktime-player.png" ]; then
    install -Dm644 "$FORMA_DIR/applications/video_player/data/icons/512x512/quicktime-player.png" \
        "$STAGE_DIR/usr/share/icons/MacTahoe-blue/apps/scalable/quicktime-player.png"
    ln -sf quicktime-player.png "$STAGE_DIR/usr/share/icons/MacTahoe-blue/apps/scalable/video-player.png"
fi

echo "✅ video-player prepared in staging."
