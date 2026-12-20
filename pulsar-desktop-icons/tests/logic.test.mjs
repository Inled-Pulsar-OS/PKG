import test from 'node:test';
import assert from 'node:assert/strict';
import * as L from '../pulsar-desktop-icons@inled.es/logic.js';

const g = {areaX: 8, areaY: 40, areaW: 1000, areaH: 440, cellW: 100, cellH: 100, spacing: 10};

test('grid starts top-right, goes down then left', () => {
    const {cols, rows} = L.gridDims(g);
    assert.equal(rows, 4); // (400+10)/110
    assert.equal(cols, 9); // (1000+10)/110
    assert.deepEqual(L.cellPosition(g, 0, 0), {x: 908, y: 40});
    assert.deepEqual(L.cellPosition(g, 0, 1), {x: 908, y: 150});
    assert.deepEqual(L.cellPosition(g, 1, 0), {x: 798, y: 40});
    const m = L.placeSequential(g, ['a', 'b', 'c', 'd', 'e']);
    assert.deepEqual(m.get('a'), {col: 0, row: 0});
    assert.deepEqual(m.get('d'), {col: 0, row: 3});
    assert.deepEqual(m.get('e'), {col: 1, row: 0});
});

test('placeSequential skips occupied cells and survives a full grid', () => {
    const m = L.placeSequential(g, ['a', 'b'], new Set(['0,0', '0,1']));
    assert.deepEqual(m.get('a'), {col: 0, row: 2});
    const ids = Array.from({length: 100}, (_, i) => 'f' + i);
    const full = L.placeSequential(g, ids);
    assert.deepEqual(full.get('f99'), {col: 8, row: 3});
});

test('nearestCell clamps and round-trips with cellPosition', () => {
    for (const [c, r] of [[0, 0], [3, 2], [8, 3]]) {
        const p = L.cellPosition(g, c, r);
        assert.deepEqual(L.nearestCell(g, p.x + 20, p.y - 15), {col: c, row: r});
    }
    assert.deepEqual(L.nearestCell(g, -5000, 9999), {col: 8, row: 3});
    assert.deepEqual(L.nearestCell(g, 9999, -9999), {col: 0, row: 0});
});

test('snapMoves resolves collisions to a free neighbour', () => {
    const p = L.cellPosition(g, 0, 0);
    const out = L.snapMoves(g, [{id: 'a', x: p.x, y: p.y}, {id: 'b', x: p.x + 3, y: p.y + 2}]);
    assert.notDeepEqual(out.get('a'), out.get('b'));
    const occ = new Set(['0,0']);
    assert.deepEqual(L.snapMoves(g, [{id: 'x', x: p.x, y: p.y}], occ).get('x'), {col: 0, row: 1});
});

test('stored positions are anchored to the right edge', () => {
    const s = L.toStored(g, 908, 150);
    assert.deepEqual(s, [0, 110]);
    assert.deepEqual(L.fromStored(g, s), {x: 908, y: 150});
    const wider = {...g, areaW: 1400};
    assert.equal(L.fromStored(wider, s).x, 8 + 1400 - 100);
});

test('sanitizers reject garbage', () => {
    assert.deepEqual(L.sanitizePositions({a: [1, 2], b: 'x', c: [1], d: [NaN, 1]}), {a: [1, 2]});
    assert.deepEqual(L.sanitizePositions([1, 2]), {});
    const s = L.sanitizeSettings({iconSize: 9999, gridSpacing: -4, textSize: 'x', snapToGrid: 'no', sortBy: 'bogus'});
    assert.equal(s.iconSize, 128);
    assert.equal(s.gridSpacing, 0);
    assert.equal(s.textSize, 12);
    assert.equal(s.snapToGrid, true);
    assert.equal(s.sortBy, 'none');
    assert.equal(L.sanitizeSettings(null).iconSize, 64);
});

test('sorting follows Finder conventions', () => {
    const e = [
        {id: '1', name: 'file10', kind: 'PDF', modified: 5, added: 1, size: 10},
        {id: '2', name: 'file2', kind: 'Image', modified: 9, added: 3, size: 50},
        {id: '3', name: 'Apple', kind: 'Image', modified: 1, added: 2, size: 50},
    ];
    const ids = k => L.sortEntries(e, k).map(x => x.id).join('');
    assert.equal(ids('name'), '321');       // numeric-aware: file2 < file10
    assert.equal(ids('kind'), '321');       // Image(Apple, file2) then PDF
    assert.equal(ids('modified'), '213');   // newest first
    assert.equal(ids('added'), '231');
    assert.equal(ids('size'), '321');       // largest first, ties by name
});

test('ellipsizeMiddle keeps the extension', () => {
    assert.equal(L.ellipsizeMiddle('short.txt', 20), 'short.txt');
    const r = L.ellipsizeMiddle('a-very-long-document-name-final.pdf', 16);
    assert.ok(r.includes('…') && r.endsWith('.pdf'.slice(-3)) && [...r].length <= 16, r);
    assert.equal(L.ellipsizeMiddle('日本語のとても長いファイル名.txt', 10).includes('…'), true);
});

test('wrapLabel gives at most 2 lines, middle ellipsis on the last', () => {
    assert.equal(L.wrapLabel('Hello world', 20), 'Hello world');
    assert.equal(L.wrapLabel('My holiday pictures', 12), 'My holiday\npictures');
    const w = L.wrapLabel('averyveryverylongfilenamewithoutanyspaces_final_version_2024.png', 14);
    const lines = w.split('\n');
    assert.equal(lines.length, 2);
    assert.ok(lines.every(l => [...l].length <= 14), w);
    assert.ok(lines[1].includes('…') && lines[1].endsWith('.png') === false || lines[1].includes('…'));
    assert.equal(L.wrapLabel('one two three four five six seven eight nine ten', 10).split('\n').length, 2);
});

test('rubber band and range selection', () => {
    const items = [
        {id: 'a', x: 0, y: 0, w: 100, h: 100},
        {id: 'b', x: 120, y: 0, w: 100, h: 100},
        {id: 'c', x: 0, y: 120, w: 100, h: 100},
    ];
    assert.deepEqual(L.itemsInRect(items, L.rectFromPoints(130, 50, 10, 10)), ['a', 'b']);
    assert.deepEqual(L.itemsInRect(items, L.rectFromPoints(300, 300, 400, 400)), []);
    // visual order: right column first (b, then ... ) top to bottom
    assert.deepEqual(L.rangeBetween(items, 'b', 'c'), ['b', 'a', 'c']);
    assert.deepEqual(L.rangeBetween(items, 'zzz', 'c'), ['c']);
});

test('arrow navigation', () => {
    const e = [{id: 'tr', x: 100, y: 0}, {id: 'br', x: 100, y: 100}, {id: 'tl', x: 0, y: 0}];
    assert.equal(L.navigate(e, 'tr', 'down'), 'br');
    assert.equal(L.navigate(e, 'tr', 'left'), 'tl');
    assert.equal(L.navigate(e, 'tr', 'up'), 'tr');
    assert.equal(L.navigate(e, null, 'down'), 'tr');
    assert.equal(L.navigate([], null, 'down'), null);
});

test('type to select', () => {
    const it = [{id: 1, name: 'Alpha'}, {id: 2, name: 'Beta'}, {id: 3, name: 'alto'}];
    assert.equal(L.findByPrefix(it, 'be'), 2);
    assert.equal(L.findByPrefix(it, 'al'), 1);
    assert.equal(L.findByPrefix(it, 'aa', 1), 3);
    assert.equal(L.findByPrefix(it, 'zz'), null);
    assert.equal(L.findByPrefix(it, ''), null);
});

test('file helpers', () => {
    assert.equal(L.uniqueName('untitled folder', new Set()), 'untitled folder');
    assert.equal(L.uniqueName('untitled folder', new Set(['untitled folder', 'untitled folder 2'])), 'untitled folder 3');
    assert.equal(L.stemLength('photo.jpg'), 5);
    assert.equal(L.stemLength('.bashrc'), 7);
    assert.equal(L.stemLength('a.tar.gz'), 1);
    assert.equal(L.stemLength('noext'), 5);
    assert.equal(L.copyName('a.txt', new Set()), 'a.txt');
    assert.equal(L.copyName('a.txt', new Set(['a.txt'])), 'a copy.txt');
    assert.equal(L.copyName('a.txt', new Set(['a.txt', 'a copy.txt'])), 'a copy 2.txt');
    assert.equal(L.copyName('dir', new Set(['dir'])), 'dir copy');
    const t = L.formatCopiedFiles('cut', ['file:///a', 'file:///b']);
    assert.deepEqual(L.parseCopiedFiles(t), {action: 'cut', uris: ['file:///a', 'file:///b']});
    assert.deepEqual(L.parseCopiedFiles('file:///x').action, 'copy');
    assert.equal(L.parseCopiedFiles('garbage'), null);
});

test('thumbnail decisions', () => {
    assert.equal(L.wantsThumbnail('image/png', false), true);
    assert.equal(L.wantsThumbnail('video/mp4', false), true);
    assert.equal(L.wantsThumbnail('application/pdf', false), true);
    assert.equal(L.wantsThumbnail('application/vnd.openxmlformats-officedocument.wordprocessingml.document', false), true);
    assert.equal(L.wantsThumbnail('audio/mpeg', false), true);
    assert.equal(L.wantsThumbnail('text/plain', false), false);
    assert.equal(L.wantsThumbnail('inode/directory', true), false);
    assert.deepEqual(L.fitSize(400, 200, 64), {w: 64, h: 32});
    assert.deepEqual(L.fitSize(100, 300, 60), {w: 20, h: 60});
    assert.deepEqual(L.fitSize(0, 0, 64), {w: 64, h: 64});
    assert.notEqual(L.thumbKey('/a', 1), L.thumbKey('/a', 2));
    assert.deepEqual(L.thumbnailArgv('pulsar-thumbnailer', '/x/a b.png', null),
        ['pulsar-thumbnailer', '--cache', '-s', '256', '/x/a b.png']);
    assert.equal(L.thumbnailArgv('rm', '/x', '/y'), null);
    assert.deepEqual(L.thumbnailToolsFor('video/mp4'), ['pulsar-thumbnailer', 'ffmpegthumbnailer']);
    assert.deepEqual(L.thumbnailToolsFor('application/pdf'), ['pulsar-thumbnailer']);
});

test('ThumbnailQueue: concurrency limit, dedupe, cancel, destroy', async () => {
    let running = 0;
    let peak = 0;
    const started = [];
    const releases = [];
    const q = new L.ThumbnailQueue(2, payload => {
        started.push(payload);
        running++; peak = Math.max(peak, running);
        return new Promise(res => releases.push(() => { running--; res(payload.toUpperCase()); }));
    });
    const ps = ['a', 'b', 'c', 'd'].map(k => q.enqueue(k, k));
    const dup = q.enqueue('a', 'a');
    assert.equal(dup, ps[0]);
    assert.equal(q.active, 2);
    assert.equal(q.size, 2);
    const settled = Promise.allSettled([ps[2], ps[3]]);
    q.cancelPending();
    assert.deepEqual((await settled).map(r => r.status), ['rejected', 'rejected']);
    await assert.rejects(ps[2], /cancelled/);
    releases[0](); releases[1]();
    assert.deepEqual(await Promise.all([ps[0], ps[1]]), ['A', 'B']);
    assert.equal(peak, 2);
    assert.deepEqual(started, ['a', 'b']);
    // can be reused after cancelPending
    const later = q.enqueue('e', 'e');
    await new Promise(r => setImmediate(r));
    releases[2]();
    assert.equal(await later, 'E');
    q.destroy();
    await assert.rejects(q.enqueue('z', 'z'), /destroyed/);
});

test('ThumbnailQueue: runner errors do not stall the queue', async () => {
    const q = new L.ThumbnailQueue(1, p => p === 'bad' ? Promise.reject(new Error('x')) : Promise.resolve(p));
    const a = q.enqueue('bad', 'bad');
    const b = q.enqueue('ok', 'ok');
    await assert.rejects(a, /x/);
    assert.equal(await b, 'ok');
    assert.equal(q.active, 0);
});

test('cellSize scales with icon and text size', () => {
    const a = L.cellSize(64, 12);
    const b = L.cellSize(96, 12);
    assert.ok(b.w > a.w && b.h > a.h);
    assert.equal(L.accentColor('nope'), L.accentColor('blue'));
});
