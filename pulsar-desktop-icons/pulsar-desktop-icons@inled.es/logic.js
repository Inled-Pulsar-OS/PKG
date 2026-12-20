/**
 * Pure logic for Pulsar Desktop Icons.
 *
 * NO imports from gi:// or resource:// in this file on purpose: it is unit
 * tested with `node --test` (see ../tests/). Everything that touches GNOME
 * Shell lives in extension.js.
 */

/* ------------------------------------------------------------------ */
/* Settings                                                            */
/* ------------------------------------------------------------------ */

export const SETTINGS_VERSION = 2;

export const DEFAULT_SETTINGS = Object.freeze({
    version: SETTINGS_VERSION,
    iconSize: 64,
    gridSpacing: 12,
    textSize: 12,
    snapToGrid: true,
    showTrash: true,
    showVolumes: true,
    sortBy: 'none',
});

export const LIMITS = Object.freeze({
    iconSize: [32, 128],
    gridSpacing: [0, 48],
    textSize: [9, 20],
});

export const SORT_KEYS = ['name', 'kind', 'modified', 'added', 'size'];

function clampNum(v, min, max, def) {
    const n = Number(v);
    if (!Number.isFinite(n)) return def;
    return Math.max(min, Math.min(max, Math.round(n)));
}

export function sanitizeSettings(raw) {
    const r = raw && typeof raw === 'object' ? raw : {};
    const d = DEFAULT_SETTINGS;
    return {
        version: SETTINGS_VERSION,
        iconSize: clampNum(r.iconSize, ...LIMITS.iconSize, d.iconSize),
        gridSpacing: clampNum(r.gridSpacing, ...LIMITS.gridSpacing, d.gridSpacing),
        textSize: clampNum(r.textSize, ...LIMITS.textSize, d.textSize),
        snapToGrid: typeof r.snapToGrid === 'boolean' ? r.snapToGrid : d.snapToGrid,
        showTrash: typeof r.showTrash === 'boolean' ? r.showTrash : d.showTrash,
        showVolumes: typeof r.showVolumes === 'boolean' ? r.showVolumes : d.showVolumes,
        sortBy: SORT_KEYS.includes(r.sortBy) ? r.sortBy : d.sortBy,
    };
}

/* ------------------------------------------------------------------ */
/* Geometry                                                            */
/* ------------------------------------------------------------------ */

/** Size of one grid cell for a given icon size and text size. */
export function cellSize(iconSize, textSize) {
    const lineH = Math.ceil(textSize * 1.3);
    return {
        w: Math.round(iconSize * 1.5 + 4),
        // icon box + gap + two label lines + pill padding
        h: Math.round(iconSize + 4 + 4 + lineH * 2 + 4 + 4),
    };
}

/**
 * geom: {areaX, areaY, areaW, areaH, cellW, cellH, spacing}
 * (coordinates are relative to the container, i.e. to the primary monitor).
 */
export function gridDims(g) {
    const pw = g.cellW + g.spacing;
    const ph = g.cellH + g.spacing;
    return {
        cols: Math.max(1, Math.floor((g.areaW + g.spacing) / pw)),
        rows: Math.max(1, Math.floor((g.areaH + g.spacing) / ph)),
        pw,
        ph,
    };
}

/** macOS default: column 0 is the right-most one, rows go downwards. */
export function cellPosition(g, col, row) {
    const {pw, ph} = gridDims(g);
    return {
        x: g.areaX + g.areaW - g.cellW - col * pw,
        y: g.areaY + row * ph,
    };
}

export function nearestCell(g, x, y) {
    const {cols, rows, pw, ph} = gridDims(g);
    const col = Math.round((g.areaX + g.areaW - g.cellW - x) / pw);
    const row = Math.round((y - g.areaY) / ph);
    return {
        col: Math.max(0, Math.min(cols - 1, col)),
        row: Math.max(0, Math.min(rows - 1, row)),
    };
}

const ck = (col, row) => `${col},${row}`;
export const cellKey = ck;

/** Closest free cell to (col,row); ties are broken column-major. */
export function findFreeCell(g, occupied, col, row) {
    const {cols, rows} = gridDims(g);
    let best = null;
    let bestD = Infinity;
    for (let c = 0; c < cols; c++) {
        for (let r = 0; r < rows; r++) {
            if (occupied.has(ck(c, r))) continue;
            const d = (c - col) ** 2 + (r - row) ** 2;
            if (d < bestD) {
                bestD = d;
                best = {col: c, row: r};
            }
        }
    }
    return best; // null when the grid is full
}

/**
 * Place `ids` one after another in column-major order starting at the
 * top-right cell, skipping occupied cells. When the grid is full the
 * remaining ids stack on the last cell.
 * Returns Map id -> {col,row}.
 */
export function placeSequential(g, ids, occupied = new Set()) {
    const {cols, rows} = gridDims(g);
    const out = new Map();
    const taken = new Set(occupied);
    let i = 0;
    for (const id of ids) {
        let cell = null;
        while (i < cols * rows) {
            const c = Math.floor(i / rows);
            const r = i % rows;
            i++;
            if (!taken.has(ck(c, r))) {
                cell = {col: c, row: r};
                break;
            }
        }
        if (!cell) cell = {col: cols - 1, row: rows - 1};
        taken.add(ck(cell.col, cell.row));
        out.set(id, cell);
    }
    return out;
}

/**
 * Snap freely-moved items to the grid. moves: [{id,x,y}] (top-left of the
 * actor). Items are processed left-to-right/top-to-bottom, each takes the
 * nearest free cell. Returns Map id -> {col,row}.
 */
export function snapMoves(g, moves, occupied = new Set()) {
    const taken = new Set(occupied);
    const out = new Map();
    const sorted = [...moves].sort((a, b) => (b.x - a.x) || (a.y - b.y));
    for (const m of sorted) {
        const n = nearestCell(g, m.x, m.y);
        const cell = findFreeCell(g, taken, n.col, n.row) || n;
        taken.add(ck(cell.col, cell.row));
        out.set(m.id, cell);
    }
    return out;
}

/** "Clean Up": snap every item to its nearest cell keeping relative order. */
export function cleanUp(g, entries) {
    return snapMoves(g, entries, new Set());
}

/** Clamp a free position so the whole item stays in the area. */
export function clampPosition(g, x, y) {
    return {
        x: Math.max(g.areaX, Math.min(g.areaX + g.areaW - g.cellW, x)),
        y: Math.max(g.areaY, Math.min(g.areaY + g.areaH - g.cellH, y)),
    };
}

/* --- persistence: positions are stored anchored to the right edge --- */

/** Stored form: [distance from the area's right edge to the item's right edge, y from area top]. */
export function toStored(g, x, y) {
    return [Math.round(g.areaX + g.areaW - (x + g.cellW)), Math.round(y - g.areaY)];
}

export function fromStored(g, stored) {
    return {
        x: g.areaX + g.areaW - g.cellW - stored[0],
        y: g.areaY + stored[1],
    };
}

/** Accept only {name: [number, number]} entries. */
export function sanitizePositions(raw) {
    const out = {};
    if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return out;
    for (const [k, v] of Object.entries(raw)) {
        if (Array.isArray(v) && v.length === 2 && Number.isFinite(v[0]) && Number.isFinite(v[1]))
            out[k] = [v[0], v[1]];
    }
    return out;
}

/* ------------------------------------------------------------------ */
/* Sorting                                                             */
/* ------------------------------------------------------------------ */

const collator = new Intl.Collator(undefined, {numeric: true, sensitivity: 'base'});
export const compareNames = (a, b) => collator.compare(a, b);

/**
 * entries: [{id, name, kind, modified, added, size}]. Returns new array.
 * Same conventions as Finder: dates and sizes are newest/largest first.
 */
export function sortEntries(entries, key) {
    const byName = (a, b) => compareNames(a.name, b.name) || (a.id < b.id ? -1 : a.id > b.id ? 1 : 0);
    const cmp = {
        name: byName,
        kind: (a, b) => compareNames(a.kind || '', b.kind || '') || byName(a, b),
        modified: (a, b) => ((b.modified || 0) - (a.modified || 0)) || byName(a, b),
        added: (a, b) => ((b.added || 0) - (a.added || 0)) || byName(a, b),
        size: (a, b) => ((b.size || 0) - (a.size || 0)) || byName(a, b),
    }[key] || byName;
    return [...entries].sort(cmp);
}

/* ------------------------------------------------------------------ */
/* Labels                                                              */
/* ------------------------------------------------------------------ */

function charUnits(ch) {
    const c = ch.codePointAt(0);
    if ((c >= 0x1100 && c <= 0x115f) || (c >= 0x2e80 && c <= 0xa4cf) ||
        (c >= 0xac00 && c <= 0xd7a3) || (c >= 0xf900 && c <= 0xfaff) ||
        (c >= 0xfe30 && c <= 0xfe6f) || (c >= 0xff00 && c <= 0xff60) ||
        (c >= 0xffe0 && c <= 0xffe6) || (c >= 0x1f300 && c <= 0x1faff))
        return 2;
    return 1;
}

const units = s => { let n = 0; for (const ch of s) n += charUnits(ch); return n; };

/** Keep the beginning and the end (extension!) of text, "…" in the middle. */
export function ellipsizeMiddle(text, maxUnits) {
    const chars = [...text];
    if (units(text) <= maxUnits) return text;
    if (maxUnits <= 1) return '…';
    const budget = maxUnits - 1;
    const tailBudget = Math.floor(budget / 2);
    const headBudget = budget - tailBudget;
    let head = '';
    let hu = 0;
    for (const ch of chars) {
        if (hu + charUnits(ch) > headBudget) break;
        head += ch;
        hu += charUnits(ch);
    }
    let tail = '';
    let tu = 0;
    for (let i = chars.length - 1; i >= 0; i--) {
        if (tu + charUnits(chars[i]) > tailBudget) break;
        tail = chars[i] + tail;
        tu += charUnits(chars[i]);
    }
    return head + '…' + tail;
}

/**
 * Wrap a file name into at most `maxLines` lines of `lineUnits` width.
 * Breaks at spaces/-/_/. when possible, otherwise hard-breaks; the last
 * line is ellipsized in the middle (macOS style). Returns a string with \n.
 */
export function wrapLabel(text, lineUnits, maxLines = 2) {
    const clean = String(text).replace(/\s+/g, ' ').trim();
    if (units(clean) <= lineUnits) return clean;
    const lines = [];
    let rest = clean;
    while (lines.length < maxLines - 1 && units(rest) > lineUnits) {
        // longest prefix that fits
        let cut = 0;
        let u = 0;
        const chars = [...rest];
        for (let i = 0; i < chars.length; i++) {
            u += charUnits(chars[i]);
            if (u > lineUnits) break;
            cut = i + 1;
        }
        // prefer a natural break inside the prefix
        let brk = -1;
        for (let i = cut - 1; i > 0; i--) {
            if (chars[i - 1] === ' ' || chars[i - 1] === '-' || chars[i - 1] === '_' || chars[i - 1] === '.') {
                brk = i;
                break;
            }
        }
        if (cut >= chars.length) brk = cut;
        const at = brk > Math.floor(cut / 3) ? brk : cut;
        lines.push(chars.slice(0, at).join('').trimEnd());
        rest = chars.slice(at).join('').trimStart();
    }
    lines.push(ellipsizeMiddle(rest, lineUnits));
    return lines.join('\n');
}

/* ------------------------------------------------------------------ */
/* Selection & keyboard                                                */
/* ------------------------------------------------------------------ */

export function rectFromPoints(x1, y1, x2, y2) {
    return {x: Math.min(x1, x2), y: Math.min(y1, y2), w: Math.abs(x2 - x1), h: Math.abs(y2 - y1)};
}

export function rectsIntersect(a, b) {
    return a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
}

/** Ids of the entries ({id,x,y,w,h}) touched by the rubber band. */
export function itemsInRect(entries, rect) {
    return entries.filter(e => rectsIntersect(rect, {x: e.x, y: e.y, w: e.w, h: e.h})).map(e => e.id);
}

/** Reading order of the desktop: right column first, top to bottom. */
export function visualOrder(entries) {
    return [...entries].sort((a, b) => (b.x - a.x) || (a.y - b.y));
}

/** Ids between anchor and target (inclusive) in visual order (Shift-click). */
export function rangeBetween(entries, anchorId, targetId) {
    const order = visualOrder(entries).map(e => e.id);
    const a = order.indexOf(anchorId);
    const b = order.indexOf(targetId);
    if (a < 0 || b < 0) return targetId ? [targetId] : [];
    return order.slice(Math.min(a, b), Math.max(a, b) + 1);
}

/**
 * Arrow-key navigation. dir: 'left'|'right'|'up'|'down'.
 * entries: [{id,x,y}]. Returns the id to select, or currentId if none.
 */
export function navigate(entries, currentId, dir) {
    if (!entries.length) return null;
    const cur = entries.find(e => e.id === currentId);
    if (!cur) return visualOrder(entries)[0].id;
    let best = null;
    let bestScore = Infinity;
    for (const e of entries) {
        if (e.id === cur.id) continue;
        const dx = e.x - cur.x;
        const dy = e.y - cur.y;
        let main;
        let cross;
        if (dir === 'left') { main = -dx; cross = Math.abs(dy); }
        else if (dir === 'right') { main = dx; cross = Math.abs(dy); }
        else if (dir === 'up') { main = -dy; cross = Math.abs(dx); }
        else { main = dy; cross = Math.abs(dx); }
        if (main <= 1) continue;
        const score = main + cross * 3;
        if (score < bestScore) { bestScore = score; best = e; }
    }
    return best ? best.id : cur.id;
}

/**
 * Type-to-select. items: [{id,name}] in visual order. Searches for the
 * first item whose name starts with `buffer` (case-insensitive); when the
 * buffer is a single repeated char it cycles. Returns id or null.
 */
export function findByPrefix(items, buffer, afterId = null) {
    if (!buffer) return null;
    const p = buffer.toLowerCase();
    const match = it => it.name.toLowerCase().startsWith(p);
    const repeated = [...p].every(c => c === p[0]);
    if (repeated && p.length > 1) {
        const single = p[0];
        const list = items.filter(it => it.name.toLowerCase().startsWith(single));
        if (!list.length) return null;
        const idx = list.findIndex(it => it.id === afterId);
        return list[(idx + 1) % list.length].id;
    }
    const hit = items.find(match);
    return hit ? hit.id : null;
}

/* ------------------------------------------------------------------ */
/* Files                                                               */
/* ------------------------------------------------------------------ */

/** "untitled folder", "untitled folder 2", ... (existing: Set of names). */
export function uniqueName(base, existing) {
    if (!existing.has(base)) return base;
    for (let n = 2; ; n++) {
        const cand = `${base} ${n}`;
        if (!existing.has(cand)) return cand;
    }
}

/** Name for a pasted duplicate: "a.txt" -> "a copy.txt" -> "a copy 2.txt". */
export function copyName(name, existing, copyWord = 'copy') {
    if (!existing.has(name)) return name;
    const stem = stemLength(name);
    const chars = [...name];
    const base = chars.slice(0, stem).join('');
    const ext = chars.slice(stem).join('');
    let cand = `${base} ${copyWord}${ext}`;
    for (let n = 2; existing.has(cand); n++) cand = `${base} ${copyWord} ${n}${ext}`;
    return cand;
}

/** Length of the name without its extension (for rename pre-selection). */
export function stemLength(name) {
    const i = name.lastIndexOf('.');
    if (i <= 0 || i === name.length - 1) return [...name].length;
    if (/\.tar$/i.test(name.slice(0, i))) return [...name.slice(0, name.lastIndexOf('.', i - 1))].length;
    return [...name.slice(0, i)].length;
}

export function parseCopiedFiles(text) {
    const lines = String(text || '').split('\n').map(s => s.trim()).filter(Boolean);
    if (!lines.length) return null;
    let action = 'copy';
    if (lines[0] === 'cut' || lines[0] === 'copy') action = lines.shift();
    const uris = lines.filter(l => l.startsWith('file://'));
    return uris.length ? {action, uris} : null;
}

export function formatCopiedFiles(action, uris) {
    return `${action}\n${uris.join('\n')}`;
}

/* ------------------------------------------------------------------ */
/* Thumbnails                                                          */
/* ------------------------------------------------------------------ */

const OFFICE_TYPES = [
    'application/pdf', 'application/postscript', 'application/epub+zip',
    'application/msword', 'application/rtf', 'application/vnd.ms-excel',
    'application/vnd.ms-powerpoint', 'application/vnd.oasis.opendocument',
    'application/vnd.openxmlformats-officedocument', 'application/x-abiword',
    'application/vnd.apple.', 'application/x-gnumeric', 'application/illustrator',
];

/** Should we try to show a preview instead of the generic type icon? */
export function wantsThumbnail(contentType, isDir) {
    if (isDir || !contentType) return false;
    if (contentType.startsWith('image/') || contentType.startsWith('video/') ||
        contentType.startsWith('audio/'))
        return true;
    return OFFICE_TYPES.some(t => contentType.startsWith(t));
}

/** Aspect-fit (w,h) into a square box; never upscales beyond `box`. */
export function fitSize(w, h, box) {
    if (!(w > 0) || !(h > 0)) return {w: box, h: box};
    const s = Math.min(box / w, box / h);
    return {w: Math.max(1, Math.round(w * s)), h: Math.max(1, Math.round(h * s))};
}

/** Cache key that changes whenever the file or the wanted size changes. */
export function thumbKey(path, mtime, size = 0) {
    return `${path}\u0000${mtime || 0}\u0000${size}`;
}

/**
 * argv for each supported generator. outPath is only used by the fallback
 * tools; `pulsar-thumbnailer` prints the cache path on stdout.
 */
export function thumbnailArgv(tool, path, outPath, size = 256) {
    switch (tool) {
    case 'pulsar-thumbnailer':
        return ['pulsar-thumbnailer', '--cache', '-s', String(size), path];
    case 'ffmpegthumbnailer':
        return ['ffmpegthumbnailer', '-i', path, '-o', outPath, '-s', String(size), '-f'];
    case 'gdk-pixbuf-thumbnailer':
        return ['gdk-pixbuf-thumbnailer', '-s', String(size), path, outPath];
    default:
        return null;
    }
}

/** Order in which generators are tried for a content type. */
export function thumbnailToolsFor(contentType) {
    const tools = ['pulsar-thumbnailer'];
    if (contentType && contentType.startsWith('video/')) tools.push('ffmpegthumbnailer');
    if (contentType && contentType.startsWith('image/')) tools.push('gdk-pixbuf-thumbnailer');
    return tools;
}

/**
 * Promise queue with bounded concurrency and de-duplication by key.
 * runner(payload, isCancelled) -> Promise<result>. A key that is already
 * queued/running returns the same promise.
 */
export class ThumbnailQueue {
    constructor(concurrency, runner) {
        this._max = Math.max(1, concurrency);
        this._runner = runner;
        this._pending = [];
        this._active = 0;
        this._byKey = new Map();
        this._destroyed = false;
        this._generation = 0;
    }

    get active() { return this._active; }
    get size() { return this._pending.length; }

    enqueue(key, payload) {
        if (this._destroyed) return Promise.reject(new Error('queue destroyed'));
        const known = this._byKey.get(key);
        if (known) return known.promise;
        const entry = {key, payload};
        entry.promise = new Promise((resolve, reject) => {
            entry.resolve = resolve;
            entry.reject = reject;
        });
        this._byKey.set(key, entry);
        this._pending.push(entry);
        this._pump();
        return entry.promise;
    }

    /** Drop everything not started yet (rejects them with 'cancelled'). */
    cancelPending() {
        const dropped = this._pending.splice(0);
        for (const e of dropped) {
            this._byKey.delete(e.key);
            e.reject(new Error('cancelled'));
        }
    }

    destroy() {
        this._destroyed = true;
        this._generation++;
        this.cancelPending();
    }

    _pump() {
        while (!this._destroyed && this._active < this._max && this._pending.length) {
            const e = this._pending.shift();
            const gen = this._generation;
            this._active++;
            let p;
            try {
                p = Promise.resolve(this._runner(e.payload, () => this._destroyed || gen !== this._generation));
            } catch (err) {
                p = Promise.reject(err);
            }
            p.then(e.resolve, e.reject).finally(() => {
                this._active--;
                this._byKey.delete(e.key);
                this._pump();
            });
        }
    }
}

/* ------------------------------------------------------------------ */
/* Accent colour                                                       */
/* ------------------------------------------------------------------ */

const ACCENTS = {
    blue: '#0a64d8',
    teal: '#1d9aa3',
    green: '#2fa043',
    yellow: '#c99a00',
    orange: '#e0661a',
    red: '#d9344a',
    pink: '#d6479b',
    purple: '#8a4fd8',
    slate: '#6b7785',
};

export function accentColor(name) {
    return ACCENTS[name] || ACCENTS.blue;
}
