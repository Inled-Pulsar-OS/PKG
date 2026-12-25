#!/bin/bash
# Pulsar OS - AppInstall native front-end packager. The source lives in the appinstall repo (gui/);
# in PKG it is the `appinstall` submodule (PKG/appinstall); this script finds it, builds it against the installed pulsar-uikit and compiles the translations.
set -euo pipefail
STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

SRC=""
for cand in "${APPINSTALL_SRC:-}" "$SCRIPT_DIR/../appinstall" "$SCRIPT_DIR/../../appinstall" "$SCRIPT_DIR/../../../appinstall" "$SCRIPT_DIR/../../../../appinstall" "$HOME/Documentos/appinstall"; do
    [ -n "$cand" ] && [ -f "$cand/gui/CMakeLists.txt" ] && { SRC="$(cd "$cand" && pwd)"; break; }
done
if [ -z "$SRC" ]; then
    git clone --depth 1 https://github.com/InledGroup/appinstall.git "$WORK_DIR/appinstall-repo"
    SRC="$WORK_DIR/appinstall-repo"
fi
GUI="$SRC/gui"

cmake -S "$GUI" -B "$WORK_DIR/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -Wno-dev
cmake --build "$WORK_DIR/build" -j"$(nproc)"
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build"

for po in "$GUI"/po/*.po; do
    lang="$(basename "$po" .po)"
    mkdir -p "$STAGE_DIR/usr/share/locale/$lang/LC_MESSAGES"
    msgfmt -o "$STAGE_DIR/usr/share/locale/$lang/LC_MESSAGES/appinstall-gui.mo" "$po"
done
echo "appinstall-gui prepared in staging (source: $SRC/gui)."
