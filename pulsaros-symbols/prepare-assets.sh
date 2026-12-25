#!/bin/bash
# ==============================================================================
# Pulsar OS - PulsarSymbols icon theme asset preparer
# ==============================================================================
# Builds the PulsarSymbols icon theme (Ionicons, MIT) in the package staging
# directory from the vendored SVGs in third_party/ionicons. Offline.
# Needs python3 with shapely and svgelements (maintainers; package builds copy the
# committed theme instead and never run this).
# ==============================================================================
set -euo pipefail

STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "🎨 Building the PulsarSymbols icon theme..."
python3 "$SCRIPT_DIR/tools/generate_theme.py" --stage "$STAGE_DIR"

install -Dm644 "$SCRIPT_DIR/third_party/ionicons/LICENSE" "$STAGE_DIR/usr/share/licenses/pulsaros-symbols/IONICONS-LICENSE"

# Refresh the cache when the tool is available (harmless in a build chroot).
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -f -t "$STAGE_DIR/usr/share/icons/PulsarSymbols" >/dev/null 2>&1 || true
fi

echo "✅ PulsarSymbols icon theme ready."
