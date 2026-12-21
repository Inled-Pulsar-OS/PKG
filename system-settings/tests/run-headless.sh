#!/bin/bash
# Runs display_probe and a scenario of pulsar-display-daemon against a private headless Mutter with two virtual
# monitors: own D-Bus session, own HOME, own Wayland socket, no window or sound on the real desktop.
# usage: run-headless.sh <build dir>     (the build must have -DSYSTEM_SETTINGS_BUILD_TESTS=ON)
set -euo pipefail
BUILD="$(realpath "${1:?usage: run-headless.sh <build dir>}")"
command -v mutter >/dev/null && command -v dbus-run-session >/dev/null || { echo "mutter / dbus-run-session not found: skipped"; exit 77; }
WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/home/.config"
SOCKET="pulsar-ss-test-$$"
# Monitor sets: different sizes (a mirror must be refused), then equal sizes with different refresh rates (a mirror works).
for monitors in "--virtual-monitor 1920x1080 --virtual-monitor 1280x720" "--virtual-monitor 1920x1080 --virtual-monitor 1920x1080@75"; do
    rm -f "$WORK/home/.config/monitors.xml" "$WORK/home/.config/pulsar/display-profiles.json"
    echo "== monitors: $monitors"
    env -i PATH=/usr/bin:/bin HOME="$WORK/home" XDG_RUNTIME_DIR="/run/user/$(id -u)" XDG_CONFIG_HOME="$WORK/home/.config" \
        XDG_CACHE_HOME="$WORK/home/.cache" XDG_DATA_HOME="$WORK/home/.local/share" LANG=C.UTF-8 \
        MONITORS="$monitors" SOCKET="$SOCKET" BUILD="$BUILD" \
        dbus-run-session -- bash -c '
            mutter --headless --wayland --no-x11 --wayland-display="$SOCKET" $MONITORS >"$XDG_CONFIG_HOME/mutter.log" 2>&1 &
            MUTTER=$!
            for i in $(seq 50); do [ -S "$XDG_RUNTIME_DIR/$SOCKET" ] && break; sleep 0.2; done
            set -e
            "$BUILD/display_probe"
            # daemon: remember, then re-apply a stored profile that mutter knows nothing about
            rm -f "$XDG_CONFIG_HOME/monitors.xml" "$XDG_CONFIG_HOME/pulsar/display-profiles.json"
            "$BUILD/pulsar-display-daemon" --once | grep -q "remember layout"
            test -s "$XDG_CONFIG_HOME/pulsar/display-profiles.json"
            "$BUILD/pulsar-display-daemon" --once | grep -q "nothing to do"
            kill $MUTTER; wait $MUTTER 2>/dev/null || true'
done
echo "headless display tests passed"
