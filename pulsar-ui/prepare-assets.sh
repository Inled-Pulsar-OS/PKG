#!/bin/bash
# Pulsar OS - PulsarUI runtime and SDK asset preparer: builds the runtime against the installed pulsar-uikit
# and installs it together with the Python SDK, examples and protocol documentation.
set -euo pipefail

STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

echo "Compiling the PulsarUI runtime..."
cmake -S "$SCRIPT_DIR" -B "$WORK_DIR/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -Wno-dev
cmake --build "$WORK_DIR/build" -j"$(nproc)"
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build"

echo "🐍 Installing the reference SDK..."
install -Dm644 "$SCRIPT_DIR/sdk/pulsarui/__init__.py" \
    "$STAGE_DIR/usr/lib/pulsar-ui/sdk/pulsarui/__init__.py"
install -Dm755 "$SCRIPT_DIR/sdk/pulsarui/__main__.py" \
    "$STAGE_DIR/usr/lib/pulsar-ui/sdk/pulsarui/__main__.py"
# Make `import pulsarui` work out of the box on the target system. Debian uses
# dist-packages; Arch/Pulsar OS uses site-packages.
if [ -z "${PYTHON_SITE:-}" ]; then
    PYTHON_SITE="$(python3 -c 'import site; print(site.getsitepackages()[0])' 2>/dev/null || echo '/usr/lib/python3.14/site-packages')"
fi
install -Dm644 "$SCRIPT_DIR/sdk/pulsarui/__init__.py" "$STAGE_DIR$PYTHON_SITE/pulsarui/__init__.py"
install -Dm755 "$SCRIPT_DIR/sdk/pulsarui/__main__.py" "$STAGE_DIR$PYTHON_SITE/pulsarui/__main__.py"
install -Dm644 "$SCRIPT_DIR/PROTOCOL.md" "$STAGE_DIR/usr/share/doc/pulsar-ui/PROTOCOL.md"
install -Dm644 "$SCRIPT_DIR/README.md" "$STAGE_DIR/usr/share/doc/pulsar-ui/README.md"
install -Dm644 "$SCRIPT_DIR/examples/hello.py" "$STAGE_DIR/usr/share/doc/pulsar-ui/examples/hello.py"

echo "✅ PulsarUI runtime and SDK ready."
