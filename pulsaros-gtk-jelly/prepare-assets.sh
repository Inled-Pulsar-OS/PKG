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
    PATCH_HASH="$(cat "$SRC_DIR/gtk-jelly-${VER}.patch" "$SRC_DIR/prepare-assets.sh" | sha256sum | cut -d' ' -f1)"
    if [ -f "$OUT_CACHE/.stamp" ] && [ "$(cat "$OUT_CACHE/.stamp")" = "$PATCH_HASH" ] && [ -f "$OUT_CACHE/libgtk-4.so.1" ]; then
        echo "⚡ Reusing cached Debian Trixie libgtk-4.so.1..."
    elif [ -f /etc/debian_version ] || (command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1); then
        echo "🐳 Compiling GTK Jelly for Debian Trixie compatibility..."
        BUILD_SRC="$CACHE_DIR/src-debian"
        prepare_patched_src "$BUILD_SRC"
        # Debian Trixie ships libwayland-client 1.23.1 without wl_fixes_interface (Wayland 1.24).
        # Build against the system wayland-client instead of the wayland 1.24 subproject so
        # libgtk-4.so.1 never emits an undefined wl_fixes_interface reference at runtime.
        python3 - "$BUILD_SRC" <<'PYEOF'
import os, sys
root = sys.argv[1]

meson_p = os.path.join(root, "meson.build")
with open(meson_p, "r", encoding="utf-8") as f:
    msrc = f.read()
assert "wayland_req        = '>= 1.24.0'" in msrc, "Expected wayland_req in meson.build"
msrc = msrc.replace("wayland_req        = '>= 1.24.0'", "wayland_req        = '>= 1.23.0'", 1)
assert "pango_minor_req = 58" in msrc, "Expected pango_minor_req in meson.build"
msrc = msrc.replace("pango_minor_req = 58", "pango_minor_req = 56", 1)
# GTK 4.24 asks for GLib >= 2.89.3 (trixie has 2.84). Do NOT bundle a private static GLib (it exported its own
# g_type_*/g_hash_table_* that interposed over libgobject: GLib-GObject:ERROR g_type_register_static, crash of every
# GTK4 program started with LD_LIBRARY_PATH=/usr/lib/gtk-jelly): build against the system GLib instead.
import re
msrc, n = re.subn(r"glib_req\s*=\s*'>= [0-9.]+'", "glib_req           = '>= 2.84.0'", msrc, count=1)
assert n == 1, "Expected glib_req in meson.build"
assert "glib_minor_req = 90" in msrc, "Expected glib_minor_req in meson.build"
msrc = msrc.replace("glib_minor_req = 90", "glib_minor_req = 84", 1)

# GTK 4.24 uses a few GLib >= 2.86 helpers that trixie's GLib 2.84 lacks: provide them (header-only) from
# gdktypes.h, included by every GDK/GSK/GTK unit. Only precision/diagnostics suffer (svg error positions,
# ms-rounded frame timers, gzip OS byte); behaviour of the widgets is unchanged.
compat_h = os.path.join(root, "gdk/jellyglibcompat.h")
with open(compat_h, "w", encoding="utf-8") as f:
    f.write("""#pragma once
/* Pulsar: GLib 2.88/2.90 helpers missing from GLib 2.84 (Debian 13) */
#include <glib.h>
#include <gio/gio.h>
#ifndef G_NSEC_PER_SEC
#define G_NSEC_PER_SEC 1000000000
#endif
#if !GLIB_CHECK_VERSION (2, 87, 0)
#define g_get_monotonic_time_ns() ((gint64) g_get_monotonic_time () * 1000)
static inline GSource *
g_timeout_source_new_ns (guint64 ns)
{
  return g_timeout_source_new ((guint) ((ns + 999999) / 1000000));
}
#define g_zlib_compressor_set_os(compressor, os) ((void) (compressor), (void) (os))
#define G_USER_DIRECTORY_PROJECTS ((GUserDirectory) (G_USER_N_DIRECTORIES + 1))
static inline gsize
g_markup_parse_context_get_offset (GMarkupParseContext *context)
{
  (void) context;
  return 0;
}
static inline void
g_markup_parse_context_get_tag_start (GMarkupParseContext *context, size_t *line, size_t *chars, size_t *bytes)
{
  int l, c;
  g_markup_parse_context_get_position (context, &l, &c);
  if (line) *line = l;
  if (chars) *chars = c;
  if (bytes) *bytes = 0;
}
static inline void
g_markup_parse_context_get_attribute_position (GMarkupParseContext *context, guint attr,
                                               size_t *start_line, size_t *start_chars, size_t *start_bytes,
                                               size_t *end_line, size_t *end_chars, size_t *end_bytes)
{
  int l, c;
  (void) attr;
  g_markup_parse_context_get_position (context, &l, &c);
  if (start_line) *start_line = l;
  if (start_chars) *start_chars = c;
  if (end_line) *end_line = l;
  if (end_chars) *end_chars = c;
  if (start_bytes) *start_bytes = 0;
  if (end_bytes) *end_bytes = 0;
}
#endif
""")
types_p = os.path.join(root, "gdk/gdktypes.h")
with open(types_p, "r", encoding="utf-8") as f:
    tsrc = f.read()
anchor = "#include <glib.h>\n"
assert anchor in tsrc, "Expected glib.h include in gdktypes.h"
tsrc = tsrc.replace(anchor, anchor + "#include \"gdk/jellyglibcompat.h\"\n", 1)
with open(types_p, "w", encoding="utf-8") as f:
    f.write(tsrc)
with open(meson_p, "w", encoding="utf-8") as f:
    f.write(msrc)

h_p = os.path.join(root, "gdk/wayland/gdkdisplay-wayland.h")
with open(h_p, "r", encoding="utf-8") as f:
    hsrc = f.read()
assert "  struct wl_fixes *wl_fixes;" in hsrc, "Expected wl_fixes field in gdkdisplay-wayland.h"
hsrc = hsrc.replace(
    "  struct wl_fixes *wl_fixes;",
    "#if 0\n  struct wl_fixes *wl_fixes;\n#endif",
    1,
)
with open(h_p, "w", encoding="utf-8") as f:
    f.write(hsrc)

c_p = os.path.join(root, "gdk/wayland/gdkdisplay-wayland.c")
with open(c_p, "r", encoding="utf-8") as f:
    csrc = f.read()
bind_old = '''  else if (match_global (display_wayland, interface, version, wl_fixes_interface.name, 0))
    {
      display_wayland->wl_fixes =
        wl_registry_bind (display_wayland->wl_registry, id,
                          &wl_fixes_interface, MIN (version, WL_FIXES_VERSION));
    }'''
assert bind_old in csrc, "Expected wl_fixes bind block in gdkdisplay-wayland.c"
csrc = csrc.replace(bind_old, f"#if 0\n{bind_old}\n#endif", 1)

disp_old = '''  if (display_wayland->wl_fixes)
    {
      wl_fixes_destroy_registry (display_wayland->wl_fixes, display_wayland->wl_registry);
      g_clear_pointer (&display_wayland->wl_fixes, wl_fixes_destroy);
    }'''
assert disp_old in csrc, "Expected wl_fixes dispose block in gdkdisplay-wayland.c"
csrc = csrc.replace(disp_old, f"#if 0\n{disp_old}\n#endif", 1)

with open(c_p, "w", encoding="utf-8") as f:
    f.write(csrc)

seat_p = os.path.join(root, "gdk/wayland/gdkseat-wayland.c")
with open(seat_p, "r", encoding="utf-8") as f:
    ssrc = f.read()
seat_old = '''  if (state_w == WL_KEYBOARD_KEY_STATE_REPEATED &&
      wl_keyboard_get_version (keyboard) < WL_KEYBOARD_KEY_STATE_REPEATED_SINCE_VERSION)
    {
      g_warning ("Unexpected 'repeated' key state, wl_keyboard version is %d\\n",
                 wl_keyboard_get_version (keyboard));
      return;
    }

  press = state_w == WL_KEYBOARD_KEY_STATE_PRESSED ||
    state_w == WL_KEYBOARD_KEY_STATE_REPEATED;
  repeat = state_w == WL_KEYBOARD_KEY_STATE_REPEATED;'''
seat_new = '''#ifdef WL_KEYBOARD_KEY_STATE_REPEATED
  if (state_w == WL_KEYBOARD_KEY_STATE_REPEATED &&
      wl_keyboard_get_version (keyboard) < WL_KEYBOARD_KEY_STATE_REPEATED_SINCE_VERSION)
    {
      g_warning ("Unexpected 'repeated' key state, wl_keyboard version is %d\\n",
                 wl_keyboard_get_version (keyboard));
      return;
    }

  press = state_w == WL_KEYBOARD_KEY_STATE_PRESSED ||
    state_w == WL_KEYBOARD_KEY_STATE_REPEATED;
  repeat = state_w == WL_KEYBOARD_KEY_STATE_REPEATED;
#else
  press = state_w == WL_KEYBOARD_KEY_STATE_PRESSED;
  repeat = FALSE;
#endif'''
assert seat_old in ssrc, "Expected WL_KEYBOARD_KEY_STATE_REPEATED block in gdkseat-wayland.c"
ssrc = ssrc.replace(seat_old, seat_new, 1)
with open(seat_p, "w", encoding="utf-8") as f:
    f.write(ssrc)

# Debian Trixie ships Pango 1.56.3 (without Pango 1.57/1.58 APIs); guard them so
# libgtk-4.so.1 links directly against system libpango-1.0.so.0.
pango_compat_hdr = '''#if !PANGO_VERSION_CHECK (1, 57, 0)
typedef enum {
  PANGO_RENDER_COMPONENT_NONE          = 0,
  PANGO_RENDER_COMPONENT_PLAIN_GLYPH   = 1 << 0,
  PANGO_RENDER_COMPONENT_COLOR_GLYPH   = 1 << 1,
  PANGO_RENDER_COMPONENT_UNDERLINE     = 1 << 2,
  PANGO_RENDER_COMPONENT_OVERLINE      = 1 << 3,
  PANGO_RENDER_COMPONENT_STRIKETHROUGH = 1 << 4,
  PANGO_RENDER_COMPONENT_ALL           = 0x1f
} PangoRenderComponent;
#endif'''

pango_width_hdr = '''#if !PANGO_VERSION_CHECK (1, 58, 0) && !defined(PULSAR_PANGO_WIDTH_COMPAT)
#define PULSAR_PANGO_WIDTH_COMPAT 1
typedef enum {
  PANGO_WIDTH_ULTRA_CONDENSED = 500,
  PANGO_WIDTH_EXTRA_CONDENSED = 625,
  PANGO_WIDTH_CONDENSED       = 750,
  PANGO_WIDTH_SEMI_CONDENSED  = 875,
  PANGO_WIDTH_NORMAL          = 1000,
  PANGO_WIDTH_SEMI_EXPANDED   = 1125,
  PANGO_WIDTH_EXPANDED        = 1250,
  PANGO_WIDTH_EXTRA_EXPANDED  = 1500,
  PANGO_WIDTH_ULTRA_EXPANDED  = 2000
} PangoWidth;
#endif'''

for hdr_rel, anchor in [
    ("gtk/gtkcssenumvalueprivate.h", "#include <pango/pango.h>"),
    ("gtk/svg/gtksvgenumprivate.h", "#include \"gtksvgenums.h\""),
]:
    hp = os.path.join(root, hdr_rel)
    with open(hp, "r", encoding="utf-8") as f:
        hdata = f.read()
    if anchor in hdata:
        hdata = hdata.replace(anchor, f"{anchor}\n\n{pango_width_hdr}", 1)
    else:
        hdata = hdata.replace("#pragma once", f"#pragma once\n\n#include <pango/pango.h>\n{pango_width_hdr}", 1)
    with open(hp, "w", encoding="utf-8") as f:
        f.write(hdata)

sp_h = os.path.join(root, "gtk/svg/gtksvgpangoutilsprivate.h")
with open(sp_h, "r", encoding="utf-8") as f:
    sph = f.read()
assert "#include <pango/pangocairo.h>" in sph
sph = sph.replace("#include <pango/pangocairo.h>", f"#include <pango/pangocairo.h>\n\n{pango_compat_hdr}", 1)
with open(sp_h, "w", encoding="utf-8") as f:
    f.write(sph)

sp_c = os.path.join(root, "gtk/svg/gtksvgpangoutils.c")
with open(sp_c, "r", encoding="utf-8") as f:
    spc = f.read()
assert "  pango_cairo_layout_path_for_components (cr, layout, component);" in spc
spc = spc.replace(
    "  pango_cairo_layout_path_for_components (cr, layout, component);",
    "#if PANGO_VERSION_CHECK (1, 57, 0)\n  pango_cairo_layout_path_for_components (cr, layout, component);\n#else\n  (void) component;\n  pango_cairo_layout_path (cr, layout);\n#endif",
    1,
)
with open(sp_c, "w", encoding="utf-8") as f:
    f.write(spc)

css_c = os.path.join(root, "gtk/gtkcssstyle.c")
with open(css_c, "r", encoding="utf-8") as f:
    cssc = f.read()
css_old = "  v = style->font->font_width;\n  pango_font_description_set_width (description, gtk_css_number_value_get (v, 1000));"
assert css_old in cssc
cssc = cssc.replace(css_old, f"#if PANGO_VERSION_CHECK (1, 58, 0)\n{css_old}\n#endif", 1)
with open(css_c, "w", encoding="utf-8") as f:
    f.write(cssc)

gsk_c = os.path.join(root, "gtk/gskpango.c")
with open(gsk_c, "r", encoding="utf-8") as f:
    gskc = f.read()
gsk_old1 = "  PangoRenderComponent components;"
assert gsk_old1 in gskc
gskc = gskc.replace(gsk_old1, "#if PANGO_VERSION_CHECK (1, 57, 0)\n  PangoRenderComponent components;\n#endif", 1)
gsk_old2 = '''  components = pango_renderer_get_components (renderer);
  if ((components & (has_color_glyphs ? PANGO_RENDER_COMPONENT_COLOR_GLYPH
                                      : PANGO_RENDER_COMPONENT_PLAIN_GLYPH)) == 0)
    return;'''
assert gsk_old2 in gskc
gskc = gskc.replace(gsk_old2, f"#if PANGO_VERSION_CHECK (1, 57, 0)\n{gsk_old2}\n#endif", 1)
gsk_old3 = "  pango_renderer_set_components (PANGO_RENDERER (renderer), PANGO_RENDER_COMPONENT_ALL);"
assert gsk_old3 in gskc
gskc = gskc.replace(gsk_old3, f"#if PANGO_VERSION_CHECK (1, 57, 0)\n{gsk_old3}\n#endif", 1)
with open(gsk_c, "w", encoding="utf-8") as f:
    f.write(gskc)

svg_c = os.path.join(root, "gtk/svg/gtksvgrenderer.c")
with open(svg_c, "r", encoding="utf-8") as f:
    svgc = f.read()
svg_old1 = "  pango_font_description_set_width (font_desc, (unsigned int) svg_number_get (svg_element_get_current_value (self, SVG_PROPERTY_FONT_WIDTH), 1000.));"
assert svg_old1 in svgc
svgc = svgc.replace(svg_old1, f"#if PANGO_VERSION_CHECK (1, 58, 0)\n{svg_old1}\n#endif", 1)
svg_old2 = "  pango_renderer_set_components (PANGO_RENDERER (crenderer), component);"
assert svg_old2 in svgc
svgc = svgc.replace(svg_old2, f"#if PANGO_VERSION_CHECK (1, 57, 0)\n{svg_old2}\n#else\n  (void) component;\n#endif", 1)
with open(svg_c, "w", encoding="utf-8") as f:
    f.write(svgc)
PYEOF
        rm -rf "$OUT_CACHE"
        mkdir -p "$OUT_CACHE"
        if [ -f /etc/debian_version ]; then
            echo "🔨 Building GTK Jelly natively on Debian..."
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
            rm -rf /tmp/gtk-build
            cd "$BUILD_SRC"
            /usr/local/bin/meson setup /tmp/gtk-build --prefix=/usr --libdir=lib/gtk-jelly --buildtype=release \
                -Ddefault_library=shared \
                -Dx11-backend=true -Dwayland-backend=true \
                -Dmedia-gstreamer=disabled -Dprint-cpdb=disabled -Dprint-cups=disabled \
                -Dvulkan=disabled -Dcloudproviders=disabled -Dsysprof=disabled \
                -Dtracker=disabled -Dcolord=disabled -Daccesskit=disabled \
                -Dintrospection=disabled -Ddocumentation=false -Dman-pages=false \
                -Dscreenshots=false -Dbuild-demos=false -Dbuild-examples=false \
                -Dbuild-tests=false -Dbuild-testsuite=false
            ninja -C /tmp/gtk-build -k 0 -j"$(nproc)"
            if nm -D /tmp/gtk-build/gtk/libgtk-4.so.1* | grep -q wl_fixes_interface; then
                echo 'ERROR: libgtk-4.so.1 still references wl_fixes_interface!' >&2
                exit 1
            fi
            if ldd -r /tmp/gtk-build/gtk/libgtk-4.so.1* 2>&1 | grep -q 'undefined symbol'; then
                echo 'ERROR: libgtk-4.so.1 has undefined symbols against system libraries!' >&2
                ldd -r /tmp/gtk-build/gtk/libgtk-4.so.1* 2>&1 | grep 'undefined symbol' >&2
                exit 1
            fi
            cp -a /tmp/gtk-build/gtk/libgtk-4.so* "$OUT_CACHE/"
            rm -rf /tmp/gtk-build
        else
        docker run --rm \
            -v "$BUILD_SRC:/src" \
            -v "$OUT_CACHE:/out" \
            -w /src \
            debian:trixie bash -c "
                set -e
                trap 'chown -R $(id -u):$(id -g) /src /out 2>/dev/null || true' EXIT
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
                    -Ddefault_library=shared \
                    -Dx11-backend=true -Dwayland-backend=true \
                    -Dmedia-gstreamer=disabled -Dprint-cpdb=disabled -Dprint-cups=disabled \
                    -Dvulkan=disabled -Dcloudproviders=disabled -Dsysprof=disabled \
                    -Dtracker=disabled -Dcolord=disabled -Daccesskit=disabled \
                    -Dintrospection=disabled -Ddocumentation=false -Dman-pages=false \
                    -Dscreenshots=false -Dbuild-demos=false -Dbuild-examples=false \
                    -Dbuild-tests=false -Dbuild-testsuite=false
                ninja -C /tmp/gtk-build -j\$(nproc)
                if nm -D /tmp/gtk-build/gtk/libgtk-4.so.1* | grep -q wl_fixes_interface; then
                    echo 'ERROR: libgtk-4.so.1 still references wl_fixes_interface!' >&2
                    exit 1
                fi
                if ldd -r /tmp/gtk-build/gtk/libgtk-4.so.1* 2>&1 | grep -q 'undefined symbol'; then
                    echo 'ERROR: libgtk-4.so.1 has undefined symbols against system libraries!' >&2
                    ldd -r /tmp/gtk-build/gtk/libgtk-4.so.1* 2>&1 | grep 'undefined symbol' >&2
                    exit 1
                fi
                cp -a /tmp/gtk-build/gtk/libgtk-4.so* /out/
                chown -R $(id -u):$(id -g) /out
            "
        fi
        echo "$PATCH_HASH" > "$OUT_CACHE/.stamp"
    else
        # A non-Debian host (Arch) cannot build a Trixie-compatible libgtk-4 (glibc/wayland mismatch)
        # and there is no docker: do NOT fall back to an Arch build (it would not even exist here).
        # build-parallel.sh rebuilds this package in the Debian chroot (debian-chroot-build.sh),
        # which overwrites this placeholder .deb.
        echo "⚠️ No Debian host and no docker: skipping the host build of GTK Jelly (placeholder package)."
        echo "   Build it with: PKG/debian-chroot-build.sh pulsaros-gtk-jelly"
        mkdir -p "$STAGE_DIR/usr/lib/gtk-jelly"
        exit 0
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

# The GNOME portal backend is built against the distribution GTK/libadwaita. With the patched libgtk-4 forced
# by LD_LIBRARY_PATH it crashes (SEGV in g_param_spec_enum on Debian 13), and every app that reads settings
# through the portal then waits for the 25 s D-Bus timeout. It must run with the stock libraries.
mkdir -p "$STAGE_DIR/usr/lib/systemd/user/xdg-desktop-portal-gnome.service.d"
cat <<'EOF2' > "$STAGE_DIR/usr/lib/systemd/user/xdg-desktop-portal-gnome.service.d/10-pulsaros-gtk-jelly.conf"
[Service]
UnsetEnvironment=LD_LIBRARY_PATH
EOF2
chmod 644 "$STAGE_DIR/usr/lib/systemd/user/xdg-desktop-portal-gnome.service.d/10-pulsaros-gtk-jelly.conf"

# Clean up any source files copied into staging by package-and-deploy.sh
rm -rf "$STAGE_DIR/css" "$STAGE_DIR/gtk-jelly-${VER}.patch" "$STAGE_DIR/prepare-assets.sh"

echo "✅ Pulsar OS GTK Jelly staging complete."
