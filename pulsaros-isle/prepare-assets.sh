#!/bin/bash
# Pulsar OS - pulsaros-isle (Debian): builds isled / isle-shelf from upstream's source at the same
# pinned commit as the Arch PKGBUILD (arch/pkgbuilds/pulsaros-isle) and stages the patched extension.
# Run it inside the Debian chroot (PKG/debian-chroot-build.sh) so it links against Debian's libraries.
set -euo pipefail
STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
COMMIT=214af1e925b5c85cc896ab2d64aff30aaa862cef
SHA256=d205509f8f8751620a94466a4903d5dff2a7e976e9b9b5c4df4d22a37e84655f
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

curl -fsSL -o "$WORK_DIR/isle.tar.gz" "https://github.com/zickrian/isle/archive/$COMMIT.tar.gz"
echo "$SHA256  $WORK_DIR/isle.tar.gz" | sha256sum -c -
tar -xzf "$WORK_DIR/isle.tar.gz" -C "$WORK_DIR"
SRC="$WORK_DIR/isle-$COMMIT"
(cd "$SRC" && CARGO_TARGET_DIR="$WORK_DIR/target" cargo build --release --locked -p isle-daemon -p isle-shelf)

UUID=isle@zickrian.github.io
install -Dm755 -t "$STAGE_DIR/usr/bin" "$WORK_DIR/target/release/isled" "$WORK_DIR/target/release/isle-shelf" "$SRC/scripts/isle-charge-limit"

EXT="$STAGE_DIR/usr/share/gnome-shell/extensions/$UUID"
install -d "$EXT"
cp -r --no-preserve=ownership "$SCRIPT_DIR/gnome-extension/." "$EXT/"
install -Dm644 -t "$STAGE_DIR/usr/share/glib-2.0/schemas" "$EXT"/schemas/*.gschema.xml
rm -r "$EXT/schemas"
chmod -R u=rwX,go=rX "$EXT"

for service in io.github.zickrian.isle.Daemon.service io.github.zickrian.isle.ShelfWindow.service isled.service; do
    sed -e 's|@BINDIR@|/usr/bin|' -e 's|file://%h/.local/share/doc/isle|file:///usr/share/doc/isle|' \
        "$SCRIPT_DIR/data/$service" > "$WORK_DIR/$service"
done
install -Dm644 -t "$STAGE_DIR/usr/share/dbus-1/services" \
    "$WORK_DIR/io.github.zickrian.isle.Daemon.service" "$WORK_DIR/io.github.zickrian.isle.ShelfWindow.service"
install -Dm644 -t "$STAGE_DIR/usr/lib/systemd/user" "$WORK_DIR/isled.service"
install -Dm644 -t "$STAGE_DIR/usr/share/fonts/isle" "$SRC/data/fonts/InterVariable.ttf"
install -Dm644 -t "$STAGE_DIR/usr/share/doc/pulsaros-isle" "$SCRIPT_DIR/PULSAR-CHANGES.md" "$SRC/README.md"
install -Dm644 "$SRC/LICENSE" "$STAGE_DIR/usr/share/doc/pulsaros-isle/copyright"
install -Dm644 "$SRC/data/fonts/Inter-LICENSE.txt" "$STAGE_DIR/usr/share/doc/pulsaros-isle/Inter-LICENSE.txt"

# Source-tree files that package-and-deploy copies next to DEBIAN/ must not end up in "/".
rm -rf "$STAGE_DIR/gnome-extension" "$STAGE_DIR/data" "$STAGE_DIR/PULSAR-CHANGES.md"
echo "pulsaros-isle prepared in staging."
