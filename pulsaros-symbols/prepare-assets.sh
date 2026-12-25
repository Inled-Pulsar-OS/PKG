#!/bin/bash
# ==============================================================================
# Pulsar OS - SF Symbols icon theme asset preparer
# ==============================================================================
# Fetches the SF Symbols glyph set (sf-symbols-online) and builds the
# PulsarSymbols icon theme in the package staging directory.
# ==============================================================================
set -euo pipefail

STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

SF_REPO="${SF_SYMBOLS_REPO:-https://github.com/andrewtavis/sf-symbols-online}"
SF_COMMIT="${SF_SYMBOLS_COMMIT:-45a764728dec376b77f808f1043822389759e66a}"

if [ -n "${SF_SYMBOLS_SRC:-}" ] && [ -d "$SF_SYMBOLS_SRC/glyphs" ]; then
    echo "📂 Using local sf-symbols-online checkout: $SF_SYMBOLS_SRC"
    SF_GLYPHS="$SF_SYMBOLS_SRC/glyphs"
else
    echo "📥 Fetching SF Symbols glyphs..."
    git clone -q --filter=blob:none "$SF_REPO" "$WORK_DIR/sf-symbols"
    git -C "$WORK_DIR/sf-symbols" checkout -q "$SF_COMMIT"
    SF_GLYPHS="$WORK_DIR/sf-symbols/glyphs"
fi

echo "🎨 Building the PulsarSymbols icon theme..."
python3 "$SCRIPT_DIR/tools/generate_theme.py" \
    --sf-glyphs "$SF_GLYPHS" \
    --stage "$STAGE_DIR"

# Refresh the cache when the tool is available (harmless in a build chroot).
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -f -t "$STAGE_DIR/usr/share/icons/PulsarSymbols" >/dev/null 2>&1 || true
fi

echo "✅ PulsarSymbols icon theme ready."
