#!/usr/bin/env python3
"""Regression: a new user must get the four custom shortcuts (Search Hub x2, Terminal x2) and nothing may
overwrite media-keys custom-keybindings with a partial list (OOTB and pulsaros-toggle-remap used to write custom0/1 only)."""
import re, sys, pathlib
R = pathlib.Path(__file__).resolve().parent
B = "/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/"
want = [f"{B}custom{i}/" for i in range(4)]
errs = []

def listed(text):
    return re.findall(r"^custom-keybindings=\[(.*?)\]", text, re.M)

for f in ("pulsaros-gnome/etc/dconf/db/local.d/00-pulsaros-theme",
          "pulsaros-gnome/usr/share/glib-2.0/schemas/90_pulsaros.gschema.override"):
    t = (R / f).read_text()
    for l in listed(t):
        if re.findall(r"'([^']+)'", l) != want:
            errs.append(f"{f}: custom-keybindings != 4 entries")
    if not listed(t):
        errs.append(f"{f}: no custom-keybindings")
    for cmd, binding in (("pulsaros-terminal", "<Primary><Alt>t"), ("pulsaros-terminal", "<Super>Return")):
        if binding not in t:
            errs.append(f"{f}: missing {binding}")

# Writers: any gsettings/dconf write of the list must contain all four paths
for f in ("pulsaros-welcome/usr/share/pulsaros/welcome_ootb.py", "pulsaros-search-hub/cli/pulsaros-toggle-remap"):
    t = (R / f).read_text()
    for m in re.finditer(r"custom-keybindings\"?,\s*\n?\s*\"(\[[^\"]*\])\"", t):
        paths = re.findall(r"'([^']+)'", m.group(1))
        if paths != want:
            errs.append(f"{f}: writes partial custom-keybindings list {paths}")
print("\n".join(errs) or "OK media-keys shortcuts")
sys.exit(1 if errs else 0)
