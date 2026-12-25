"""Ionicons (MIT) SVG -> filled outline geometry (shapely), shared by the icon generators.

Ionicons are 512x512 SVGs: "-outline" icons are 32px round strokes, the base names are filled shapes. uikit and the
GTK symbolic theme both need FILLED outlines (uikit rasterises polygons, GTK only recolours fills), so every stroke is
converted to a polygon (shapely buffer) and every fill keeps its holes. Output units are a 24x24 grid (512 / 21.333).
"""
import io, math, re
from svgelements import SVG, Path, Shape, Move, Close
from shapely.geometry import LineString, Polygon, MultiPolygon, box
from shapely.ops import unary_union
from shapely import affinity

K = 24.0 / 512.0          # Ionicons grid -> 24 grid
STROKE_DEFAULT = 32.0     # Ionicons stroke width (px of the 512 grid)


def _signed_area(pts):
    return 0.5 * sum(pts[i][0] * pts[(i + 1) % len(pts)][1] - pts[(i + 1) % len(pts)][0] * pts[i][1] for i in range(len(pts)))


def _subpaths(el):
    p = Path(el)
    p.reify()
    out = []
    for sp in p.as_subpaths():
        sp = Path(sp)
        pts = []
        closed = any(isinstance(s, Close) for s in sp)
        for seg in sp:
            if isinstance(seg, Move):
                pts.append((seg.end.x, seg.end.y)); continue
            if isinstance(seg, Close):
                if pts and pts[0] != pts[-1]: pts.append(pts[0])
                continue
            if seg.__class__.__name__ == 'Line':
                pts.append((seg.end.x, seg.end.y)); continue
            # cheap length estimate (svgelements' exact arc length integrates numerically and is very slow)
            ctrl = [seg.point(t / 4.0) for t in range(5)]
            ln = sum(abs(ctrl[i + 1] - ctrl[i]) for i in range(4))
            n = max(3, min(48, int(math.ceil(ln / 6.0))))
            for i in range(1, n + 1):
                q = seg.point(i / n)
                pts.append((q.x, q.y))
        if len(pts) >= 2:
            out.append(([(x * K, y * K) for x, y in pts], closed or pts[0] == pts[-1]))
    return out


def _fill_geom(subs):
    """Non-zero-like fill: polygons whose winding is opposite to the polygon that contains them are holes."""
    polys = []
    for pts, closed in subs:
        if len(pts) < 3: continue
        pg = Polygon(pts)
        if not pg.is_valid: pg = pg.buffer(0)
        if pg.is_empty or pg.area < 1e-6: continue
        polys.append((pg.area, 1 if _signed_area(pts) > 0 else -1, pg))
    polys.sort(key=lambda t: -t[0])
    res = None
    kept = []
    for area, sign, pg in polys:
        container = None
        rp = pg.representative_point()
        for a2, s2, p2 in reversed(kept):
            if p2.contains(rp):
                container = (s2, p2); break
        if container is not None and container[0] != sign:
            res = res.difference(pg) if res is not None else res
        else:
            res = pg if res is None else res.union(pg)
        kept.append((area, sign, pg))
    return res


def _stroke_geom(subs, width, cap, join):
    parts = []
    for pts, closed in subs:
        if len(pts) < 2: continue
        if len(pts) == 2 and pts[0] == pts[1]:
            from shapely.geometry import Point
            parts.append(Point(pts[0]).buffer(width / 2, quad_segs=8)); continue
        parts.append(LineString(pts).buffer(width / 2, quad_segs=8, cap_style=cap, join_style=join, mitre_limit=10))
    return unary_union(parts) if parts else None


def svg_geometry(svg_text, fill_closed=False):
    """Return the union of all strokes/fills of one SVG as a shapely geometry in the 24 grid.
    fill_closed: also fill the interior of closed stroked shapes (used for solid media icons)."""
    svg_text = svg_text.replace('currentColor', '#000000')
    svg = SVG.parse(io.StringIO(svg_text), reify=True)
    geoms = []
    for el in svg.elements():
        if not isinstance(el, Shape): continue
        subs = _subpaths(el)
        if not subs: continue
        vals = getattr(el, 'values', {}) or {}
        has_stroke = el.stroke is not None and el.stroke.value is not None
        has_fill = el.fill is not None and el.fill.value is not None
        if has_stroke:
            width = float(el.stroke_width or STROKE_DEFAULT) * K
            cap = {'round': 'round', 'square': 'square'}.get(str(vals.get('stroke-linecap', '')), 'flat')
            join = 'round' if str(vals.get('stroke-linejoin', '')) == 'round' else 'mitre'
            g = _stroke_geom(subs, width, cap, join)
            if g is not None: geoms.append(g)
            if fill_closed and not has_fill:
                f = _fill_geom([s for s in subs if s[1]])
                if f is not None: geoms.append(f)
        if has_fill:
            f = _fill_geom(subs)
            if f is not None: geoms.append(f)
    return unary_union(geoms) if geoms else None


def custom_geometry(adds, cuts=(), fill=False):
    """Compose an icon from SVG element strings in the 512 grid (Ionicons style: 32px round stroke).
    `adds` are drawn, `cuts` are subtracted; fill=True also fills the closed shapes of the added strokes."""
    def wrap(elems):
        return '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512">%s</svg>' % ''.join(elems)
    g = svg_geometry(wrap(adds), fill_closed=fill)
    if cuts:
        c = svg_geometry(wrap(cuts))
        if c is not None: g = g.difference(c)
    return g


def stroke(d, w=32):
    return ('<path d="%s" fill="none" stroke="#000" stroke-linecap="round" stroke-linejoin="round" stroke-width="%s"/>' % (d, w))


def solid(d):
    return '<path d="%s" fill="#000"/>' % d


def rrect(x, y, w, h, r):
    return ('M%g %g H%g A%g %g 0 0 1 %g %g V%g A%g %g 0 0 1 %g %g H%g A%g %g 0 0 1 %g %g V%g A%g %g 0 0 1 %g %g Z'
            % (x + r, y, x + w - r, r, r, x + w, y + r, y + h - r, r, r, x + w - r, y + h, x + r, r, r, x, y + h - r, y + r, r, r, x + r, y))


def dot(x, y):
    return stroke('M%g %gh0.1' % (x, y))


def to_glyph(g, tol=0.015):
    """Normalise to origin; return (w, h, svg path data 'M L Z' absolute) with 3 decimals."""
    g = g.simplify(tol)
    minx, miny, maxx, maxy = g.bounds
    g = affinity.translate(g, -minx, -miny)
    polys = list(g.geoms) if isinstance(g, MultiPolygon) else [g]
    from shapely.geometry.polygon import orient
    d = []
    for p in polys:
        if p.is_empty or p.geom_type != 'Polygon': continue
        p = orient(p, 1.0)
        for ring in [p.exterior] + list(p.interiors):
            c = list(ring.coords)[:-1]
            if len(c) < 3: continue
            d.append('M' + ' L'.join('%s %s' % (fmt(x), fmt(y)) for x, y in c) + ' Z')
    return maxx - minx, maxy - miny, ' '.join(d)


def fmt(v):
    return ('%.3f' % v).rstrip('0').rstrip('.') or '0'


def fetch_svgs(names, dest, version='8.1.1'):
    """Vendor the given Ionicons (npm release `version`) into dest/svg and write LICENSE + VERSION (maintainers; needs network)."""
    import io, pathlib, shutil, tarfile, urllib.request
    dest = pathlib.Path(dest)
    url = f'https://registry.npmjs.org/ionicons/-/ionicons-{version}.tgz'
    data = urllib.request.urlopen(url, timeout=120).read()
    svg = dest / 'svg'
    if svg.exists(): shutil.rmtree(svg)
    svg.mkdir(parents=True)
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as tf:
        for m in tf.getmembers():
            p = pathlib.PurePosixPath(m.name)
            if m.isfile() and len(p.parts) == 4 and p.parts[1:3] == ('dist', 'svg') and p.stem in names and p.suffix == '.svg':
                (svg / p.name).write_bytes(tf.extractfile(m).read())
            elif m.isfile() and m.name == 'package/LICENSE':
                (dest / 'LICENSE').write_bytes(tf.extractfile(m).read())
    (dest / 'VERSION').write_text(f'ionicons {version} (npm)\nhttps://ionic.io/ionicons (MIT)\n')
    return len(list(svg.glob('*.svg')))
