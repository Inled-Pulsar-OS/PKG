#!/bin/bash
# ==============================================================================
# Pulsar OS - build Debian (.deb) packages inside a clean Debian trixie chroot.
#
# Why: package-and-deploy.sh builds natively on the host. On Arch that links the
# C++/Rust programs against the host's glibc/libstdc++ (e.g. GLIBC_2.44), which
# does not exist on Debian trixie (2.41), so the resulting .deb is unusable.
# This script mounts an OVERLAY on top of the cached Debian base used by the ISO
# build (the base is never modified; changes live in a throw-away upper dir),
# installs the build tools there and runs package-and-deploy.sh --no-arch inside.
#
# Usage:  sudo ./debian-chroot-build.sh <package> [<package> ...]
#   packages are built in the given order (list pulsar-uikit before the apps
#   that link against it: the freshly built .deb is installed in the chroot).
# Env:    DEBIAN_BASE  (default ../ISO/build/rootfs-base-stable-debian-minimal)
#         KEEP_OVERLAY=1 keep the overlay for inspection
# ==============================================================================
set -euo pipefail

[ "$(id -u)" = 0 ] || exec sudo -E "$0" "$@"
[ $# -gt 0 ] || { echo "usage: $0 <package> [...]"; exit 1; }

PKG_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASE="${DEBIAN_BASE:-$PKG_DIR/../ISO/build/rootfs-base-stable-debian-minimal}"
BASE="$(realpath "$BASE")"
WORK="$PKG_DIR/build/debian-chroot"
OWNER="$(stat -c %U "$PKG_DIR")"
# appinstall (standalone repo; appinstall-gui is built from its gui/ folder): bind it into the chroot too
APPINSTALL_DIR=""
for c in "${APPINSTALL_SRC:-}" "$PKG_DIR/../../appinstall" "$PKG_DIR/../appinstall" "$(getent passwd "$OWNER" | cut -d: -f6)/Documentos/appinstall"; do
    [ -n "$c" ] && [ -f "$c/gui/CMakeLists.txt" ] && { APPINSTALL_DIR="$(cd "$c" && pwd)"; break; }
done
[ -d "$BASE/usr" ] || { echo "Debian base not found: $BASE"; exit 1; }

cleanup() {
    for m in "$WORK/merged/dev/pts" ${APPINSTALL_DIR:+"$WORK/merged$APPINSTALL_DIR"} "$WORK/merged/dev" "$WORK/merged/proc" "$WORK/merged/sys" "$WORK/merged$PKG_DIR" "$WORK/merged"; do
        mountpoint -q "$m" && umount -l "$m" || true
    done
    [ "${KEEP_OVERLAY:-0}" = 1 ] || rm -rf "$WORK/upper" "$WORK/work"
}
trap cleanup EXIT

cleanup
mkdir -p "$WORK/upper" "$WORK/work" "$WORK/merged"
mount -t overlay overlay -o "lowerdir=$BASE,upperdir=$WORK/upper,workdir=$WORK/work" "$WORK/merged"
mount --bind /dev "$WORK/merged/dev"
mount -t devpts devpts "$WORK/merged/dev/pts" 2>/dev/null || true
mount -t proc proc "$WORK/merged/proc"
mount -t sysfs sysfs "$WORK/merged/sys"
mkdir -p "$WORK/merged$PKG_DIR"
mount --bind "$PKG_DIR" "$WORK/merged$PKG_DIR"
if [ -n "$APPINSTALL_DIR" ]; then
    mkdir -p "$WORK/merged$APPINSTALL_DIR"
    mount --bind "$APPINSTALL_DIR" "$WORK/merged$APPINSTALL_DIR"
fi
rm -f "$WORK/merged/etc/resolv.conf"
printf 'nameserver 1.1.1.1\nnameserver 8.8.8.8\n' > "$WORK/merged/etc/resolv.conf"

cat > "$WORK/merged/tmp/pulsar-build-inner.sh" <<'INNER'
#!/bin/bash
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8 LC_ALL=C.UTF-8
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
PKG_DIR="$1"; shift
apt-get update -qq
# Toolchain + the -dev packages of every native Pulsar program (uikit chain, Rust helpers)
apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build pkg-config fakeroot dpkg-dev git curl ca-certificates \
    python3 gettext xz-utils zstd unzip zip libarchive-tools libglib2.0-bin rsync imagemagick librsvg2-bin \
    libsdl3-dev libsdl3-ttf-dev libfreetype-dev libfontconfig-dev libdbus-1-dev \
    libwayland-dev wayland-protocols libgl-dev libegl-dev libvulkan-dev glslang-tools \
    libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev libwebp-dev libarchive-dev \
    libglib2.0-dev libgdk-pixbuf-2.0-dev libgtk-4-dev libpango1.0-dev libcairo2-dev libpoppler-glib-dev libadwaita-1-dev libgraphene-1.0-dev \
    librsvg2-dev libheif-dev libjxl-dev libraw-dev libzip-dev libxml2-dev libqpdf-dev \
    cargo-web rustc-web
# trixie's plain rustc is 1.85; current gtk4-rs crates need >= 1.92: use Debian's rustc-web (1.96).
RUSTC_BIN="$(dpkg -L rustc-web | grep -E '/bin/rustc(-web)?$' | head -1)"
CARGO_BIN="$(dpkg -L cargo-web | grep -E '/bin/cargo(-web)?$' | head -1)"
echo "rustc: $RUSTC_BIN cargo: $CARGO_BIN"
ln -sf "$RUSTC_BIN" /usr/local/bin/rustc
ln -sf "$CARGO_BIN" /usr/local/bin/cargo
export RUSTC="$RUSTC_BIN"
cd "$PKG_DIR"
# Apps link against pulsar-uikit: use the newest .deb already built unless it is rebuilt below.
if ! printf '%s\n' "$@" | grep -qx pulsar-uikit; then
    u=$(ls -t build/packages/pulsar-uikit_*_amd64.deb 2>/dev/null | head -1 || true)
    [ -z "$u" ] || dpkg -i --force-depends "$u"
fi
for p in "$@"; do
    echo "################ $p (Debian trixie chroot) ################"
    # Packages that declare their own build dependencies (<pkg>/build-deps.txt, "debian: ..." line)
    if [ -f "$p/build-deps.txt" ]; then
        deps=$(sed -n 's/^debian:[[:space:]]*//p' "$p/build-deps.txt" | head -1)
        if [ -n "$deps" ]; then
            echo "   installing build-deps of $p: $deps"
            # shellcheck disable=SC2086
            apt-get install -y --no-install-recommends $deps
        fi
    fi
    ./package-and-deploy.sh "$p" --no-arch
    # Later packages link against the freshly built library/headers.
    if [ "$p" = pulsar-uikit ]; then
        dpkg -i --force-depends build/packages/pulsar-uikit_*_amd64.deb
    fi
done
INNER
chmod +x "$WORK/merged/tmp/pulsar-build-inner.sh"

chroot "$WORK/merged" env APPINSTALL_SRC="$APPINSTALL_DIR" /bin/bash /tmp/pulsar-build-inner.sh "$PKG_DIR" "$@"
# Files written by the root build inside the bind-mounted tree belong to the user again.
chown -R "$OWNER:$OWNER" "$PKG_DIR/build" "$PKG_DIR"/*/DEBIAN 2>/dev/null || true
echo "✅ Debian chroot build finished: $*"
