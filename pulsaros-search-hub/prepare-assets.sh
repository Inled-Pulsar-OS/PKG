#!/bin/bash
set -e

STAGE_DIR="$(realpath -m "$1")"
SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "🚀 Preparing Pulsar OS Search Hub launcher assets for staging in $STAGE_DIR..."

cd "$SRC_DIR"

# Install native Rust binary as the main launcher
mkdir -p "$STAGE_DIR/usr/bin"
is_debian_target=false
if [ -n "$DEBIAN_VERSION" ] || [ -f "$STAGE_DIR/DEBIAN/control" ]; then
    is_debian_target=true
fi

needs_debian_rebuild=false
if $is_debian_target && [ -f target/release/pulsaros-search-hub ]; then
    if strings target/release/pulsaros-search-hub | grep -q 'GLIBC_2\.4[2-9]\|GLIBC_2\.[5-9]'; then
        needs_debian_rebuild=true
    fi
fi

if $is_debian_target && [ "$needs_debian_rebuild" = true ]; then
    if [ -f target/debian/release/pulsaros-search-hub ] && ! strings target/debian/release/pulsaros-search-hub | grep -q 'GLIBC_2\.4[2-9]\|GLIBC_2\.[5-9]'; then
        echo "⚡ Reusing Debian-compatible binary from target/debian/release..."
        install -m 755 target/debian/release/pulsaros-search-hub "$STAGE_DIR/usr/bin/pulsaros-search-hub"
    elif command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1; then
        echo "🐳 Compiling pulsaros-search-hub inside debian:trixie for GLIBC <= 2.41 compatibility..."
        mkdir -p target/debian
        mkdir -p "$HOME/.cache/pulsaros-cargo-debian"
        docker run --rm \
            -v "$SRC_DIR:/workspace" \
            -v "$HOME/.cache/pulsaros-cargo-debian:/root/.cargo" \
            -w /workspace \
            debian:trixie bash -c "
                set -e
                export DEBIAN_FRONTEND=noninteractive
                apt-get update
                apt-get install -y --no-install-recommends build-essential pkg-config libgtk-4-dev libadwaita-1-dev libsqlite3-dev cargo ca-certificates
                cargo build --release --target-dir target/debian
            "
        install -m 755 target/debian/release/pulsaros-search-hub "$STAGE_DIR/usr/bin/pulsaros-search-hub"
    else
        echo "⚠️ Warning: Search Hub binary requires GLIBC_2.44 and docker is not available to cross-compile for Debian. Use GitHub Actions for Debian release."
        install -m 755 target/release/pulsaros-search-hub "$STAGE_DIR/usr/bin/pulsaros-search-hub"
    fi
else
    if [ ! -f target/release/pulsaros-search-hub ] || [ src/main.rs -nt target/release/pulsaros-search-hub ]; then
        echo "🦀 Building pulsaros-search-hub (release)..."
        cargo build --release
    fi
    install -m 755 target/release/pulsaros-search-hub "$STAGE_DIR/usr/bin/pulsaros-search-hub"
fi

# Install helper CLI scripts
install -m 755 cli/pulsaros-toggle-remap "$STAGE_DIR/usr/bin/pulsaros-toggle-remap" 2>/dev/null || true
install -m 755 cli/pulsaros-toggle-launcher "$STAGE_DIR/usr/bin/pulsaros-toggle-launcher" 2>/dev/null || true

# Install Desktop file
mkdir -p "$STAGE_DIR/usr/share/applications"
ln -sf pulsaros-search-hub "$STAGE_DIR/usr/bin/pulsaros-spotlight"  # old command: existing shortcuts keep working
install -m 644 data/pulsaros-search-hub.desktop "$STAGE_DIR/usr/share/applications/pulsaros-search-hub.desktop"

# Install style CSS
mkdir -p "$STAGE_DIR/usr/share/pulsaros-search-hub"
install -m 644 data/base.css "$STAGE_DIR/usr/share/pulsaros-search-hub/base.css"
install -m 644 data/dark.css "$STAGE_DIR/usr/share/pulsaros-search-hub/dark.css"
install -m 644 data/light.css "$STAGE_DIR/usr/share/pulsaros-search-hub/light.css"
install -m 644 data/liquid-glass.css "$STAGE_DIR/usr/share/pulsaros-search-hub/liquid-glass.css"
install -m 644 data/idle.css "$STAGE_DIR/usr/share/pulsaros-search-hub/idle.css"
install -m 644 data/index.css "$STAGE_DIR/usr/share/pulsaros-search-hub/index.css"

# macOS names ("Finder" finds Files): declarative JSON, extra files can be dropped next to it
mkdir -p "$STAGE_DIR/usr/share/pulsaros-search-hub/aliases.d"
install -m 644 data/aliases.d/*.json "$STAGE_DIR/usr/share/pulsaros-search-hub/aliases.d/"

# Install Icons
mkdir -p "$STAGE_DIR/usr/share/pulsaros-search-hub/icons"
cp -r data/icons/* "$STAGE_DIR/usr/share/pulsaros-search-hub/icons/" 2>/dev/null || true

mkdir -p "$STAGE_DIR/usr/share/icons/hicolor/scalable/apps"
install -m 644 data/icons/pulsaros-search-hub.svg "$STAGE_DIR/usr/share/icons/hicolor/scalable/apps/pulsaros-search-hub.svg" 2>/dev/null || true

mkdir -p "$STAGE_DIR/usr/share/icons/hicolor/symbolic/apps"
install -m 644 data/icons/spotlight-symbolic.svg "$STAGE_DIR/usr/share/icons/hicolor/symbolic/apps/spotlight-symbolic.svg" 2>/dev/null || true

# Install GNOME Shell extension
EXT_DIR="$STAGE_DIR/usr/share/gnome-shell/extensions/pulsaros-search-hub@inled.es"
mkdir -p "$EXT_DIR"
cp -r gnome-shell-extension/* "$EXT_DIR/"

# Normalize modes: cp -r keeps source modes, so umask or a 750 source file leaks into the package
for _tree in "$EXT_DIR" "$STAGE_DIR/usr/share/pulsaros-search-hub/icons"; do
    find "$_tree" -type f -exec chmod 644 {} +
    find "$_tree" -type d -exec chmod 755 {} +
done

# Remove staging build remnants and cache
rm -rf "$STAGE_DIR/src" "$STAGE_DIR/cli" "$STAGE_DIR/data" "$STAGE_DIR/gnome-shell-extension" "$STAGE_DIR/pyproject.toml" "$STAGE_DIR/build" "$STAGE_DIR/dist" "$STAGE_DIR"/*.egg-info "$STAGE_DIR/.gitignore" "$STAGE_DIR/target" "$STAGE_DIR/Cargo.lock" "$STAGE_DIR/Cargo.toml" "$STAGE_DIR/src_python"
find "$STAGE_DIR" -type d -name "__pycache__" -exec rm -rf {} + 2>/dev/null || true
find "$STAGE_DIR" -type f -name "*.pyc" -delete 2>/dev/null || true

echo "✅ Pulsar OS Search Hub launcher staging preparation complete."
