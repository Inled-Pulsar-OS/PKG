// Pointer sampler for the Pulsar OS gestures (Draw to Search, Shake to find).
//
// Why not the stage's `captured-event`? On Wayland, while the pointer is over a client
// window (any app: Files, a browser, a terminal...), mutter hands the pointer events to
// that client and the shell stage never emits `captured-event` / `motion-event` for them
// (measured in GNOME Shell 51: 112 motion events on the empty desktop, 0 over a window,
// and not on window_group or uiGroup either). A recogniser driven by those events only
// works on the empty desktop.
//
// What does work everywhere is asking the compositor for the pointer (`global.get_pointer()`)
// and the idle monitor, which sees every input device whatever surface is under it:
//
//   * At rest nothing runs: no timer. A one-shot "user active" watch on the core idle
//     monitor is the only thing armed.
//   * The first input event fires the watch. A light timer (16 ms) then samples the
//     pointer and reports every position that changed.
//   * When the pointer has not moved for `restMs` the timer is removed and the watch is
//     armed again.
//
// So the cost is the same as before while the pointer rests (zero) and a few microseconds
// per 16 ms while it moves.

import GLib from 'gi://GLib';

export class PointerSampler {
    // onSample(timeMs, x, y, modifierMask) is called when the pointer moved or a
    // button/modifier changed. onRest() is called once when the pointer stops.
    constructor(onSample, onRest, { intervalMs = 16, restMs = 300 } = {}) {
        this._onSample = onSample;
        this._onRest = onRest;
        this._interval = intervalMs;
        this._rest = restMs;
        this._monitor = null;
        this._watch = 0;
        this._timer = 0;
        this._x = NaN;
        this._y = NaN;
        this._mods = 0;
        this._lastMove = 0;
    }

    get running() {
        return Boolean(this._timer);
    }

    start() {
        if (this._monitor)
            return;
        this._monitor = global.backend.get_core_idle_monitor();
        this._arm();
    }

    stop() {
        if (this._timer) {
            GLib.source_remove(this._timer);
            this._timer = 0;
        }
        if (this._watch && this._monitor) {
            try {
                this._monitor.remove_watch(this._watch);
            } catch (e) {}
        }
        this._watch = 0;
        this._monitor = null;
    }

    _arm() {
        if (this._watch || this._timer || !this._monitor)
            return;
        this._watch = this._monitor.add_user_active_watch(() => {
            this._watch = 0;
            this._wake();
        });
    }

    _wake() {
        const [x, y, mods] = global.get_pointer();
        this._x = x;
        this._y = y;
        this._mods = mods;
        this._lastMove = GLib.get_monotonic_time() / 1000;
        this._timer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, this._interval, () => this._tick());
    }

    _tick() {
        const now = GLib.get_monotonic_time() / 1000;
        const [x, y, mods] = global.get_pointer();
        if (x !== this._x || y !== this._y || mods !== this._mods) {
            this._x = x;
            this._y = y;
            this._mods = mods;
            this._lastMove = now;
            this._onSample(now, x, y, mods);
            return this._timer ? GLib.SOURCE_CONTINUE : GLib.SOURCE_REMOVE;
        }
        if (now - this._lastMove < this._rest)
            return GLib.SOURCE_CONTINUE;
        this._timer = 0;
        this._onRest();
        this._arm();
        return GLib.SOURCE_REMOVE;
    }
}
