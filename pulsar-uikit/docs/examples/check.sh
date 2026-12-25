#!/usr/bin/env bash
# Builds all examples and runs each one for a few frames in a private headless mutter session, saving a
# screenshot in <outdir>/<name>.png. Nothing is opened on your real desktop.
#   docs/examples/check.sh [outdir]        (default: ./build/examples-check)
# Needs: cmake, ninja, mutter, dbus-run-session and an installed pulsar-uikit.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="$(realpath -m "${1:-build/examples-check}")"
mkdir -p "$out/home" "$out/run"
chmod 700 "$out/run"
cmake -S "$here" -B "$out/build" -G Ninja >/dev/null
cmake --build "$out/build"
fail=0
for exe in "$out"/build/example-*; do
    [ -x "$exe" ] || continue
    name="${exe##*/example-}"
    rm -f "$out/$name.png"
    env -i HOME="$out/home" XDG_RUNTIME_DIR="$out/run" PATH=/usr/bin LANG=C.UTF-8 \
        GSETTINGS_BACKEND=keyfile XDG_CONFIG_HOME="$out/home/.config" SDL_AUDIODRIVER=dummy \
        UIKIT_SCREENSHOT="$out/$name.png" UIKIT_SCREENSHOT_FRAMES=8 \
        timeout 60 dbus-run-session -- mutter --headless --wayland --no-x11 --virtual-monitor 1280x800 -- "$exe" \
        >"$out/$name.log" 2>&1 || true
    if [ -s "$out/$name.png" ]; then echo "ok    $name"; else echo "FAIL  $name (see $out/$name.log)"; fail=1; fi
done

# Translation demo: compile po/es.po and render the i18n example in Spanish.
if [ -x "$out/build/example-i18n" ] && command -v msgfmt >/dev/null; then
    mkdir -p "$out/locale/es/LC_MESSAGES"
    msgfmt "$here/po/es.po" -o "$out/locale/es/LC_MESSAGES/example-i18n.mo"
    rm -f "$out/i18n-es.png"
    env -i HOME="$out/home" XDG_RUNTIME_DIR="$out/run" PATH=/usr/bin LANG=C.UTF-8 \
        GSETTINGS_BACKEND=keyfile XDG_CONFIG_HOME="$out/home/.config" \
        UIKIT_LANGUAGE=es UIKIT_LOCALEDIR="$out/locale" \
        UIKIT_SCREENSHOT="$out/i18n-es.png" UIKIT_SCREENSHOT_FRAMES=8 \
        timeout 60 dbus-run-session -- mutter --headless --wayland --no-x11 --virtual-monitor 1280x800 -- \
        "$out/build/example-i18n" >"$out/i18n-es.log" 2>&1 || true
    if [ -s "$out/i18n-es.png" ]; then echo "ok    i18n (es)"; else echo "FAIL  i18n (es)"; fail=1; fi
fi
exit $fail
