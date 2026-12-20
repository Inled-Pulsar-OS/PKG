#!/bin/bash
# Pulsar OS - pulsar-thumbnailer asset preparer: builds the binary and stages it
# (/usr/bin/pulsar-thumbnailer, /usr/share/thumbnailers entry, licence, README).
set -euo pipefail
STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

cmake -S "$SCRIPT_DIR" -B "$WORK_DIR/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DPT_BUILD_TESTS=OFF -Wno-dev
cmake --build "$WORK_DIR/build" -j"$(nproc)"
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build"
install -Dm644 "$SCRIPT_DIR/LICENSE.txt" "$STAGE_DIR/usr/share/licenses/pulsar-thumbnailer/LICENSE.txt"
install -Dm644 "$SCRIPT_DIR/NOTICE" "$STAGE_DIR/usr/share/licenses/pulsar-thumbnailer/NOTICE"
install -Dm644 "$SCRIPT_DIR/README.md" "$STAGE_DIR/usr/share/doc/pulsar-thumbnailer/README.md"
echo "pulsar-thumbnailer prepared in staging."
