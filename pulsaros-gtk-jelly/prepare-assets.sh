#!/bin/bash
set -euo pipefail

STAGE_DIR="$(realpath -m "$1")"
SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
VER="4.24.2"
TARBALL_URL="https://download.gnome.org/sources/gtk/4.24/gtk-${VER}.tar.xz"
CACHE_DIR="${HOME}/.cache/gtk-jelly"
mkdir -p "$CACHE_DIR"

echo "🫧 Preparing Pulsar OS GTK Jelly (${VER}) assets for staging in $STAGE_DIR..."

is_debian_target=false
if [ -f "$STAGE_DIR/DEBIAN/control" ] || [ "${PULSAR_TARGET_DISTRO:-}" = "debian" ]; then
    is_debian_target=true
fi

# 1. Fetch and cache GTK tarball
TARBALL="$CACHE_DIR/gtk-${VER}.tar.xz"
if [ ! -f "$TARBALL" ]; then
    echo "📥 Downloading gtk-${VER}.tar.xz..."
    curl -fL -o "$TARBALL" "$TARBALL_URL"
fi

# Prepare patched source tree helper
prepare_patched_src() {
    local dest="$1"
    rm -rf "$dest"
    mkdir -p "$dest"
    tar -xf "$TARBALL" -C "$dest" --strip-components=1
    cd "$dest"
    patch -p1 < "$SRC_DIR/gtk-jelly-${VER}.patch"

    # Add system-wide fallback (/usr/share/gtk-jelly/pulsar*.css) in gtksettings.c
    python3 - <<'PYEOF'
p = "gtk/gtksettings.c"
with open(p, "r", encoding="utf-8") as f:
    src = f.read()

old = '''  path = g_build_filename (g_get_user_config_dir (), "gtk-4.0", "pulsar.css", NULL);
  if (g_file_test (path, G_FILE_TEST_IS_REGULAR))
    gtk_css_provider_load_from_path (pulsar_provider, path);
  g_free (path);

  path = g_build_filename (g_get_user_config_dir (), "gtk-4.0", "pulsar-dark.css", NULL);
  if (pulsar_settings_is_dark (settings) && g_file_test (path, G_FILE_TEST_IS_REGULAR))
    gtk_css_provider_load_from_path (pulsar_dark_provider, path);
  else
    gtk_css_provider_load_from_string (pulsar_dark_provider, "");
  g_free (path);'''

new = '''  path = g_build_filename (g_get_user_config_dir (), "gtk-4.0", "pulsar.css", NULL);
  if (g_file_test (path, G_FILE_TEST_IS_REGULAR))
    gtk_css_provider_load_from_path (pulsar_provider, path);
  else if (g_file_test ("/usr/share/gtk-jelly/pulsar.css", G_FILE_TEST_IS_REGULAR))
    gtk_css_provider_load_from_path (pulsar_provider, "/usr/share/gtk-jelly/pulsar.css");
  g_free (path);

  path = g_build_filename (g_get_user_config_dir (), "gtk-4.0", "pulsar-dark.css", NULL);
  if (pulsar_settings_is_dark (settings))
    {
      if (g_file_test (path, G_FILE_TEST_IS_REGULAR))
        gtk_css_provider_load_from_path (pulsar_dark_provider, path);
      else if (g_file_test ("/usr/share/gtk-jelly/pulsar-dark.css", G_FILE_TEST_IS_REGULAR))
        gtk_css_provider_load_from_path (pulsar_dark_provider, "/usr/share/gtk-jelly/pulsar-dark.css");
      else
        gtk_css_provider_load_from_string (pulsar_dark_provider, "");
    }
  else
    gtk_css_provider_load_from_string (pulsar_dark_provider, "");
  g_free (path);'''

assert old in src, "Expected pulsar_css_update block not found in gtk/gtksettings.c"
with open(p, "w", encoding="utf-8") as f:
    f.write(src.replace(old, new, 1))
PYEOF
}

if $is_debian_target; then
    OUT_CACHE="$CACHE_DIR/out-debian"
    PATCH_HASH="$(sha256sum "$SRC_DIR/gtk-jelly-${VER}.patch" | cut -d' ' -f1)"
    if [ -f "$OUT_CACHE/.stamp" ] && [ "$(cat "$OUT_CACHE/.stamp")" = "$PATCH_HASH" ] && [ -f "$OUT_CACHE/libgtk-4.so.1" ]; then
        echo "⚡ Reusing cached Debian Trixie libgtk-4.so.1..."
    elif command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1; then
        echo "🐳 Compiling GTK Jelly inside debian:trixie for Debian compatibility..."
        BUILD_SRC="$CACHE_DIR/src-debian"
        prepare_patched_src "$BUILD_SRC"
        rm -rf "$OUT_CACHE"
        mkdir -p "$OUT_CACHE"
        docker run --rm \
            -v "$BUILD_SRC:/src" \
            -v "$OUT_CACHE:/out" \
            -w /src \
            debian:trixie bash -c "
                set -e
                export DEBIAN_FRONTEND=noninteractive
                apt-get update
                apt-get install -y --no-install-recommends \
                    meson ninja-build pkg-config gcc g++ python3 \
                    libglib2.0-dev libpango1.0-dev libcairo2-dev libgdk-pixbuf-2.0-dev \
                    libgraphene-1.0-dev libepoxy-dev libwayland-dev wayland-protocols \
                    libxkbcommon-dev libx11-dev libxrandr-dev libxi-dev libxext-dev \
                    libxcursor-dev libxdamage-dev libxfixes-dev libxinerama-dev \
                    libfontconfig-dev libfreetype-dev libharfbuzz-dev libfribidi-dev \
                    libpng-dev libjpeg-dev libtiff-dev librsvg2-dev libegl-dev libdrm-dev libgbm-dev \
                    desktop-file-utils shared-mime-info gettext python3-pip git cmake
                pip3 install --break-system-packages -q 'meson>=1.8.0'
                /usr/local/bin/meson setup /tmp/gtk-build --prefix=/usr --libdir=lib/gtk-jelly --buildtype=release \
                    -Ddefault_library=shared -Dglib:default_library=static -Dglib:tests=false \
                    -Dx11-backend=true -Dwayland-backend=true \
                    -Dmedia-gstreamer=disabled -Dprint-cpdb=disabled -Dprint-cups=disabled \
                    -Dvulkan=disabled -Dcloudproviders=disabled -Dsysprof=disabled \
                    -Dtracker=disabled -Dcolord=disabled -Daccesskit=disabled \
                    -Dintrospection=disabled -Ddocumentation=false -Dman-pages=false \
                    -Dscreenshots=false -Dbuild-demos=false -Dbuild-examples=false \
                    -Dbuild-tests=false -Dbuild-testsuite=false
                ninja -C /tmp/gtk-build -j\$(nproc)
                cp -a /tmp/gtk-build/gtk/libgtk-4.so* /out/
                chown -R $(id -u):$(id -g) /out
            "
        echo "$PATCH_HASH" > "$OUT_CACHE/.stamp"
    else
        echo "⚠️ Warning: docker not available for Debian cross-build; falling back to host build."
        OUT_CACHE="$CACHE_DIR/out-arch"
    fi
else
    OUT_CACHE="$CACHE_DIR/out-arch"
    PATCH_HASH="$(sha256sum "$SRC_DIR/gtk-jelly-${VER}.patch" | cut -d' ' -f1)"
    if [ -f "$OUT_CACHE/.stamp" ] && [ "$(cat "$OUT_CACHE/.stamp")" = "$PATCH_HASH" ] && [ -f "$OUT_CACHE/libgtk-4.so.1" ]; then
        echo "⚡ Reusing cached Arch libgtk-4.so.1..."
    else
        echo "🔨 Compiling GTK Jelly natively for Arch Linux..."
        BUILD_SRC="$CACHE_DIR/src-arch"
        prepare_patched_src "$BUILD_SRC"
        rm -rf "$OUT_CACHE"
        mkdir -p "$OUT_CACHE"
        cd "$BUILD_SRC"
        meson setup build --prefix=/usr --libdir=lib/gtk-jelly --buildtype=release \
            -Dx11-backend=true -Dwayland-backend=true \
            -Dmedia-gstreamer=disabled -Dprint-cpdb=disabled -Dprint-cups=disabled \
            -Dvulkan=disabled -Dcloudproviders=disabled -Dsysprof=disabled \
            -Dtracker=disabled -Dcolord=disabled -Daccesskit=disabled \
            -Dintrospection=disabled -Ddocumentation=false -Dman-pages=false \
            -Dscreenshots=false -Dbuild-demos=false -Dbuild-examples=false \
            -Dbuild-tests=false -Dbuild-testsuite=false
        ninja -C build -j"$(nproc)"
        cp -a build/gtk/libgtk-4.so* "$OUT_CACHE/"
        echo "$PATCH_HASH" > "$OUT_CACHE/.stamp"
    fi
fi

# Install compiled libgtk-4.so* into /usr/lib/gtk-jelly
mkdir -p "$STAGE_DIR/usr/lib/gtk-jelly"
cp -a "$OUT_CACHE"/libgtk-4.so* "$STAGE_DIR/usr/lib/gtk-jelly/"
strip --strip-unneeded "$STAGE_DIR/usr/lib/gtk-jelly"/libgtk-4.so.*.* 2>/dev/null || true

# Install CSS files (system fallback + /etc/skel)
mkdir -p "$STAGE_DIR/usr/share/gtk-jelly" "$STAGE_DIR/etc/skel/.config/gtk-4.0"
install -m 644 "$SRC_DIR/css/pulsar.css" "$STAGE_DIR/usr/share/gtk-jelly/pulsar.css"
install -m 644 "$SRC_DIR/css/pulsar-dark.css" "$STAGE_DIR/usr/share/gtk-jelly/pulsar-dark.css"
install -m 644 "$SRC_DIR/css/pulsar.css" "$STAGE_DIR/etc/skel/.config/gtk-4.0/pulsar.css"
install -m 644 "$SRC_DIR/css/pulsar-dark.css" "$STAGE_DIR/etc/skel/.config/gtk-4.0/pulsar-dark.css"

# Activate session-wide via systemd environment.d & /etc/profile.d
mkdir -p "$STAGE_DIR/etc/environment.d" "$STAGE_DIR/etc/profile.d"
cat <<'EOF' > "$STAGE_DIR/etc/environment.d/90-gtk-jelly.conf"
LD_LIBRARY_PATH=/usr/lib/gtk-jelly
EOF
chmod 644 "$STAGE_DIR/etc/environment.d/90-gtk-jelly.conf"

cat <<'EOF' > "$STAGE_DIR/etc/profile.d/gtk-jelly.sh"
export LD_LIBRARY_PATH="/usr/lib/gtk-jelly${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
EOF
chmod 644 "$STAGE_DIR/etc/profile.d/gtk-jelly.sh"

# Clean up any source files copied into staging by package-and-deploy.sh
rm -rf "$STAGE_DIR/css" "$STAGE_DIR/gtk-jelly-${VER}.patch" "$STAGE_DIR/prepare-assets.sh"

echo "✅ Pulsar OS GTK Jelly staging complete."
