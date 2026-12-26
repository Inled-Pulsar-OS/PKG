#!/bin/bash
# ==============================================================================
# Pulsar OS - Welcome App Asset Preparer (Tauri RELEASE build)
# ==============================================================================
# English: Builds the React frontend and the Tauri shell in RELEASE mode with
#          the bundled dist/ assets, installs the binary at
#          /usr/lib/pulsaros-welcome/pulsaros-welcome (where the wrapper looks
#          for it) and purges all dev-mode artifacts (cargo target/, node_modules,
#          __pycache__) from the package.
# Español: Compila el frontend React y el shell Tauri en modo RELEASE con los
#          assets de dist/ empaquetados, instala el binario en
#          /usr/lib/pulsaros-welcome/pulsaros-welcome (donde lo busca el wrapper)
#          y purga todos los artefactos de desarrollo (cargo target/,
#          node_modules, __pycache__) del paquete.
#
# CRITICAL: a Tauri binary compiled in debug mode starts in "dev" behavior and
# tries to connect to the Vite dev server (devUrl, http://localhost:1420),
# showing a black window with "could not connect to localhost: connection
# refused". Shipping ANY debug binary is forbidden — this script only ever
# produces and installs release builds, and the wrapper refuses to launch the
# binary without the RELEASE_BUILD marker.
#
# Usage: prepare-assets.sh <STAGE_DIR>
#   PULSAR_WELCOME_SKIP_BUILD=1  → skip compilation (stage existing artifacts)
# ==============================================================================

set -e

PKG_ROOT="$(cd "$(dirname "$0")" && pwd)"
STAGE_DIR="${1:-$PKG_ROOT}"
SRC_DIR="$PKG_ROOT/usr/share/pulsaros-welcome"

echo "🎨 pulsaros-welcome: preparando assets (build RELEASE) → $STAGE_DIR"

# Directorios que NUNCA deben entrar en el paquete final empaquetado
JUNK_DIRS="src-tauri/target usr/bin/__pycache__"

# ------------------------------------------------------------------------------
# 0. Purga en el árbol fuente
# ------------------------------------------------------------------------------
purge_source() {
    for d in $JUNK_DIRS; do
        if [ -e "$SRC_DIR/$d" ]; then
            echo "🧹 Purgando artefactos de desarrollo del árbol fuente: $d"
            rm -rf "$SRC_DIR/$d" 2>/dev/null || true
        fi
    done
}

# ------------------------------------------------------------------------------
# 0b. Traducciones de las interfaces web: po/<lang>.po -> i18n/<lang>.json
#     (React/Tauri lo recoge de public/i18n al compilar con vite; la interfaz
#     WebKit de respaldo lo lee de ui/i18n). Los .mo de gettext los genera el
#     hook pulsar-i18n del PKGBUILD / constructor deb.
# ------------------------------------------------------------------------------
build_web_catalogues() {
    command -v msgfmt >/dev/null 2>&1 || { echo "⚠ msgfmt no encontrado (paquete gettext): interfaz web solo en inglés"; return 0; }
    python3 "$PKG_ROOT/po/po2json.py" "$PKG_ROOT/po" "$SRC_DIR/public/i18n"
    if [ -d "$STAGE_DIR/usr/share/pulsaros-welcome/ui" ]; then
        python3 "$PKG_ROOT/po/po2json.py" "$PKG_ROOT/po" "$STAGE_DIR/usr/share/pulsaros-welcome/ui/i18n"
    fi
}

# ------------------------------------------------------------------------------
# 1. Frontend: Siempre compilar con vite (build de producción)
# ------------------------------------------------------------------------------
build_frontend() {
    echo "📦 Compilando frontend de producción (vite)..."
    cd "$SRC_DIR"
    if [ -d "$SRC_DIR/dist" ]; then
        rm -rf "$SRC_DIR/dist" 2>/dev/null || sudo rm -rf "$SRC_DIR/dist" 2>/dev/null || chmod -R u+rwX "$SRC_DIR/dist" 2>/dev/null || true
    fi
    # vite 8 needs node >= 20.19 (trixie ships 20.19.x). Fail early with a clear message.
    command -v node >/dev/null 2>&1 || { echo "❌ node no encontrado (Debian: paquetes nodejs npm, ver build-deps.txt)"; exit 1; }
    _nv=$(node -p 'process.versions.node' 2>/dev/null || echo 0.0.0)
    if ! node -e 'const [a,b]=process.versions.node.split(".").map(Number);process.exit((a==20&&b>=19)||a>=22?0:1)'; then
        echo "❌ node $_nv < 20.19: vite 8 no funciona. Instala un nodejs >= 20.19 (o 22.12+)"; exit 1
    fi
    if command -v pnpm >/dev/null 2>&1; then
        echo "   gestor: pnpm (node $_nv)"
        pnpm install --frozen-lockfile || pnpm install
        pnpm run build
    else
        # Sin pnpm (p.ej. chroot Debian): npm con package-lock.json (reproducible)
        echo "   gestor: npm ci (node $_nv, sin pnpm)"
        if [ -f package-lock.json ]; then npm ci --no-audit --no-fund; else npm install --no-audit --no-fund; fi
        npm run build
    fi
    [ -f "$SRC_DIR/dist/index.html" ] || { echo "❌ El build de vite no generó dist/index.html"; exit 1; }
}

# ------------------------------------------------------------------------------
# 2. Shell Tauri en RELEASE con los assets de dist/ embebidos
# ------------------------------------------------------------------------------
build_tauri() {
    cd "$SRC_DIR/src-tauri"
    echo "🦀 Compilando Tauri en RELEASE (frontendDist=../dist embebido)..."
    if ! { cargo build --release --features custom-protocol --frozen 2>/dev/null \
        || cargo build --release --features custom-protocol; }; then
        # ULTIMO RECURSO (opt-in): reutilizar el binario release precompilado del arbol.
        # Puede estar enlazado contra otra glibc: no apto para ISO Debian sin revisar.
        if [ "${PULSAR_WELCOME_ALLOW_PREBUILT:-0}" = "1" ] && [ -x "$PKG_ROOT/usr/lib/pulsaros-welcome/pulsaros-welcome" ]; then
            echo "⚠⚠⚠ cargo FALLO: usando el binario PRECOMPILADO del arbol (PULSAR_WELCOME_ALLOW_PREBUILT=1) ⚠⚠⚠"
            mkdir -p target/release
            cp "$PKG_ROOT/usr/lib/pulsaros-welcome/pulsaros-welcome" target/release/pulsaros-welcome
        else
            echo "❌ cargo build fallo (PULSAR_WELCOME_ALLOW_PREBUILT=1 permite reutilizar el binario precompilado como ultimo recurso)"; exit 1
        fi
    fi
    [ -f "target/release/pulsaros-welcome" ] || { echo "❌ cargo no generó el binario release"; exit 1; }
    
    _size=$(stat -c%s "target/release/pulsaros-welcome" 2>/dev/null || echo 0)
    _dist_size=$(du -sb "$SRC_DIR/dist" 2>/dev/null | cut -f1 || echo 0)
    if [ "${_size:-0}" -lt "$((_dist_size + 3000000))" ] 2>/dev/null; then
        echo "❌ el binario (${_size}B) no embebe dist/ (${_dist_size}B) — ¿se compiló sin --features custom-protocol?"
        exit 1
    fi
    echo "✔ Binario RELEASE con assets embebidos (${_size} bytes)"
}

# ------------------------------------------------------------------------------
# 3. Instalación en staging y en el árbol del paquete
# ------------------------------------------------------------------------------
install_to_stage() {
    mkdir -p "$STAGE_DIR/usr/lib/pulsaros-welcome"
    mkdir -p "$PKG_ROOT/usr/lib/pulsaros-welcome"
    install -m 755 "$SRC_DIR/src-tauri/target/release/pulsaros-welcome" \
        "$STAGE_DIR/usr/lib/pulsaros-welcome/pulsaros-welcome"
    install -m 755 "$SRC_DIR/src-tauri/target/release/pulsaros-welcome" \
        "$PKG_ROOT/usr/lib/pulsaros-welcome/pulsaros-welcome"
    strip --strip-unneeded "$STAGE_DIR/usr/lib/pulsaros-welcome/pulsaros-welcome" 2>/dev/null || true
    strip --strip-unneeded "$PKG_ROOT/usr/lib/pulsaros-welcome/pulsaros-welcome" 2>/dev/null || true
    echo "release $(date -u '+%Y-%m-%dT%H:%M:%SZ')" > "$STAGE_DIR/usr/lib/pulsaros-welcome/RELEASE_BUILD"
    echo "release $(date -u '+%Y-%m-%dT%H:%M:%SZ')" > "$PKG_ROOT/usr/lib/pulsaros-welcome/RELEASE_BUILD"
    echo "✔ Binario RELEASE instalado en usr/lib/pulsaros-welcome/pulsaros-welcome"
}

# ------------------------------------------------------------------------------
# 4. Purga en staging (defensa en profundidad: el empaquetador copia el árbol
#    completo ANTES de ejecutar este hook)
# ------------------------------------------------------------------------------
purge_stage() {
    for d in $JUNK_DIRS; do
        if [ -e "$STAGE_DIR/usr/share/pulsaros-welcome/$d" ]; then
            echo "🧹 Purgando artefactos de desarrollo del staging: $d"
            rm -rf "$STAGE_DIR/usr/share/pulsaros-welcome/$d"
        fi
    done
    rm -rf "$STAGE_DIR/usr/share/pulsaros-welcome/src-tauri/target" 2>/dev/null || true
    # npm/pnpm dependencies (hundreds of MB of dev tooling), bytecode caches and editor backups
    # never belong in the .deb: the release binary already embeds dist/.
    rm -rf "$STAGE_DIR/usr/share/pulsaros-welcome/node_modules" 2>/dev/null || true
    find "$STAGE_DIR" -name __pycache__ -type d -prune -exec rm -rf {} + 2>/dev/null || true
    find "$STAGE_DIR" -name '*.bak' -type f -delete 2>/dev/null || true
}

build_web_catalogues

if [ "${PULSAR_WELCOME_SKIP_BUILD:-0}" = "1" ]; then
    echo "⏭️ PULSAR_WELCOME_SKIP_BUILD=1 — sin compilación (solo staging/purga)"
else
    build_frontend
    build_tauri
    install_to_stage
fi

purge_stage
purge_source

if [ -n "$SUDO_USER" ] && [ "$EUID" -eq 0 ]; then
    chown -R "$SUDO_USER:$(id -gn "$SUDO_USER")" "$PKG_ROOT" 2>/dev/null || true
fi

echo "✅ pulsaros-welcome: assets preparados (RELEASE, sin artefactos dev)"
