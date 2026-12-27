// Tests and cost measurement of the pointer gesture recognisers.
//   node tests/gestures.test.js
//   gjs -m tests/gestures.test.js
//
// The input is synthetic but modelled on real pointers: devices sample at 60 to 1000 Hz,
// coordinates are rounded to whole pixels half of the time, there is hand noise, and the
// "everyday" traces use minimum-jerk reaches with pauses and overshoot.

import {
    CircleDetector, ShakeDetector, GestureEngine, shakeOptionsFor,
    GESTURE_CIRCLES, GESTURE_SHAKE,
} from '../usr/share/gnome-shell/extensions/pulsar-circle-to-search@inled.es/gestures.js';

const out = globalThis.print ?? console.log;
const now = () => (globalThis.performance ? performance.now() : Date.now());

function rng(seed) {
    let a = seed >>> 0;
    return () => {
        a = (a + 0x6D2B79F5) >>> 0;
        let t = a;
        t = Math.imul(t ^ (t >>> 15), t | 1);
        t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
        return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
}

// ---- trace generators: arrays of [t, x, y] -------------------------------------------

function sampleFn(durationMs, rateHz, fn, t0, rand, noise, round) {
    const dt = 1000 / rateHz;
    const pts = [];
    for (let t = 0; t <= durationMs; t += dt * (0.9 + 0.2 * rand())) {
        let [x, y] = fn(t);
        if (noise) {
            x += (rand() - 0.5) * noise * 2;
            y += (rand() - 0.5) * noise * 2;
        }
        if (round) {
            x = Math.round(x);
            y = Math.round(y);
        }
        pts.push([t0 + t, x, y]);
    }
    return pts;
}

function circle({laps, radius, lapMs, rateHz = 125, noise = 0.6, aspect = 1, tilt = 0,
    dir = 1, cx = 900, cy = 500, start = 0, drift = 0, seed = 1, t0 = 1000, round = true}) {
    const rand = rng(seed);
    const dur = laps * lapMs;
    return sampleFn(dur, rateHz, t => {
        const a = start + dir * 2 * Math.PI * t / lapMs;
        const ex = radius * Math.cos(a);
        const ey = radius * aspect * Math.sin(a);
        return [cx + ex * Math.cos(tilt) - ey * Math.sin(tilt) + drift * t / dur,
            cy + ex * Math.sin(tilt) + ey * Math.cos(tilt)];
    }, t0, rand, noise, round);
}

function shake({freq, amp, durMs, rateHz = 125, angle = 0, noise = 0.6, seed = 1, t0 = 1000}) {
    const rand = rng(seed);
    return sampleFn(durMs, rateHz, t => {
        const s = amp * Math.sin(2 * Math.PI * freq * t / 1000);
        return [900 + s * Math.cos(angle), 500 + s * Math.sin(angle)];
    }, t0, rand, noise, true);
}

// A person using a computer: reaches between random targets, pauses, small corrections.
function everyday(seconds, seed, {speed = 1, overshoot = true} = {}) {
    const rand = rng(seed);
    const pts = [];
    let t = 0;
    let x = 960;
    let y = 540;
    while (t < seconds * 1000) {
        const tx = 40 + rand() * 1840;
        const ty = 40 + rand() * 1000;
        const dist = Math.hypot(tx - x, ty - y);
        const dur = (180 + dist * (0.25 + 0.25 * rand())) / speed;
        const dt = 8 * (0.9 + 0.2 * rand());
        const bendX = (rand() - 0.5) * dist * 0.15;
        const bendY = (rand() - 0.5) * dist * 0.15;
        for (let u = 0; u <= dur; u += dt) {
            const s = u / dur;
            const m = 10 * s ** 3 - 15 * s ** 4 + 6 * s ** 5;
            const bump = Math.sin(Math.PI * m);
            pts.push([t + u, Math.round(x + (tx - x) * m + bendX * bump),
                Math.round(y + (ty - y) * m + bendY * bump)]);
        }
        t += dur;
        x = tx;
        y = ty;
        if (overshoot && rand() < 0.4) {
            // a small correction right after the reach
            const cx = x + (rand() - 0.5) * 40;
            const cy = y + (rand() - 0.5) * 40;
            for (let u = 0; u <= 120; u += 8) {
                const s = u / 120;
                pts.push([t + u, Math.round(x + (cx - x) * s), Math.round(y + (cy - y) * s)]);
            }
            t += 120;
            x = cx;
            y = cy;
        }
        t += 150 + rand() * 1800; // the pointer rests while the person reads or types
    }
    return pts;
}

// Following lines of text with the pointer, left to right, one line below the other.
function reading(seed) {
    const rand = rng(seed);
    const pts = [];
    let t = 0;
    for (let line = 0; line < 12; line++) {
        const y = 200 + line * 26;
        const speed = 0.25 + rand() * 0.2; // px per ms
        for (let x = 300; x < 1100; x += speed * 8) {
            pts.push([t, Math.round(x), Math.round(y + (rand() - 0.5) * 3)]);
            t += 8;
        }
        t += 200;
        // quick jump back to the start of the next line
        for (let x = 1100; x > 300; x -= 40) {
            pts.push([t, Math.round(x), Math.round(y + 13)]);
            t += 8;
        }
    }
    return pts;
}

function zigzagScribble(seed) {
    // sloppy selection sweeps: back and forth, slow
    const rand = rng(seed);
    const pts = [];
    let t = 0;
    for (let k = 0; k < 20; k++) {
        const dir = k % 2 ? -1 : 1;
        for (let i = 0; i <= 40; i++) {
            pts.push([t, Math.round(700 + dir * (i - 20) * 10), Math.round(500 + rand() * 6)]);
            t += 16;
        }
    }
    return pts;
}

function figureEight({radius, lapMs, laps, seed = 1}) {
    const rand = rng(seed);
    return sampleFn(laps * lapMs, 125, t => {
        const a = 2 * Math.PI * t / lapMs;
        return [900 + radius * Math.sin(a), 500 + radius * Math.sin(2 * a) / 2];
    }, 1000, rand, 0.5, true);
}

function spiral({r0, r1, laps, lapMs}) {
    const rand = rng(3);
    const dur = laps * lapMs;
    return sampleFn(dur, 125, t => {
        const a = 2 * Math.PI * t / lapMs;
        const r = r0 + (r1 - r0) * t / dur;
        return [900 + r * Math.cos(a), 500 + r * Math.sin(a)];
    }, 1000, rand, 0.5, true);
}

// ---- running -------------------------------------------------------------------------

function runCircle(pts, opts) {
    const d = new CircleDetector(opts);
    let hits = 0;
    for (const [t, x, y] of pts)
        if (d.push(t, x, y))
            hits++;
    return hits;
}

function runShake(pts, opts) {
    const d = new ShakeDetector(opts);
    let activations = 0;
    let was = false;
    let anyActive = false;
    for (const [t, x, y] of pts) {
        const a = d.push(t, x, y);
        if (a && !was)
            activations++;
        if (a)
            anyActive = true;
        was = a;
    }
    return {activations, anyActive};
}

function runEngine(pts) {
    const e = new GestureEngine();
    let circles = 0;
    let shakes = 0;
    let was = false;
    for (const [t, x, y] of pts) {
        if (!e.wants(t))
            continue;
        const r = e.push(t, x, y);
        if (r === GESTURE_CIRCLES)
            circles++;
        if (r === GESTURE_SHAKE && !was)
            shakes++;
        was = r === GESTURE_SHAKE;
    }
    return {circles, shakes};
}

// ---- tiny harness ----------------------------------------------------------------------

let failed = 0;
function check(name, ok, detail = '') {
    out(`${ok ? 'PASS' : 'FAIL'}  ${name}${detail ? '  ' + detail : ''}`);
    if (!ok)
        failed++;
}

function rate(trials, fn) {
    let n = 0;
    for (let i = 0; i < trials; i++)
        if (fn(i))
            n++;
    return n / trials;
}

const pct = v => (v * 100).toFixed(1) + '%';

// ---- 1. circles are recognised -----------------------------------------------------------

for (const hz of [60, 125, 250, 1000]) {
    const r = rate(200, i => {
        const pts = circle({laps: 2.2, radius: 30 + (i % 8) * 25, lapMs: 450 + (i % 5) * 110,
            rateHz: hz, seed: i, dir: i % 2 ? 1 : -1, start: i * 0.7, round: i % 2 === 0});
        return runCircle(pts) === 1;
    });
    check(`two laps trigger at ${hz} Hz sampling`, r >= 0.95, pct(r));
}

check('three laps trigger', rate(200, i => runCircle(circle({laps: 3, radius: 40 + i % 100,
    lapMs: 400 + (i % 5) * 80, seed: 10 + i, start: i})) >= 1) >= 0.97);

check('sloppy circles (oval 0.55, tilted, drifting) trigger',
    rate(200, i => runCircle(circle({laps: 2.3, radius: 60 + i % 80, lapMs: 520 + (i % 4) * 90,
        aspect: 0.55, tilt: i * 0.5, drift: (i % 7) * 12 - 40, seed: 200 + i, noise: 1.2})) === 1) >= 0.9,
    '');

// ---- 2. things that must not trigger -------------------------------------------------------

check('a single circle does not trigger', rate(300, i => runCircle(circle({laps: 1.05,
    radius: 30 + i % 200, lapMs: 300 + (i % 9) * 80, seed: 400 + i, start: i})) === 0) === 1);

check('a lap and a half does not trigger', rate(300, i => runCircle(circle({laps: 1.5,
    radius: 30 + i % 150, lapMs: 350 + (i % 9) * 70, seed: 450 + i, start: i})) === 0) === 1);

check('slow circles (3 s a lap) do not trigger', rate(100, i => runCircle(circle({laps: 2.5,
    radius: 80, lapMs: 3000, seed: 500 + i})) === 0) === 1);

check('tiny jitter circles (10 px) do not trigger', rate(100, i => runCircle(circle({laps: 4,
    radius: 5, lapMs: 300, seed: 600 + i, noise: 0.3})) === 0) === 1);

check('huge circles (1400 px) do not trigger', rate(50, i => runCircle(circle({laps: 2.2,
    radius: 700, lapMs: 1200, seed: 650 + i, cx: 960})) === 0) === 1);

check('figure of eight does not trigger', rate(100, i => runCircle(figureEight({radius: 90 + i % 60,
    lapMs: 500, laps: 4, seed: i})) === 0) === 1);

check('a straight drag does not trigger', runCircle(sampleFn(1500, 125,
    t => [300 + t * 0.8, 500 + t * 0.2], 0, rng(1), 0.5, true)) === 0);

check('shaking does not trigger circles', rate(200, i => runCircle(shake({freq: 5 + i % 4,
    amp: 80 + i % 120, durMs: 2000, angle: i * 0.4, seed: 700 + i})) === 0) === 1);

check('reading text with the pointer does not trigger', runCircle(reading(1)) === 0
    && runEngine(reading(2)).circles === 0);

check('slow zig-zag selection does not trigger', runCircle(zigzagScribble(1)) === 0);

check('a circle that travels across the screen (1200 px drift) does not trigger',
    rate(50, i => runCircle(circle({laps: 2.2, radius: 60, lapMs: 600, drift: 1200, seed: 1100 + i})) === 0) === 1);

// ---- 3. shake to find ---------------------------------------------------------------------

for (const hz of [60, 125, 1000]) {
    const r = rate(200, i => runShake(shake({freq: 4 + i % 5, amp: 70 + (i % 6) * 30,
        durMs: 1200, rateHz: hz, angle: (i % 3) * 0.5, seed: 800 + i, noise: 1})).anyActive);
    check(`shaking is detected at ${hz} Hz sampling`, r >= 0.97, pct(r));
}

check('a gentle wave of the pointer is not a shake', rate(100, i => !runShake(shake({freq: 1.2,
    amp: 150, durMs: 3000, seed: 900 + i})).anyActive) === 1);

check('circles are not a shake', rate(300, i => !runShake(circle({laps: 4, radius: 25 + i % 200,
    lapMs: 350 + (i % 7) * 100, seed: 1000 + i})).anyActive) >= 0.99);

check('reading text is not a shake', !runShake(reading(5)).anyActive);

{
    // The engine keeps the two apart and reports each gesture once.
    const e = runEngine(shake({freq: 6, amp: 120, durMs: 1500, seed: 2}));
    check('engine: shake reports shake and no circle', e.shakes >= 1 && e.circles === 0, JSON.stringify(e));
    const c = runEngine(circle({laps: 2.5, radius: 90, lapMs: 500, seed: 2}));
    check('engine: circles report circle and no shake', c.circles === 1 && c.shakes === 0, JSON.stringify(c));
}

// ---- 3b. field regressions: real hands, irregular delivery, hi-res screens ------------------

// A hand-drawn ellipse as the shell delivers it: speed varies inside the lap (the faster
// the straighter the path), delivery is irregular with frame stalls, and the hand trembles.
function handCircle({radius, lapMs, laps, seed, aspect = 1, tilt = 0, noise = 1, gapMax = 45}) {
    const rand = rng(seed);
    const pts = [];
    const total = laps * lapMs;
    for (let t = 0; t <= total; t += 2 + rand() * rand() * gapMax) {
        const a = 2 * Math.PI * t / lapMs + 0.17 * Math.sin(4 * Math.PI * t / lapMs);
        const ex = radius * Math.cos(a);
        const ey = radius * aspect * Math.sin(a);
        pts.push([1000 + Math.floor(t),
            Math.round(1000 + ex * Math.cos(tilt) - ey * Math.sin(tilt) + (rand() - 0.5) * 2 * noise),
            Math.round(600 + ex * Math.sin(tilt) + ey * Math.cos(tilt) + (rand() - 0.5) * 2 * noise)]);
    }
    return pts;
}

// A fast horizontal shake: a triangle wave (constant speed, abrupt turns) with `rev` reversals.
function lineShake({rev, amp, strokeMs, seed, rateHz = 125, y = 540, tilt = 0}) {
    const rand = rng(seed);
    const pts = [];
    const total = (rev + 1) * strokeMs;
    for (let t = 0; t <= total; t += (1000 / rateHz) * (0.7 + 0.6 * rand())) {
        const k = t / strokeMs;
        const tri = 1 - Math.abs(((k % 2) + 2) % 2 - 1); // 0..1..0
        const s = (tri - 0.5) * 2 * amp;
        pts.push([1000 + Math.floor(t), Math.round(1500 + s * Math.cos(tilt) + (rand() - 0.5) * 2),
            Math.round(y + s * Math.sin(tilt) + (rand() - 0.5) * 2)]);
    }
    return pts;
}

for (const [laps, label] of [[2.6, 'two'], [3.6, 'three']]) {
    const turns = laps > 3 ? 3 : 2;
    check(`relaxed circles (0.8 to 1.5 s a lap, radius 40-200, irregular delivery): ${label} laps trigger`,
        rate(200, i => {
            const d = new GestureEngine({circle: {turns}});
            let hits = 0;
            for (const [t, x, y] of handCircle({radius: 40 + (i % 9) * 20, lapMs: 800 + (i % 8) * 100,
                laps, seed: 3000 + i, tilt: i, aspect: 1 - (i % 4) * 0.1})) {
                if (d.wants(t) && d.push(t, x, y) === GESTURE_CIRCLES)
                    hits++;
            }
            return hits >= 1;
        }) >= 0.9);
}

check('fast circles (0.15 to 0.7 s a lap, radius 40-200, stalls up to 45 ms) open the search and never shake',
    rate(300, i => {
        const r = runEngine(handCircle({radius: 40 + (i % 9) * 20, lapMs: 150 + (i % 12) * 50, laps: 4,
            seed: 3400 + i, tilt: i, aspect: 1 - (i % 3) * 0.2}));
        return r.shakes === 0 && r.circles >= 1;
    }) >= 0.95);

for (const width of [1920, 2560, 3840]) {
    for (const sens of [5, 8, 10]) {
        const opts = shakeOptionsFor(sens, width);
        const strokes = sens === 5 ? 140 : 120;
        check(`fast horizontal shake with 4-6 reversals is detected (${width} px wide, sensitivity ${sens})`,
            rate(200, i => {
                const t = lineShake({rev: 4 + i % 3, amp: strokes / 2 + (i % 5) * 25, strokeMs: 70 + (i % 5) * 20,
                    seed: 3800 + i, rateHz: [60, 125, 500, 1000][i % 4], tilt: (i % 3) * 0.15});
                const e = new GestureEngine({shake: opts});
                let got = false;
                for (const [tt, x, y] of t)
                    if (e.wants(tt) && e.push(tt, x, y) === GESTURE_SHAKE)
                        got = true;
                return got;
            }) >= 0.95);
    }
}

check('a shake never opens the search', rate(200, i => runEngine(lineShake({rev: 6, amp: 150,
    strokeMs: 90 + (i % 4) * 25, seed: 4200 + i, tilt: i * 0.2})).circles === 0) === 1);

// ---- 3c. pointer polled by pointerSampler.js (the pointer is over a client window) -----------
//
// On Wayland the stage gets no motion events while the pointer is over an app, so the shell
// extension samples the pointer: a 16 ms timer that is late by up to a few ms, sometimes
// stalls (a busy compositor, 30 to 120 ms) and reports only positions that changed. Nothing
// reaches the recognisers at rest: after 300 ms without movement the engine is reset.

// pos(t) is the continuous hand path in ms; returns what the sampler would deliver, as
// [t, x, y] or [t, null] for "pointer at rest" (engine reset).
function polled(pos, durMs, seed, {intervalMs = 16, stallProb = 0.04, rest = 300} = {}) {
    const rand = rng(seed);
    const out = [];
    let t = 0;
    let lx = NaN;
    let ly = NaN;
    let lastMove = 0;
    while (t <= durMs) {
        const [fx, fy] = pos(t);
        const x = Math.round(fx);
        const y = Math.round(fy);
        if (x !== lx || y !== ly) {
            lx = x;
            ly = y;
            lastMove = t;
            out.push([100000 + t, x, y]);
        } else if (t - lastMove >= rest && lastMove >= 0) {
            out.push([100000 + t, null, null]);
            lastMove = Infinity;
        }
        t += intervalMs + rand() * 4 + (rand() < stallProb ? 30 + rand() * 90 : 0);
    }
    return out;
}

function runPolled(trace, engine = new GestureEngine()) {
    let circles = 0;
    let shakes = 0;
    let was = false;
    for (const [t, x, y] of trace) {
        if (x === null) {
            engine.reset();
            was = false;
            continue;
        }
        const r = engine.push(t, x, y);
        if (r === GESTURE_CIRCLES)
            circles++;
        if (r === GESTURE_SHAKE && !was)
            shakes++;
        was = r === GESTURE_SHAKE;
    }
    return {circles, shakes};
}

const circlePath = (radius, lapMs, tilt = 0, aspect = 1) => t => {
    const a = 2 * Math.PI * t / lapMs + 0.17 * Math.sin(4 * Math.PI * t / lapMs);
    const x = radius * Math.cos(a);
    const y = radius * aspect * Math.sin(a);
    return [900 + x * Math.cos(tilt) - y * Math.sin(tilt), 500 + x * Math.sin(tilt) + y * Math.cos(tilt)];
};

check('over a window (pointer polled every ~16 ms with stalls): two to three circles open the search',
    rate(300, i => {
        const r = runPolled(polled(circlePath(50 + (i % 8) * 20, 700 + (i % 8) * 120, i, 1 - (i % 4) * 0.1),
            3.2 * (700 + (i % 8) * 120) + 300, 5000 + i));
        return r.circles >= 1 && r.shakes === 0;
    }) >= 0.9);

check('over a window: fast circles (0.35 to 0.7 s a lap) open the search and do not shake',
    rate(300, i => {
        const lap = 350 + (i % 8) * 50;
        const r = runPolled(polled(circlePath(40 + (i % 9) * 18, lap, i), 4 * lap, 5400 + i));
        return r.circles >= 1 && r.shakes === 0;
    }) >= 0.9);

check('over a window: a single circle and a lap and a half never open the search',
    rate(300, i => {
        const lap = 700 + (i % 8) * 100;
        return runPolled(polled(circlePath(50 + (i % 9) * 18, lap, i), (i % 2 ? 1.5 : 1.05) * lap, 5800 + i)).circles === 0;
    }) >= 0.99);

check('over a window: a side-to-side shake is detected and never opens the search',
    rate(200, i => {
        const amp = 90 + (i % 5) * 25;
        const freq = 4 + (i % 4);
        const r = runPolled(polled(t => [900 + amp * Math.sin(2 * Math.PI * freq * t / 1000), 500], 1400, 6200 + i));
        return r.shakes >= 1 && r.circles === 0;
    }) >= 0.9);

check('over a window: a circle drawn after the pointer rested starts a fresh gesture',
    rate(100, i => {
        const e = new GestureEngine();
        const lap = 800;
        const first = runPolled(polled(circlePath(70, lap, i), 1.2 * lap, 6600 + i), e);   // one lap: nothing
        const second = runPolled(polled(circlePath(70, lap, i), 3.2 * lap, 6700 + i), e);  // after rest: opens
        return first.circles === 0 && second.circles >= 1;
    }) >= 0.9);

// ---- 3d. structure guard: the gestures must not depend on stage motion events --------------

if (globalThis.process) {
    const fs = await import('node:fs');
    const dir = new URL('../usr/share/gnome-shell/extensions/pulsar-circle-to-search@inled.es/', import.meta.url);
    const ext = fs.readFileSync(new URL('extension.js', dir), 'utf8');
    check('extension.js feeds the gestures from PointerSampler, not from stage captured-event',
        ext.includes('new PointerSampler(') && !/stage\.connect\(\s*['"](captured|motion)-event/.test(ext));
}

// ---- 4. false positives over long, everyday traces -----------------------------------------

{
    let circles = 0;
    let shakes = 0;
    let hours = 0;
    for (const [speed, seed] of [[1, 11], [1.6, 12], [2.4, 13], [1, 14], [3, 15]]) {
        const tr = everyday(3600, seed, {speed});
        hours += 1;
        const r = runEngine(tr);
        circles += r.circles;
        shakes += r.shakes;
    }
    check(`everyday pointer use, ${hours} simulated hours: no circle gesture`, circles === 0, `circles=${circles}`);
    check(`everyday pointer use, ${hours} simulated hours: at most 1 shake per hour`, shakes <= hours,
        `shakes=${shakes}`);
}

// ---- 5. cost ------------------------------------------------------------------------------

{
    const tr = everyday(600, 77);
    const total = tr.length;
    const e = new GestureEngine();
    // warm up
    for (let k = 0; k < 3; k++)
        for (const [t, x, y] of tr)
            e.wants(t) && e.push(t, x, y);
    e.reset();
    const loops = 30;
    const start = now();
    for (let k = 0; k < loops; k++) {
        e.reset();
        for (const [t, x, y] of tr)
            e.wants(t) && e.push(t, x, y);
    }
    const ms = now() - start;
    const per = ms * 1e6 / (loops * total);
    out(`COST  engine.push: ${per.toFixed(0)} ns per pointer sample (${(loops * total / ms * 1000 / 1e6).toFixed(1)} M samples/s)`);
    // At 125 Hz this is the CPU the gesture engine adds while the pointer is moving.
    out(`COST  at 125 samples/s: ${(per * 125 / 1e9 * 100).toFixed(5)} % of one core while moving; 0 % at rest (no timer)`);
    check('cost per sample under 2 microseconds', per < 2000, `${per.toFixed(0)} ns`);

    const c = new CircleDetector();
    const circ = circle({laps: 2.2, radius: 80, lapMs: 500, seed: 3});
    const s2 = now();
    const reps = 2000;
    for (let k = 0; k < reps; k++) {
        c.reset();
        c._cooldownUntil = -Infinity;
        for (const [t, x, y] of circ)
            c.push(t, x, y);
    }
    const ms2 = now() - s2;
    out(`COST  circle trace (${circ.length} samples incl. the geometry check): ${(ms2 * 1000 / reps).toFixed(1)} us per gesture`);
}

out(failed ? `\n${failed} FAILED` : '\nall passed');
if (typeof imports !== 'undefined' && globalThis.imports?.system)
    imports.system.exit(failed ? 1 : 0);
else if (globalThis.process)
    process.exit(failed ? 1 : 0);
