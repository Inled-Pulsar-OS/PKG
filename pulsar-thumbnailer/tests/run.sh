#!/bin/bash
# ctest entry point: run.sh /path/to/pulsar-thumbnailer [workdir]
set -euo pipefail
BIN="${1:?usage: run.sh <pulsar-thumbnailer binary> [workdir]}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK="${2:-$(mktemp -d)}"
exec python3 -I "$HERE/run_tests.py" "$BIN" "$WORK" "$HERE"
