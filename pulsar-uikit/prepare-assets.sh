#!/bin/bash
# Pulsar OS - pulsar-uikit asset preparer: builds libuikit and stages it (library, headers, CMake package).
set -euo pipefail
STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

cmake -S "$SCRIPT_DIR" -B "$WORK_DIR/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_INSTALL_LIBDIR=lib \
    -DUIKIT_BUILD_APPS=OFF -DUIKIT_BUILD_TESTS=OFF -DUIKIT_USE_SYSTEM_DEPS=ON -Wno-dev
cmake --build "$WORK_DIR/build" -j"$(nproc)"
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build"
install -Dm644 "$SCRIPT_DIR/LICENSE.txt" "$STAGE_DIR/usr/share/licenses/pulsar-uikit/LICENSE.txt"
install -Dm644 "$SCRIPT_DIR/NOTICE" "$STAGE_DIR/usr/share/licenses/pulsar-uikit/NOTICE"
install -Dm644 "$SCRIPT_DIR/third_party/ionicons/LICENSE" "$STAGE_DIR/usr/share/licenses/pulsar-uikit/IONICONS-LICENSE"
echo "pulsar-uikit prepared in staging."
