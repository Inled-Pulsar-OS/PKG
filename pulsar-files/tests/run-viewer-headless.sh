#!/bin/bash
# Screenshot of the viewer window (or Quick Look with MODE=quicklook) in Xvfb with a fake HOME and its own D-Bus session.
# Nothing reaches the user's session: the display, Wayland and bus variables are removed before anything starts.
# usage: run-viewer-headless.sh <build-dir> <out-dir> <file> <steps> <name> [light|dark] [delay]
set -euo pipefail
B="$(realpath "$1")"; OUT="$(realpath -m "$2")"; FILE="$(realpath "$3")"; STEPS="$4"; NAME="$5"; LOOK="${6:-light}"; DELAY="${7:-2.5}"
mkdir -p "$OUT/home" "$OUT/run"; chmod 700 "$OUT/run"
export XDG_RUNTIME_DIR="$OUT/run"
export HOME="$OUT/home" XDG_CONFIG_HOME="$OUT/home/.config" XDG_CACHE_HOME="$OUT/home/.cache" XDG_DATA_HOME="$OUT/home/.local/share"
export GIO_USE_VOLUME_MONITOR=unix UIKIT_APPEARANCE="$LOOK" LANG="${LANG_OVERRIDE:-en_US.UTF-8}" UIKIT_RENDERER=gl SDL_VIDEODRIVER=x11
export PULSAR_FILES_LIBEXEC="$B" UIKIT_SCREENSHOT="$OUT/$NAME-$LOOK.png" UIKIT_SCREENSHOT_DELAY="$DELAY" UIKIT_SCALE="${SCALE:-1}"
if [ "${MODE:-viewer}" = quicklook ]; then
  export UIKIT_DEMO="$STEPS"; ARGS=("$(dirname "$FILE")")
else
  export FILES_VIEWER_DEMO="$STEPS"; ARGS=(--viewer "$FILE")
fi
env -u WAYLAND_DISPLAY -u DISPLAY -u DBUS_SESSION_BUS_ADDRESS -u SSH_AUTH_SOCK \
  xvfb-run -a -s "-screen 0 1280x800x24" dbus-run-session -- "$B/pulsar-files" "${ARGS[@]}" 2>"$OUT/$NAME-$LOOK.log" || echo "exit code $?"
ls -la "$OUT/$NAME-$LOOK.png"
