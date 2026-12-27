#!/bin/bash
# Screenshots of the Applications folder on a fake machine, in Xvfb with a fake HOME. Nothing real is touched.
# usage: run-apps-headless.sh <build-dir> <out-dir> [steps] [name] [appearance]
set -euo pipefail
B="$(realpath "$1")"; OUT="$(realpath -m "$2")"; STEPS="${3:-apps}"; NAME="${4:-apps}"; LOOK="${5:-light}"
HERE="$(cd "$(dirname "$0")" && pwd)"
FX="$OUT/fixture"; mkdir -p "$OUT"
[ -d "$FX/bin" ] || "$HERE/make_apps_fixture.sh" "$FX" >/dev/null
unset WAYLAND_DISPLAY DISPLAY DBUS_SESSION_BUS_ADDRESS SSH_AUTH_SOCK
export SDL_VIDEODRIVER=x11
export HOME="$FX/home" XDG_CONFIG_HOME="$FX/home/.config" XDG_CACHE_HOME="$FX/home/.cache" XDG_DATA_HOME="$FX/home/.local/share"
export XDG_DATA_DIRS="$FX/share:$FX/share/flatpak/exports/share" GIO_USE_VOLUME_MONITOR=unix
export GSETTINGS_SCHEMA_DIR=/usr/share/glib-2.0/schemas GSETTINGS_BACKEND=memory
export PULSAR_FILES_APPS_FIXTURE="$FX" UIKIT_APPEARANCE="$LOOK" UIKIT_DEMO="$STEPS" UIKIT_SCREENSHOT="$OUT/$NAME-$LOOK.png"
export UIKIT_SCREENSHOT_DELAY="${SHOT_DELAY:-1.5}" LANG="${LANG_OVERRIDE:-en_US.UTF-8}" UIKIT_RENDERER=gl
D=$((RANDOM % 80 + 20))
env -u WAYLAND_DISPLAY -u DBUS_SESSION_BUS_ADDRESS -u XDG_SESSION_ID -u XDG_RUNTIME_DIR_SESSION xvfb-run -a -s "-screen 0 1280x800x24" dbus-run-session -- "$B/pulsar-files" "$FX/home" 2>"$OUT/$NAME-$LOOK.log" || true
ls -la "$OUT/$NAME-$LOOK.png"
