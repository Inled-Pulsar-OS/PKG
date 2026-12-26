#!/usr/bin/env bash
# check_install.sh <build-dir> <source-dir>
# Installs the build into a temporary prefix and builds a C consumer against it twice: with pkg-config and with
# find_package(uikit-c). Neither needs a display. Nothing is installed on the system.
set -euo pipefail
build="$1"; src="$2"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
cmake --install "$build" --prefix "$tmp/prefix" >/dev/null
# the .pc file bakes the configure-time prefix: point it at the temporary one for this check
sed -i "s|^prefix=.*|prefix=$tmp/prefix|" "$tmp"/prefix/lib*/pkgconfig/uikit-c.pc
libdir="$(dirname "$(ls "$tmp"/prefix/lib*/libuikit_c.so)")"
export LD_LIBRARY_PATH="$libdir:$(dirname "$(find "$build" -name 'libuikit.so.0' | head -1)")"

echo "== pkg-config"
PKG_CONFIG_PATH="$libdir/pkgconfig" pkg-config --exists 'uikit-c >= 0.5'
cc -std=c99 -Wall -Wextra -Werror $(PKG_CONFIG_PATH="$libdir/pkgconfig" pkg-config --cflags uikit-c) \
   "$src/tests/capi/consumer/main.c" $(PKG_CONFIG_PATH="$libdir/pkgconfig" pkg-config --libs uikit-c) -o "$tmp/pc-consumer"
"$tmp/pc-consumer"

echo "== CMake package"
cmake -S "$src/tests/capi/consumer" -B "$tmp/cm" -DCMAKE_PREFIX_PATH="$tmp/prefix" >/dev/null
cmake --build "$tmp/cm" >/dev/null
"$tmp/cm/consumer"
