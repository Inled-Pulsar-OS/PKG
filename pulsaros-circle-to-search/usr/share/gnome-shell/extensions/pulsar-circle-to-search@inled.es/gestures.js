// Pointer gesture recognisers for Pulsar OS: "Shake to find" and "Draw to Search".
//
// Pure JavaScript. No Clutter, GLib or Shell imports, so the same file runs inside
// gnome-shell and in the unit tests (node and gjs).
//
// Cost model. The recognisers are fed from the stage motion events, never from a
// timer: while the pointer rests nothing runs at all. Per sample they do a handful
// of float operations on preallocated typed arrays (no objects, no arrays, no
// closures are created). The geometry check of the circle runs only when the
// accumulated turning angle already says "this is a circle", i.e. almost never.
//
// Time is in milliseconds, coordinates in logical pixels.

const TWO_PI = Math.PI * 2;
const RING = 512;
const MASK = RING - 1;

export const GESTURE_NONE = 0;
export const GESTURE_CIRCLES = 1;
export const GESTURE_SHAKE = 2;

/**
 * Draw to Search: the pointer goes round in circles several times in a row.
 *
 * The turning angle between consecutive steps is integrated. A circle adds 2*pi
 * per lap, a back-and-forth shake adds nothing, a zig-zag adds nothing, and a
 * straight drag adds nothing. The gesture fires when, inside a short time window,
 * the accumulated angle reaches `turns` laps (a bit less, laps are rarely closed)
 * with almost no turning in the opposite direction, and the path really is round
 * (size bounded, not a long spiral or a figure of eight).
 */
export class CircleDetector {
    constructor(options = {}) {
        this._xs = new Float64Array(RING);
        this._ys = new Float64Array(RING);
        this._ts = new Float64Array(RING);
        this._cum = new Float64Array(RING);
        this._abs = new Float64Array(RING);
        this._len = new Float64Array(RING);
        this.configure(options);
        this._cooldownUntil = -Infinity;
        this.reset();
    }

    configure({
        turns = 2,
        closure = 0.88,
        windowMs = turns * 1800, // up to 1.8 s a lap, a relaxed hand
        gapMs = 400,
        minStep = 12,
        minDiameter = 40,
        maxDiameter = 900,
        maxAspect = 3,
        purity = 0.7,
        cooldownMs = 1500,
    } = {}) {
        this.turns = turns;
        this.target = turns * TWO_PI * closure;
        this.windowMs = windowMs;
        this.gapMs = gapMs;
        this.minStep2 = minStep * minStep;
        this.minDiameter = minDiameter;
        this.maxDiameter = maxDiameter;
        this.maxAspect = maxAspect;
        this.purity = purity;
        this.cooldownMs = cooldownMs;
    }

    // How close the turning in the window is to a recognised gesture: 0 .. 1.
    // The engine uses it to keep a circle in progress from being taken for a shake.
    get progress() {
        return this._progress;
    }

    reset() {
        this._progress = 0;
        this._tail = 0;
        this._count = 0;
        this._hasVec = false;
        this._pvx = 0;
        this._pvy = 0;
    }

    // Returns true when the gesture has just been recognised.
    push(t, x, y) {
        if (t < this._cooldownUntil)
            return false;

        if (this._count === 0) {
            this._add(t, x, y, 0, 0, 0);
            return false;
        }

        const last = (this._tail + this._count - 1) & MASK;
        const lx = this._xs[last];
        const ly = this._ys[last];
        const dx = x - lx;
        const dy = y - ly;
        const d2 = dx * dx + dy * dy;
        if (d2 < this.minStep2)
            return false;

        if (t - this._ts[last] > this.gapMs || t < this._ts[last]) {
            this.reset();
            this._add(t, x, y, 0, 0, 0);
            return false;
        }

        let turn = 0;
        if (this._hasVec) {
            turn = Math.atan2(this._pvx * dy - this._pvy * dx, this._pvx * dx + this._pvy * dy);
            // A sharp reversal is a shake or a corner, not part of a circle.
            if (turn > 2.2 || turn < -2.2) {
                this.reset();
                this._add(t, x, y, 0, 0, 0);
                return false;
            }
        }
        this._pvx = dx;
        this._pvy = dy;
        this._hasVec = true;

        this._add(t, x, y, turn, Math.abs(turn), Math.sqrt(d2));

        // Forget what is older than the window.
        while (this._count > 1 && t - this._ts[this._tail] > this.windowMs) {
            this._tail = (this._tail + 1) & MASK;
            this._count--;
        }

        const head = (this._tail + this._count - 1) & MASK;
        const angle = this._cum[head] - this._cum[this._tail];
        const absAngle = Math.abs(angle);
        this._progress = absAngle < this.purity * (this._abs[head] - this._abs[this._tail])
            ? 0 : Math.min(1, absAngle / this.target);

        if (this._count < 8)
            return false;
        if (absAngle < this.target)
            return false;
        if (absAngle < this.purity * (this._abs[head] - this._abs[this._tail]))
            return false;

        if (!this._isRound(head, absAngle))
            return false;

        this._cooldownUntil = t + this.cooldownMs;
        this.reset();
        return true;
    }

    _add(t, x, y, turn, absTurn, step) {
        const i = (this._tail + this._count) & MASK;
        if (this._count === RING) {
            this._tail = (this._tail + 1) & MASK;
            this._count--;
        }
        const prev = (i - 1) & MASK;
        const first = this._count === 0;
        this._xs[i] = x;
        this._ys[i] = y;
        this._ts[i] = t;
        this._cum[i] = first ? 0 : this._cum[prev] + turn;
        this._abs[i] = first ? 0 : this._abs[prev] + absTurn;
        this._len[i] = first ? 0 : this._len[prev] + step;
        this._count++;
    }

    _isRound(head, absAngle) {
        const pathLength = this._len[head] - this._len[this._tail];
        // A circle of radius r drawn through `absAngle` radians has a path of r * angle.
        const diameter = 2 * pathLength / absAngle;
        if (diameter < this.minDiameter || diameter > this.maxDiameter)
            return false;

        let minX = Infinity;
        let maxX = -Infinity;
        let minY = Infinity;
        let maxY = -Infinity;
        for (let k = 0; k < this._count; k++) {
            const i = (this._tail + k) & MASK;
            const x = this._xs[i];
            const y = this._ys[i];
            if (x < minX) minX = x;
            if (x > maxX) maxX = x;
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;
        }
        const w = maxX - minX;
        const h = maxY - minY;
        const big = Math.max(w, h);
        const small = Math.min(w, h);
        // A drifting spiral or a long loop is wider than the circle its path implies.
        if (big > 1.6 * diameter)
            return false;
        if (small * this.maxAspect < big)
            return false;
        return true;
    }
}

/**
 * Shake to find: quick back-and-forth movement.
 *
 * A reversal is a sharp turn (more than about 110 degrees between consecutive steps)
 * that ends a stroke which was long and fast enough. Several reversals in a short
 * window make a shake. It stays "active" while reversals keep coming. Circles never
 * contain such sharp turns, so the two gestures do not confuse each other.
 */
export class ShakeDetector {
    constructor(options = {}) {
        this._rev = new Float64Array(8);
        this.configure(options);
        this.reset();
    }

    configure({
        reversals = 4,
        windowMs = 700,
        holdMs = 380,
        minStroke = 60,
        minSpeed = 0.45,
        minStep = 4,
        gapMs = 250,
        collinear = 0.7,
    } = {}) {
        this.collinear = collinear;
        this.reversals = Math.min(Math.max(reversals, 2), 8);
        this.windowMs = windowMs;
        this.holdMs = holdMs;
        this.minStroke = minStroke;
        this.minSpeed = minSpeed;
        this.minStep2 = minStep * minStep;
        this.gapMs = gapMs;
    }

    reset() {
        this._n = 0;
        this._has = false;
        this._hasVec = false;
        this._lastRev = -Infinity;
        this._active = false;
        this._hasStroke = false;
    }

    // True while the shake is going on at time t.
    isActive(t) {
        return this._active && t - this._lastRev <= this.holdMs;
    }

    // Returns true while the pointer is being shaken.
    push(t, x, y) {
        if (!this._has) {
            this._has = true;
            this._lx = x;
            this._ly = y;
            this._lt = t;
            this._sx = x;
            this._sy = y;
            this._st = t;
            return this.isActive(t);
        }

        const dx = x - this._lx;
        const dy = y - this._ly;
        const d2 = dx * dx + dy * dy;
        if (d2 < this.minStep2)
            return this.isActive(t);

        if (t - this._lt > this.gapMs || t < this._lt) {
            this._hasVec = false;
            this._sx = x;
            this._sy = y;
            this._st = t;
            this._lx = x;
            this._ly = y;
            this._lt = t;
            return false;
        }

        if (this._hasVec) {
            const dot = this._pvx * dx + this._pvy * dy;
            if (dot < 0) {
                // cos(angle) < -0.34, i.e. a turn of more than ~110 degrees.
                const norm = Math.sqrt((this._pvx * this._pvx + this._pvy * this._pvy) * d2);
                if (dot < -0.34 * norm) {
                    const sdx = this._lx - this._sx;
                    const sdy = this._ly - this._sy;
                    const len = Math.sqrt(sdx * sdx + sdy * sdy);
                    const dur = this._lt - this._st;
                    if (len >= this.minStroke && dur > 0 && len / dur >= this.minSpeed) {
                        // A shake goes back and forth along one line: this stroke must run
                        // against the previous one. The chords of a fast, coarsely sampled
                        // circle point in all directions and fail this.
                        const dotS = sdx * this._psx + sdy * this._psy;
                        if (!this._hasStroke || dotS <= -this.collinear * len * this._plen)
                            this._reversal(this._lt);
                        this._psx = sdx;
                        this._psy = sdy;
                        this._plen = len;
                        this._hasStroke = true;
                    } else {
                        this._hasStroke = false;
                    }
                    // The turning point starts the next stroke.
                    this._sx = this._lx;
                    this._sy = this._ly;
                    this._st = this._lt;
                }
            }
        }

        this._pvx = dx;
        this._pvy = dy;
        this._hasVec = true;
        this._lx = x;
        this._ly = y;
        this._lt = t;
        return this.isActive(t);
    }

    _reversal(t) {
        // Keep the last `reversals` reversal times in a tiny ring.
        const size = this._rev.length;
        this._rev[this._n % size] = t;
        this._n++;
        this._lastRev = t;

        // Active only while enough recent reversals are still inside the window.
        if (this._n < this.reversals) {
            this._active = false;
            return;
        }
        const oldest = this._rev[(this._n - this.reversals) % size];
        this._active = t - oldest <= this.windowMs;
    }
}

/**
 * Both recognisers behind one `push`. Throttles the input so a 1000 Hz mouse does
 * not cost more than a 125 Hz one.
 */
export class GestureEngine {
    constructor(options = {}) {
        this.shake = new ShakeDetector(options.shake);
        this.circle = new CircleDetector(options.circle);
        this.minDelta = options.minDelta ?? 6;
        this.shakeEnabled = true;
        this.circleEnabled = true;
        this._lastT = -Infinity;
    }

    reset() {
        this.shake.reset();
        this.circle.reset();
        this._lastT = -Infinity;
    }

    // Cheap pre-check, so callers can skip reading the coordinates.
    wants(t) {
        return t - this._lastT >= this.minDelta || t < this._lastT;
    }

    // Returns GESTURE_CIRCLES, GESTURE_SHAKE or GESTURE_NONE.
    push(t, x, y) {
        if (t < this._lastT)
            this.reset();
        this._lastT = t;

        // Both recognisers see every sample. A circle that is going round (more than
        // half of the turning needed) is never reported as a shake.
        let shaking = false;
        if (this.shakeEnabled)
            shaking = this.shake.push(t, x, y);

        if (this.circleEnabled && this.circle.push(t, x, y)) {
            this.shake.reset();
            return GESTURE_CIRCLES;
        }

        if (shaking && this.circle.progress < 0.5)
            return GESTURE_SHAKE;
        return GESTURE_NONE;
    }
}

/**
 * Shake options for a sensitivity (1 = hard to trigger, 10 = a light shake is enough)
 * and the logical width of the monitor. The stroke needed is a fraction of the screen,
 * but never more than 90 px: on a 4K monitor at scale 1 a hand shake is still some
 * 100 to 200 px wide.
 */
export function shakeOptionsFor(sensitivity, screenWidth) {
    const sens = Math.min(10, Math.max(1, sensitivity));
    return {
        reversals: sens >= 8 ? 3 : sens >= 5 ? 4 : 5,
        windowMs: 600 + sens * 40,
        minStroke: Math.min(90, Math.max(40, Math.round(screenWidth * (0.06 - 0.003 * sens)))),
    };
}
