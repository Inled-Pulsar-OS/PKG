#!/usr/bin/env bash
# check_symbols.sh <libuikit_c.so> <uikit_c.h>
# 1. every function declared with UIKIT_C_API in the header is exported;  2. nothing but uikit_* is exported.
set -euo pipefail
lib="$1"; header="$2"
exported="$(nm -D --defined-only "$lib" | awk '$2 ~ /^[TDBRVW]$/ {print $3}' | sed 's/@.*//' | sort -u)"
declared="$(grep -oE '^UIKIT_C_API [^;]*\buikit_[a-z0-9_]+\(' "$header" | grep -oE 'uikit_[a-z0-9_]+\($' | tr -d '(' | sort -u)"
status=0
missing="$(comm -13 <(printf '%s\n' "$exported") <(printf '%s\n' "$declared"))"
extra="$(printf '%s\n' "$exported" | grep -v '^uikit_' || true)"
undeclared="$(comm -23 <(printf '%s\n' "$exported" | grep '^uikit_' || true) <(printf '%s\n' "$declared"))"
[ -z "$missing" ] || { echo "declared but not exported:"; echo "$missing"; status=1; }
[ -z "$extra" ] || { echo "exported but not uikit_*:"; echo "$extra"; status=1; }
[ -z "$undeclared" ] || { echo "exported but not in the header:"; echo "$undeclared"; status=1; }
echo "$(printf '%s\n' "$declared" | wc -l) functions declared"
exit $status
