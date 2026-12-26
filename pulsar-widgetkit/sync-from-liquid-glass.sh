#!/bin/sh
# The JSON Schemas and the hello-widget template are authored in the Pulsar-Liquid-Glass submodule (next to the
# spec and the host that implements them). This package ships copies so `pulsar-widget` works on its own.
# Run this after changing either, then commit both sides; tests/test_sync.py fails if they drift apart.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
lg="$here/../Pulsar-Liquid-Glass"
share="$here/usr/share/pulsar-widgetkit"
mkdir -p "$share/schema" "$share/templates"
cp "$lg/schema/widget.schema.json" "$lg/schema/index.schema.json" "$share/schema/"
rm -rf "$share/templates/hello-widget"
mkdir -p "$share/templates/hello-widget"
cp -r "$lg/templates/hello-widget/org.example.hello" "$share/templates/hello-widget/"
echo "synced from $lg"
