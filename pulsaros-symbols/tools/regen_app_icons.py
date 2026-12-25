#!/usr/bin/env python3
"""Replaces the inner glyph of three Pulsar application icons (optimizer, feedback, VPN) with Ionicons (MIT) drawings.
The glyph is a filled path on a 24 grid, white, placed by the transform the icon already had.

    /tmp/v/bin/python tools/regen_app_icons.py [PKG-root]
"""
import pathlib, re, sys
ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parent / "pulsar-uikit" / "tools"))
sys.path.insert(0, str(ROOT / "tools"))
from ionicons_geom import svg_geometry  # noqa: E402
from regen_extension_icons import _abs  # noqa: E402
from shapely import affinity  # noqa: E402

PKG = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT.parent
ION = ROOT / "third_party" / "ionicons" / "svg"

def glyph24(name, box=20.0):
    g = svg_geometry((ION / f"{name}.svg").read_text())
    minx, miny, maxx, maxy = g.bounds
    k = box / max(maxx - minx, maxy - miny)
    g = affinity.scale(affinity.translate(g, -minx, -miny), k, k, origin=(0, 0))
    return _abs(affinity.translate(g, (24 - (maxx - minx) * k) / 2, (24 - (maxy - miny) * k) / 2).simplify(0.015))

def sub(path, start_re, end_marker, new_block):
    p = PKG / path
    s = p.read_text()
    m = re.search(start_re, s)
    e = s.index(end_marker, m.start()) + len(end_marker)
    p.write_text(s[:m.start()] + new_block + s[e:])

# optimizer: rocket (the porthole cutout of the old drawing is part of the Ionicons shape)
s = (PKG / "pulsaros-essential/usr/share/icons/hicolor/scalable/apps/pulsaros-optimizer.svg").read_text()
m = re.search(r'  <!-- Lucide Rocket Icon.*?</g>\n', s, re.S)
(PKG / "pulsaros-essential/usr/share/icons/hicolor/scalable/apps/pulsaros-optimizer.svg").write_text(
    s[:m.start()] + '  <!-- Ionicons rocket (MIT), white -->\n  <g filter="url(#shadow)" transform="translate(64, 64) scale(3.2) translate(-12, -12)">\n'
    f'    <path fill="#ffffff" fill-rule="evenodd" d="{glyph24("rocket")}"/>\n  </g>\n' + s[m.end():])

s = (PKG / "pulsaros-feedback/usr/share/icons/hicolor/scalable/apps/pulsaros-feedback.svg").read_text()
m = re.search(r'  <!-- Lucide Icon: MessageSquareShare.*?</g>\n', s, re.S)
block = ('  <!-- Ionicons chat bubble (MIT), white -->\n  <g transform="translate(106, 106) scale(12.5)">\n'
         f'    <path fill="#FFFFFF" fill-rule="evenodd" d="{glyph24("chatbox-ellipses")}"/>\n  </g>\n')
for f in ("pulsaros-feedback.svg", "es.inled.PulsarFeedback.svg"):
    q = PKG / "pulsaros-feedback/usr/share/icons/hicolor/scalable/apps" / f
    t = q.read_text(); mm = re.search(r'  <!-- Lucide Icon: MessageSquareShare.*?</g>\n', t, re.S)
    if mm: q.write_text(t[:mm.start()] + block + t[mm.end():])

q = PKG / "pulsaros-vpn/usr/share/icons/hicolor/scalable/apps/pulsar-vpn.svg"
t = q.read_text(); mm = re.search(r'  <!-- Lucide Wi-Fi Icon -->.*?</g>\n', t, re.S)
q.write_text(t[:mm.start()] + '  <!-- Ionicons Wi-Fi (MIT), white -->\n  <g transform="translate(24, 24) scale(3.333)">\n'
             f'    <path fill="#FFFFFF" fill-rule="evenodd" d="{glyph24("wifi")}"/>\n  </g>\n' + t[mm.end():])
print("app icons updated")
