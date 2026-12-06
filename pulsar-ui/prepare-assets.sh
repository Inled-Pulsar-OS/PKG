#!/bin/bash
# ==============================================================================
# Pulsar OS - PulsarUI runtime and SDK asset preparer
# ==============================================================================
# Builds the language-agnostic PulsarUI runtime from Forma and installs it,
# together with the Python SDK, examples and protocol documentation, into the
# package staging directory.
# ==============================================================================
set -euo pipefail

STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

FORMA_COMMIT="${FORMA_COMMIT:-e0a23a7348f5846e50872b829278d188a4288b5f}"
FORMA_REPO="${FORMA_REPO:-https://github.com/skjsbsnq/Forma.git}"

if [ -n "${FORMA_SRC:-}" ] && [ -d "$FORMA_SRC" ]; then
    echo "📂 Using local Forma checkout: $FORMA_SRC"
    cp -r "$FORMA_SRC" "$WORK_DIR/forma"
elif [ -d "/tmp/forma" ]; then
    echo "📂 Reusing /tmp/forma checkout"
    cp -r "/tmp/forma" "$WORK_DIR/forma"
else
    echo "📥 Fetching Forma at $FORMA_COMMIT..."
    git clone -q --filter=blob:none "$FORMA_REPO" "$WORK_DIR/forma"
    git -C "$WORK_DIR/forma" checkout -q "$FORMA_COMMIT"
fi

if [ -d "$SCRIPT_DIR/overlay" ]; then
    echo "🎨 Applying PulsarUI overlay..."
    cp -rf "$SCRIPT_DIR/overlay/"* "$WORK_DIR/forma/"
fi

if [ -d "$SCRIPT_DIR/overlay" ]; then
    echo "🎨 Applying Pulsar OS customizations from overlay..."
    cp -rf "$SCRIPT_DIR/overlay/"* "$WORK_DIR/forma/"
fi

echo "🔨 Compiling the PulsarUI runtime..."
if [ -f "$WORK_DIR/forma/src/platform/sdl_platform.cpp" ] && ! grep -q "ifdef SDL_EVENT_PINCH_UPDATE" "$WORK_DIR/forma/src/platform/sdl_platform.cpp"; then
    python3 -c 'p="'"$WORK_DIR"'/forma/src/platform/sdl_platform.cpp"; s=open(p).read(); o="        case SDL_EVENT_PINCH_UPDATE:\n            out.type = EventType::Pinch;\n            out.window = e.pinch.windowID;\n            out.scale = e.pinch.scale;\n            return true;"; s=s.replace(o,"#ifdef SDL_EVENT_PINCH_UPDATE\n"+o+"\n#endif") if o in s else s; open(p,"w").write(s)'
fi
cmake -S "$WORK_DIR/forma" -B "$WORK_DIR/build" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DMAYONNAISE_BUILD_APPS=ON \
    -DMAYONNAISE_BUILD_TESTS=OFF \
    -DMAYONNAISE_USE_SYSTEM_DEPS=ON \
    -DCMAKE_EXE_LINKER_FLAGS="-Wl,--allow-shlib-undefined" \
    -Wno-dev
cmake --build "$WORK_DIR/build" --target pulsar-ui -j"$(nproc)"
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build" --component pulsar_ui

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
