#!/usr/bin/env python3
"""Regenerates the symbolic icons shipped inside the GNOME Shell extensions (menu bar, Control Center, Notification
Center) from Ionicons (MIT). They used to be glyphs extracted from Apple's SF font; the drawings are now Ionicons
(vendored in third_party/ionicons) or compositions of the same 32 px round strokes (battery levels, Wi-Fi levels, slashes).

    /tmp/v/bin/python tools/regen_extension_icons.py [PKG-root]        # rewrite the 44 SVGs in place

Each file keeps its name and its SVG conventions (CC / NC: 24x24 canvas, fill #bebebe; menu bar: viewBox = glyph, currentColor).
"""
import pathlib, sys
ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parent / "pulsar-uikit" / "tools"))
from ionicons_geom import svg_geometry, custom_geometry, to_glyph, stroke, solid, rrect  # noqa: E402
from shapely.geometry import LineString  # noqa: E402
from shapely import affinity  # noqa: E402

PKG = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT.parent
ION = ROOT / "third_party" / "ionicons" / "svg"

def read(n): return (ION / f"{n}.svg").read_text()
def ion(n): return svg_geometry(read(n))

WIFI = ["M318.586 363.5 256 424l-62.586-60.5S212 336 256 336s62.586 27.5 62.586 27.5",
        "M407.31 278 372 312s-41-46-116-46-116 46-116 46l-35.31-34S142.5 214 256 214s151.31 64 151.31 64",
        "m496 192-36.69 35.5S386.5 141 256 141 52.69 227.5 52.69 227.5L16 192S88 88 256 88s240 104 240 104"]
def wifi(level): return custom_geometry([stroke(d) for d in WIFI[:level]])
def slash(g):
    s = LineString([(3.2, 3.2), (20.8, 20.8)])
    return g.difference(s.buffer(1.9)).union(s.buffer(0.75, cap_style="round"))
def battery(pct):
    adds = [stroke(rrect(32, 144, 400, 224, 45.7)), stroke("M480 218.67v74.66")]
    if pct > 0: adds.append(solid(rrect(70, 183, 32 + 308.6 * pct / 100.0, 146, 14)))
    return custom_geometry(adds)

SF = {  # speaker, sun etc.: Ionicons drawings
 "speaker-high": ion("volume-high"), "speaker-wave3": ion("volume-high"), "speaker-low": ion("volume-low"),
 "speaker-wave1": ion("volume-low"), "speaker-wave2": ion("volume-medium"), "speaker-body": ion("volume-off"),
}
CC = {
 "airplay": ion("tv-outline"), "forward": ion("play-forward"), "mirror": ion("copy-outline"), "moon": ion("moon"),
 "pause": ion("pause"), "play": ion("play"), "rewind": ion("play-back"), "screenshot": ion("scan-outline"),
 "stage": ion("browsers-outline"), "sun-dome": ion("partly-sunny-outline"), "sun-horizon": ion("sunny-outline"),
 "sun-line": ion("sunny-outline"), "sun-max": ion("sunny"), "sun-min": ion("sunny-outline"), "sun-rays": ion("sunny"),
 "wifi-1": wifi(1), "wifi-2": wifi(2), "wifi-3": wifi(3), "wifi": wifi(3), **SF,
}
NC = {"forward": ion("play-forward"), "rewind": ion("play-back")}
MENU = {
 "audio-volume-high": ion("volume-high"), "audio-volume-medium": ion("volume-medium"), "audio-volume-low": ion("volume-low"),
 "audio-volume-muted": ion("volume-mute"),
 "battery-level-0": battery(0), "battery-level-25": battery(25), "battery-level-50": battery(50),
 "battery-level-75": battery(75), "battery-level-100": battery(100),
 "control-center": ion("options-outline"),
 "network-wireless-disabled": slash(wifi(3)), "network-wireless-no-route": slash(wifi(3)),
 "network-wireless-signal-none": slash(wifi(3)), "network-wireless-signal-weak": wifi(1),
 "network-wireless-signal-ok": wifi(2), "network-wireless-signal-good": wifi(3), "network-wireless-signal-excellent": wifi(3),
}

def canvas24(g):  # glyph fitted into 20x20 of a 24x24 canvas, centred
    minx, miny, maxx, maxy = g.bounds
    k = 20.0 / max(maxx - minx, maxy - miny)
    g = affinity.scale(affinity.translate(g, -minx, -miny), k, k, origin=(0, 0))
    g = affinity.translate(g, (24 - (maxx - minx) * k) / 2, (24 - (maxy - miny) * k) / 2)
    return '<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24"><path fill="#bebebe" fill-rule="nonzero" d="%s"/></svg>\n' % _abs(g.simplify(0.015))

def _abs(g):
    from shapely.geometry import MultiPolygon
    from shapely.geometry.polygon import orient
    from ionicons_geom import fmt
    polys = list(g.geoms) if isinstance(g, MultiPolygon) else [g]
    d = []
    for p in polys:
        if p.geom_type != "Polygon" or p.is_empty: continue
        p = orient(p, 1.0)
        for ring in [p.exterior] + list(p.interiors):
            c = list(ring.coords)[:-1]
            if len(c) >= 3: d.append("M" + " L".join("%s %s" % (fmt(x), fmt(y)) for x, y in c) + " Z")
    return " ".join(d)

def menubar(g):
    w, h, d = to_glyph(g)
    return ('<svg xmlns="http://www.w3.org/2000/svg" style="color:#f2f2f2" width="16" height="16" viewBox="0 0 %.3f %.3f">\n'
            '<path fill="currentColor" fill-rule="nonzero" d="%s"/>\n</svg>\n') % (w, h, d)

def main():
    out = 0
    for table, folder, fn in ((CC, "Pulsar-CC-27-Gnome/macos-control-centre-lg@pulsar.local/icons", canvas24),
                              (NC, "Pulsar-Notification-Center/macos-notification-center@pulsar.local/icons", canvas24),
                              (MENU, "pulsar-menu-bar/pulsar-menu-bar@inled.es/icons", menubar)):
        for name, g in table.items():
            f = PKG / folder / f"{name}-symbolic.svg"
            if not f.exists():
                print("missing", f); continue
            f.write_text(fn(g)); out += 1
    print(out, "icons written")

if __name__ == "__main__":
    main()
