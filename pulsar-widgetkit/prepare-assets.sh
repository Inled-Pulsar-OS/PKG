#!/bin/bash
# Run by the Debian builder on the staging copy (and deleted afterwards): ship only the installed system.
# The source tree also holds tests, the translation sources and a sync helper that must not land in "/".
set -e
stage="${1:?staging directory}"
rm -rf "$stage/tests" "$stage/po" "$stage/sync-from-liquid-glass.sh"
find "$stage" -name __pycache__ -type d -prune -exec rm -rf {} +
find "$stage/usr" -type d -exec chmod 755 {} +
find "$stage/usr" -type f ! -path '*/usr/bin/*' -exec chmod 644 {} +
chmod 755 "$stage/usr/bin/pulsar-widget"
