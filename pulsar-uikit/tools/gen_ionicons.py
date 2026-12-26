#!/usr/bin/env python3
"""Generates src/widgets/ionicons_data.inc (the glyphs behind uikit::Icon) from Ionicons (MIT licence).

Ionicons are 512x512 SVGs: "-outline" icons are 32px round strokes, the plain names are filled shapes. uikit rasterises
FILLED outlines, so every stroke is converted to a polygon outline (shapely buffer, see tools/ionicons_geom.py) and
written as absolute M/L/Z paths on a 24x24 grid. Outline is the default; the *Fill enumerators use the filled variant.
Symbols Ionicons does not have (sidebar, keyboard, eject, zoom...) are composed in CUSTOM from the same 32px round-stroke
primitives, so they share the weight of the set.

The source SVGs are vendored in third_party/ionicons/svg (pinned release, see third_party/ionicons/VERSION), so
regenerating needs no network:

    python3 -m venv /tmp/v && /tmp/v/bin/pip install shapely svgelements
    /tmp/v/bin/python tools/gen_ionicons.py            # rewrite src/widgets/ionicons_data.inc
    /tmp/v/bin/python tools/gen_ionicons.py --check    # fail if the committed file is stale
    /tmp/v/bin/python tools/gen_ionicons.py --fetch    # (maintainers) re-download the pinned ionicons release
                                                       # and refresh third_party/ionicons/svg + LICENSE

Every uikit::Icon enumerator (except None) maps to one Ionicons icon (MAP) or a composition (CUSTOM). The enumerator
names are API and stay stable. Commit the generated file, builds need no Python or network.
"""
import io, sys, pathlib, shutil, tarfile, urllib.request
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from ionicons_geom import svg_geometry, custom_geometry, to_glyph, stroke, solid, rrect, dot, fmt
from shapely import affinity

ROOT = pathlib.Path(__file__).resolve().parent.parent
ION_DIR = ROOT / 'third_party' / 'ionicons'
OUT = ROOT / 'src' / 'widgets' / 'ionicons_data.inc'
ION_VERSION = '8.1.1'  # ionicons npm release the artwork is taken from (also in third_party/ionicons/VERSION)
ION_TARBALL = f'https://registry.npmjs.org/ionicons/-/ionicons-{ION_VERSION}.tgz'

# uikit::Icon enumerator -> ionicons file name (without .svg) | (name, fill_closed) | (name, fill_closed, rotate_degrees)
MAP = {
 'Checkmark':'checkmark-outline','Xmark':'close-outline','Plus':'add-outline','Minus':'remove-outline',
 'Ellipsis':'ellipsis-horizontal',
 'ChevronLeft':'chevron-back-outline','ChevronRight':'chevron-forward-outline','ChevronUp':'chevron-up-outline',
 'ChevronDown':'chevron-down-outline','ChevronUpDown':'chevron-expand-outline',
 'ArrowLeft':'arrow-back-outline','ArrowRight':'arrow-forward-outline','ArrowUp':'arrow-up-outline','ArrowDown':'arrow-down-outline',
 'Magnifier':'search-outline','Gear':'settings-outline','Info':'information-circle-outline','Bell':'notifications-outline',
 'Person':'person-outline','PersonCircle':'person-circle-outline','Wifi':'wifi-outline','Bluetooth':'bluetooth-outline',
 'Globe':'globe-outline','Moon':'moon-outline','Sun':'sunny-outline','Lock':'lock-closed-outline','Paintbrush':'brush-outline',
 'Display':'desktop-outline','Battery':'battery-full-outline','Speaker':'volume-high-outline','Heart':'heart-outline',
 'Star':'star-outline','Folder':'folder-outline','Document':'document-outline','Trash':'trash-outline','Share':'share-outline',
 'House':'home-outline','Clock':'time-outline','Hand':'hand-left-outline','Photo':'image-outline','Square':'square-outline',
 'Circle':'ellipse-outline','Grid':'grid-outline','List':'list-outline','Bolt':'flash-outline','Cloud':'cloud-outline',
 'Envelope':'mail-outline','Calendar':'calendar-outline','Pencil':'pencil-outline','HeartFill':'heart',
 'Import':'download-outline',
 'Play':'play','Pause':'pause','SkipBack':'play-skip-back','SkipForward':'play-skip-forward','Backward':'play-back','Forward':'play-forward',
 'Expand':'expand-outline','Contract':'contract-outline','SpeakerSlash':'volume-mute-outline','Film':'film-outline','Repeat':'repeat-outline',
 'ArrowDownCircle':'arrow-down-circle-outline','MusicNote':'musical-note-outline','HardDrive':'server-outline',
 'Tag':'pricetag-outline','DocOnDoc':'copy-outline', 'Terminal':'terminal-outline','Accessibility':'accessibility-outline','Network':'earth-outline','Windows':'browsers-outline',
 'Hourglass':'hourglass-outline','Shield':'shield-outline','Printer':'print-outline','Sparkles':'sparkles-outline',
 'Library':'library-outline','Shuffle':'shuffle-outline','Album':'albums-outline','Gallery':'albums-outline',
 'Multiply':'close-outline','DeleteLeft':'backspace-outline',
 # selected / active variants: the filled Ionicons
 'GearFill':'settings','BellBadgeFill':'notifications','SpeakerWave3Fill':'volume-high','AppearanceHalf':'contrast-outline',
 'SunFill':'sunny','HandFill':'hand-left','PrinterFill':'print','People':'people-outline','ClockFill':'time',
 'GridFill':'grid','Power':'power-outline','PersonCircleFill':'person-circle',
}

def _r(x, y, w, h, r=48): return stroke(rrect(x, y, w, h, r))
def _l(x1, y1, x2, y2): return stroke('M%g %gL%g %g' % (x1, y1, x2, y2))

# Compositions for symbols Ionicons has no drawing for (same 32px round-stroke primitives, 512 grid).
# name -> dict(adds=[svg...], cuts=[svg...], fill=bool) ; 'base': ionicons name drawn first, extras added on top.
CUSTOM = {
 'ArrowUpRight': dict(adds=[_l(144, 368, 368, 144), stroke('M192 144 H368 V320')]),
 'Sidebar':   dict(adds=[_r(48, 96, 416, 320), _l(192, 96, 192, 416)]),
 'Dock':      dict(adds=[_r(48, 96, 416, 320), _l(160, 352, 352, 352)]),
 'Keyboard':  dict(adds=[_r(32, 128, 448, 256), dot(128, 208), dot(192, 208), dot(256, 208), dot(320, 208), dot(384, 208),
                         dot(152, 272), dot(216, 272), dot(280, 272), dot(344, 272), _l(168, 328, 344, 328)]),
 'KeyboardFill': dict(adds=[solid(rrect(24, 120, 464, 272, 56))], cuts=[dot(128, 208), dot(192, 208), dot(256, 208), dot(320, 208), dot(384, 208),
                         dot(152, 272), dot(216, 272), dot(280, 272), dot(344, 272), _l(168, 328, 344, 328)]),
 'Mouse':     dict(adds=[_r(144, 48, 224, 416, 112), _l(256, 128, 256, 192)]),
 'MouseFill': dict(adds=[solid(rrect(136, 40, 240, 432, 120))], cuts=[_l(256, 112, 256, 200)]),
 'Eject':     dict(adds=[stroke('M256 112 L416 312 H96 Z'), _l(96, 392, 416, 392)], fill=True),
 'Columns':   dict(adds=[_r(32, 80, 448, 352, 40), _l(181, 80, 181, 432), _l(331, 80, 331, 432)]),
 'Captions':  dict(adds=[_r(32, 112, 448, 288, 48), _l(112, 232, 224, 232), _l(272, 232, 400, 232), _l(112, 312, 160, 312), _l(208, 312, 400, 312)]),
 'UsbDrive':  dict(adds=[_r(160, 192, 192, 272, 32), _r(192, 48, 128, 112, 16), dot(232, 104), dot(280, 104)]),
 'Divide':    dict(adds=[_l(80, 256, 432, 256), dot(256, 128), dot(256, 384)]),
 'Equal':     dict(adds=[_l(96, 192, 416, 192), _l(96, 320, 416, 320)]),
 'PlusMinus': dict(adds=[_l(256, 64, 256, 256), _l(160, 160, 352, 160), _l(160, 400, 352, 400)]),
 'Function':  dict(adds=[stroke('M352 80 C272 64 248 120 240 176 L208 376 C196 448 160 464 96 448'), _l(144, 216, 336, 216)]),
 'FolderPlus': dict(base='folder-outline', adds=[_l(256, 264, 256, 360), _l(208, 312, 304, 312)]),
 'ZoomIn':    dict(base='search-outline', adds=[_l(221, 157, 221, 285), _l(157, 221, 285, 221)]),
 'ZoomOut':   dict(base='search-outline', adds=[_l(157, 221, 285, 221)]),
 'RepeatOne': dict(base='repeat-outline', adds=[_l(256, 208, 256, 304), _l(224, 232, 256, 208)]),
}

def _read(name):
    f = ION_DIR / 'svg' / f'{name}.svg'
    if not f.exists(): return None
    return f.read_text()

# Icons that also get a FILLED glyph (the selected/active state of a sidebar item, a tab or a switch): the plain
# (non "-outline") Ionicons sibling, when it exists. Navigation arrows, chevrons and marks stay outline-only.
FILLABLE = {'Folder','Document','Photo','Trash','House','Heart','Star','Person','PersonCircle','Bell','Cloud','Envelope',
            'Calendar','Clock','Lock','Display','Globe','Moon','Sun','Gear','Tag','DocOnDoc','Film','MusicNote','Library',
            'Album','Gallery','People','Shield','Printer','Terminal','Hand','Grid','Speaker','Battery','Bluetooth','Share','Import',
            'Paintbrush','Bolt','Info','HardDrive','Network','Windows','Hourglass','Sparkles','ArrowDownCircle','Accessibility'}

def filled_for(icon):
    v = MAP.get(icon)
    if icon not in FILLABLE or not isinstance(v, str) or not v.endswith('-outline'): return None
    txt = _read(v[:-len('-outline')])
    if txt is None: return None
    return to_glyph(svg_geometry(txt))

def glyph_for(icon):
    if icon in CUSTOM:
        c = CUSTOM[icon]
        if 'base' in c:
            base = svg_geometry(_read(c['base']))
            extra = custom_geometry(c['adds'])
            return to_glyph(base.union(extra))
        return to_glyph(custom_geometry(c['adds'], c.get('cuts', ()), c.get('fill', False)))
    v = MAP[icon]
    name, fill, rot = (v, False, 0) if isinstance(v, str) else (v + (0,) * (3 - len(v)))
    txt = _read(name)
    if txt is None: return None
    g = svg_geometry(txt, fill_closed=fill)
    if rot: g = affinity.rotate(g, rot, origin='center')
    return to_glyph(g)

def render():
    lines = ['// Generated by tools/gen_ionicons.py from Ionicons %s (MIT licence, see third_party/ionicons) - do not edit.' % ION_VERSION,
             '// {Icon, outline width, height, outline path, filled width, height, filled path ("" = none)} (absolute M L Z)']
    missing = []
    for icon in list(MAP) + list(CUSTOM):
        r = glyph_for(icon)
        if r is None: missing.append(icon); continue
        w, h, d = r
        f = filled_for(icon)
        fs = ', %s, %s, "%s"' % (fmt(f[0]), fmt(f[1]), f[2]) if f else ', 0, 0, ""'
        lines.append('{Icon::%s, %s, %s, "%s"%s},' % (icon, fmt(w), fmt(h), d, fs))
    if missing:
        sys.exit('missing Ionicons (run with --fetch): %s' % missing)
    return '\n'.join(lines) + '\n'

def needed():
    out = set()
    for k, v in MAP.items():
        out.add(v if isinstance(v, str) else v[0])
        if k in FILLABLE and isinstance(v, str) and v.endswith('-outline'): out.add(v[:-len('-outline')])
    for c in CUSTOM.values():
        if 'base' in c: out.add(c['base'])
    return out

def fetch():
    print('downloading', ION_TARBALL)
    data = urllib.request.urlopen(ION_TARBALL, timeout=120).read()
    names = needed()
    dest = ION_DIR / 'svg'
    if dest.exists(): shutil.rmtree(dest)
    dest.mkdir(parents=True)
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as tf:
        for m in tf.getmembers():
            p = pathlib.PurePosixPath(m.name)
            if m.isfile() and len(p.parts) == 4 and p.parts[1:3] == ('dist', 'svg') and p.stem in names and p.suffix == '.svg':
                (dest / p.name).write_bytes(tf.extractfile(m).read())
            elif m.isfile() and m.name == 'package/LICENSE':
                (ION_DIR / 'LICENSE').write_bytes(tf.extractfile(m).read())
    (ION_DIR / 'VERSION').write_text('ionicons %s (npm)\nhttps://ionic.io/ionicons (MIT)\n' % ION_VERSION)
    print(len(list(dest.glob('*.svg'))), 'icons vendored in', dest)

def main():
    if '--fetch' in sys.argv: fetch()
    text = render()
    if '--check' in sys.argv:
        if not OUT.exists() or OUT.read_text() != text:
            sys.exit('%s is stale: run tools/gen_ionicons.py' % OUT)
        print('up to date'); return
    OUT.write_text(text)
    print(len(MAP) + len(CUSTOM), 'icons written,', OUT.stat().st_size, 'bytes ->', OUT)

if __name__ == '__main__':
    main()
