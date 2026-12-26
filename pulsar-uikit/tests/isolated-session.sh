#!/usr/bin/env bash
# Runs a command inside a private, throw-away graphical session so UI tests never touch the real desktop:
#   * a private Xvfb on a free display (the real DISPLAY / WAYLAND_DISPLAY are NOT inherited),
#   * its own D-Bus session (dbus-run-session), a fake HOME and XDG_* directories under a temp dir,
#   * software OpenGL, no audio, no GVfs volume monitors.
#
#   tests/isolated-session.sh <command> [args...]
#
# The environment is rebuilt from scratch (env -i); only the variables below are passed on, so a test run
# can neither see nor change the user's settings. Used by the C, Python and Rust binding tests.
set -euo pipefail

for tool in Xvfb dbus-run-session; do
    command -v "$tool" >/dev/null || { echo "isolated-session: $tool not found" >&2; exit 127; }
done

tmp="$(mktemp -d "${TMPDIR:-/tmp}/uikit-session.XXXXXX")"
xvfb_pid=
child=
cleanup() {
    # the command runs in its own process group: take down everything it started (dbus, portals, helpers)
    [ -n "$child" ] && kill -TERM -- "-$child" 2>/dev/null || true
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null || true
    rm -rf "$tmp"
}
trap cleanup EXIT
trap 'exit 143' TERM INT

mkdir -p "$tmp/home/.config" "$tmp/home/.cache" "$tmp/home/.local/share" "$tmp/run"
chmod 700 "$tmp/run"

# -displayfd lets Xvfb pick a free display number and tell us which.
Xvfb -displayfd 3 -screen 0 1280x800x24 -nolisten tcp -noreset +extension GLX 3>"$tmp/display" >"$tmp/xvfb.log" 2>&1 &
xvfb_pid=$!
for _ in $(seq 1 100); do
    [ -s "$tmp/display" ] && break
    kill -0 "$xvfb_pid" 2>/dev/null || { cat "$tmp/xvfb.log" >&2; echo "isolated-session: Xvfb failed" >&2; exit 1; }
    sleep 0.05
done
[ -s "$tmp/display" ] || { echo "isolated-session: Xvfb did not report a display" >&2; exit 1; }
display=":$(tr -d '\n' <"$tmp/display")"

passthrough=()
for var in PATH LD_LIBRARY_PATH PKG_CONFIG_PATH PYTHONPATH PYTHONDONTWRITEBYTECODE PYTHONFAULTHANDLER \
           CARGO_HOME RUSTUP_HOME CARGO_TARGET_DIR CARGO_NET_OFFLINE RUSTFLAGS UIKIT_C_LIBRARY UIKIT_C_LIB_DIR ASAN_OPTIONS UBSAN_OPTIONS LSAN_OPTIONS LANG TERM; do
    [ -n "${!var-}" ] && passthrough+=("$var=${!var}")
done
# cargo keeps its registry under the real HOME; point it there read-only-ish instead of the fake one.
if [ -z "${CARGO_HOME-}" ] && [ -d "$HOME/.cargo" ]; then passthrough+=("CARGO_HOME=$HOME/.cargo"); fi
if [ -z "${RUSTUP_HOME-}" ] && [ -d "$HOME/.rustup" ]; then passthrough+=("RUSTUP_HOME=$HOME/.rustup"); fi

cd "${UIKIT_SESSION_CWD:-$PWD}"
# screenshots and logging switches are harmless and useful in tests
for var in UIKIT_SCREENSHOT UIKIT_SCREENSHOT_FRAMES UIKIT_SCREENSHOT_DELAY UIKIT_VERBOSE UIKIT_SCALE; do
    [ -n "${!var-}" ] && passthrough+=("$var=${!var}")
done

set +e
set -m  # job control: the background command gets its own process group
env -i "${passthrough[@]}" \
    HOME="$tmp/home" XDG_CONFIG_HOME="$tmp/home/.config" XDG_CACHE_HOME="$tmp/home/.cache" \
    XDG_DATA_HOME="$tmp/home/.local/share" XDG_RUNTIME_DIR="$tmp/run" \
    DISPLAY="$display" SDL_VIDEO_DRIVER=x11 SDL_AUDIODRIVER=dummy \
    UIKIT_RENDERER=opengl LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe \
    GIO_USE_VOLUME_MONITOR=unix GSETTINGS_BACKEND=keyfile GIO_USE_VFS=local \
    UIKIT_LANGUAGE=en UIKIT_REDUCE_MOTION=0 \
    dbus-run-session -- "$@" &
child=$!
wait "$child"
status=$?
child=   # finished by itself: nothing left to kill
exit $status
