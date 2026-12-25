#!/usr/bin/env python3
"""Generates src/widgets/lucide_icons_data.inc (the glyphs behind uikit::Icon) from Lucide icons (ISC licence).

Lucide icons are strokes (2px, round caps/joins on a 24x24 grid). uikit rasterises FILLED outlines, so each icon's
stroke is converted to a polygon outline (shapely buffer = round caps/joins) and written as absolute M/L/Z paths.

The source SVGs are vendored in third_party/lucide/icons (pinned release, see third_party/lucide/VERSION), so
regenerating needs no network:

    python3 -m venv /tmp/v && /tmp/v/bin/pip install shapely svgelements
    /tmp/v/bin/python tools/gen_lucide_icons.py            # rewrite src/widgets/lucide_icons_data.inc
    /tmp/v/bin/python tools/gen_lucide_icons.py --check    # fail if the committed file is stale
    /tmp/v/bin/python tools/gen_lucide_icons.py --fetch    # (maintainers) re-download the pinned lucide-static release
                                                           # and refresh third_party/lucide/icons + LICENSE

Every uikit::Icon enumerator (except None) maps to one Lucide icon in MAP below (the enumerator names are API and
stay stable; only the artwork behind them is Lucide). Commit the generated file, builds need no Python or network.
"""
import io, re, sys, pathlib, shutil, tarfile, urllib.request
from svgelements import SVG, Path, Shape, Move, Close
from shapely.geometry import LineString, Polygon, MultiPolygon
from shapely.ops import unary_union
from shapely.geometry.polygon import orient
from shapely import affinity

ROOT = pathlib.Path(__file__).resolve().parent.parent
LUCIDE_DIR = ROOT / 'third_party' / 'lucide'
OUT = ROOT / 'src' / 'widgets' / 'lucide_icons_data.inc'
LUCIDE_VERSION = '1.96.0'  # lucide-static release the artwork is taken from (also in third_party/lucide/VERSION)
LUCIDE_TARBALL = f'https://registry.npmjs.org/lucide-static/-/lucide-static-{LUCIDE_VERSION}.tgz'

# uikit::Icon enumerator -> (lucide icon name, fill?)  fill=True: the closed shapes are also filled (play/pause...)
MAP = {
 'Checkmark':'check','Xmark':'x','Plus':'plus','Minus':'minus','Ellipsis':'ellipsis',
 'ChevronLeft':'chevron-left','ChevronRight':'chevron-right','ChevronUp':'chevron-up','ChevronDown':'chevron-down',
 'ChevronUpDown':'chevrons-up-down',
 'ArrowLeft':'arrow-left','ArrowRight':'arrow-right','ArrowUp':'arrow-up','ArrowDown':'arrow-down',
 'Magnifier':'search','Gear':'settings','Sidebar':'panel-left','Info':'info','Bell':'bell',
 'Person':'user','PersonCircle':'circle-user','Wifi':'wifi','Bluetooth':'bluetooth','Globe':'globe',
 'Moon':'moon','Sun':'sun','Lock':'lock','Paintbrush':'paintbrush','Display':'monitor','Battery':'battery-full',
 'Speaker':'volume-2','Heart':'heart','Star':'star','Folder':'folder','Document':'file','Trash':'trash-2',
 'Share':'share','House':'house','Clock':'clock','Hand':'hand','Keyboard':'keyboard',
 'Photo':'image','Square':'square','Circle':'circle','Grid':'layout-grid','List':'list','Bolt':'zap',
 'Cloud':'cloud','Envelope':'mail','Calendar':'calendar','Pencil':'pencil','HeartFill':('heart',True),
 'Import':'download','ZoomIn':'zoom-in','ZoomOut':'zoom-out',
 'Play':('play',True),'Pause':('pause',True),'SkipBack':('skip-back',True),'SkipForward':('skip-forward',True),
 'Backward':('rewind',True),'Forward':('fast-forward',True),'Expand':'maximize-2',
 'Contract':'minimize-2','SpeakerSlash':'volume-x','Film':'film','Repeat':'repeat',
 'ArrowDownCircle':'circle-arrow-down','MusicNote':'music','HardDrive':'hard-drive','Eject':('eject',True),
 'Columns':'columns-3','Tag':'tag','DocOnDoc':'copy','FolderPlus':'folder-plus',
 'ArrowUpRight':'arrow-up-right','Terminal':'terminal','Mouse':'mouse','Accessibility':'accessibility',
 'Network':'network','Windows':'app-window','Hourglass':'hourglass','Shield':'shield','Printer':'printer',
 'Sparkles':'sparkles','Captions':'captions','Library':'library','Shuffle':'shuffle',
 'RepeatOne':'repeat-1','Album':'layers','UsbDrive':'usb',
 'GearFill':'settings','BellBadgeFill':'bell-dot','SpeakerWave3Fill':'volume-2',
 'AppearanceHalf':'contrast','Dock':'panel-bottom','SunFill':'sun','HandFill':'hand',
 'KeyboardFill':'keyboard','MouseFill':'mouse','PrinterFill':'printer','People':'users',
 'ClockFill':'clock','GridFill':'layout-grid','Power':'power','PersonCircleFill':'circle-user',
 'Multiply':'x','Divide':'divide','Equal':'equal','PlusMinus':'diff','DeleteLeft':'delete','Function':'square-function',
}

def subpaths(svgfile):
    svg = SVG.parse(str(svgfile), reify=True)
    out = []
    for el in svg.elements():
        if isinstance(el, Shape):
            p = Path(el)
            p.reify()
            for sp in p.as_subpaths():
                sp = Path(sp)
                pts = []
                for seg in sp:
                    if isinstance(seg, Move):
                        pts.append((seg.end.x, seg.end.y)); continue
                    if isinstance(seg, Close):
                        pts.append((seg.end.x, seg.end.y)); continue
                    n = 1 if seg.__class__.__name__ == 'Line' else 24
                    for i in range(1, n + 1):
                        q = seg.point(i / n)
                        pts.append((q.x, q.y))
                if len(pts) >= 2:
                    closed = sp.first_point is not None and pts[0] == pts[-1] or any(isinstance(s, Close) for s in sp)
                    out.append((pts, closed))
    return out

def glyph(svgfile, fill):
    geoms = []
    for pts, closed in subpaths(svgfile):
        ls = LineString(pts)
        geoms.append(ls.buffer(1.0, quad_segs=6, cap_style='round', join_style='round'))
        if fill and closed and len(pts) >= 4:
            poly = Polygon(pts)
            if poly.is_valid and poly.area > 0.5:
                geoms.append(poly)
    g = unary_union(geoms).simplify(0.015)
    return g

def fmt(v): return ('%.3f' % v).rstrip('0').rstrip('.') or '0'

def to_path(g):
    minx, miny, maxx, maxy = g.bounds
    g = affinity.translate(g, -minx, -miny)
    polys = list(g.geoms) if isinstance(g, MultiPolygon) else [g]
    d = []
    for p in polys:
        p = orient(p, 1.0)  # exterior CCW, holes CW: non-zero winding leaves holes empty
        for ring in [p.exterior] + list(p.interiors):
            c = list(ring.coords)[:-1]
            d.append('M' + ' L'.join('%s %s' % (fmt(x), fmt(y)) for x, y in c) + ' Z')
    return maxx - minx, maxy - miny, ' '.join(d)

def render():
    lines = ['// Generated by tools/gen_lucide_icons.py from Lucide %s (ISC licence, see third_party/lucide) - do not edit.' % LUCIDE_VERSION,
             '// {Icon, viewBox width, height, path (absolute M L Z)}']
    missing = []
    for icon, v in MAP.items():
        name, fill = (v, False) if isinstance(v, str) else v
        f = LUCIDE_DIR / 'icons' / f'{name}.svg'
        if not f.exists():
            missing.append((icon, name)); continue
        w, h, d = to_path(glyph(f, fill))
        lines.append('{Icon::%s, %s, %s, "%s"},' % (icon, fmt(w), fmt(h), d))
    if missing:
        sys.exit('missing Lucide icons (run with --fetch): %s' % missing)
    return '\n'.join(lines) + '\n'

def fetch():
    print('downloading', LUCIDE_TARBALL)
    data = urllib.request.urlopen(LUCIDE_TARBALL, timeout=60).read()
    names = {(v if isinstance(v, str) else v[0]) for v in MAP.values()}
    dest = LUCIDE_DIR / 'icons'
    if dest.exists(): shutil.rmtree(dest)
    dest.mkdir(parents=True)
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as tf:
        for m in tf.getmembers():
            p = pathlib.PurePosixPath(m.name)
            if m.isfile() and len(p.parts) == 3 and p.parts[1] == 'icons' and p.suffix == '.svg' and p.stem in names:
                (dest / p.name).write_bytes(tf.extractfile(m).read())
            elif m.isfile() and m.name == 'package/LICENSE':
                (LUCIDE_DIR / 'LICENSE').write_bytes(tf.extractfile(m).read())
    (LUCIDE_DIR / 'VERSION').write_text('lucide-static %s\nhttps://lucide.dev (ISC)\n' % LUCIDE_VERSION)
    print(len(list(dest.glob('*.svg'))), 'icons vendored in', dest)

def main():
    if '--fetch' in sys.argv:
        fetch()
    text = render()
    if '--check' in sys.argv:
        if not OUT.exists() or OUT.read_text() != text:
            sys.exit('%s is stale: run tools/gen_lucide_icons.py' % OUT)
        print('up to date'); return
    OUT.write_text(text)
    print(len(MAP), 'icons written,', OUT.stat().st_size, 'bytes ->', OUT)

if __name__ == '__main__':
    main()
