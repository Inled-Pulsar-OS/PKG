#!/usr/bin/env python3
"""po2json.py <po-dir> <out-dir>: one <lang>.json per po/<lang>.po for the web front-ends (t("English") -> text).

The .po files are compiled with msgfmt first, so fuzzy and untranslated entries are skipped exactly as in the .mo files.
Keys are the English msgids; plural entries map to a list of forms; a msgctxt is prefixed as "ctx\\x04msgid".
Used by prepare-assets.sh; only needs Python 3 and gettext.
"""
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def read_mo(data):
    magic = struct.unpack("<I", data[:4])[0]
    fmt = "<" if magic == 0x950412DE else ">"
    _, _, count, orig, trans = struct.unpack(fmt + "5I", data[:20])
    out = {}
    for i in range(count):
        ol, oo = struct.unpack(fmt + "2I", data[orig + 8 * i: orig + 8 * i + 8])
        tl, to = struct.unpack(fmt + "2I", data[trans + 8 * i: trans + 8 * i + 8])
        key = data[oo:oo + ol].decode("utf-8")
        val = data[to:to + tl].decode("utf-8")
        if not key:  # header
            continue
        key = key.split("\0")[0]  # plural: keep the singular as key
        out[key] = val.split("\0") if "\0" in val else val
    return out


def main(po_dir, out_dir):
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    n = 0
    for po in sorted(Path(po_dir).glob("*.po")):
        with tempfile.TemporaryDirectory() as tmp:
            mo = Path(tmp) / "t.mo"
            subprocess.run(["msgfmt", "-o", str(mo), str(po)], check=True)
            table = read_mo(mo.read_bytes())
        (out / f"{po.stem}.json").write_text(json.dumps(table, ensure_ascii=False, indent=0, sort_keys=True), encoding="utf-8")
        n += 1
    print(f"po2json: {n} catalogue(s) -> {out}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
