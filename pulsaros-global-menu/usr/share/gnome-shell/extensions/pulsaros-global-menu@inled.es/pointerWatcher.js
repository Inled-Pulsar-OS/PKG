import Clutter from 'gi://Clutter';
import GLib from 'gi://GLib';

// Pointer position watcher. The pointer is polled, not listened to: while a menu
// or a drag holds a grab the motion events stop reaching the stage, and the
// callbacks would freeze. But an idle pointer must not keep the shell awake, so
// the poll runs fast (FAST_MS) while the pointer moves and backs off to SLOW_MS
// after IDLE_TICKS ticks without movement. A motion event that does reach the
// stage brings the fast poll back at once, so the slow poll only has to cover
// the grabbed case.
const FAST_MS = 40;
const SLOW_MS = 250;
const IDLE_TICKS = 12;

class PointerWatch {
    constructor(watcher, interval, callback) {
        this.watcher = watcher;
        this.interval = interval;
        this.callback = callback;
        this.paused = false;
    }

    remove() {
        this.watcher._removeWatch(this);
    }
}

class PointerWatcher {
    constructor() {
        this._watches = [];
        this._idleId = 0;
        this._lastX = -1;
        this._lastY = -1;
        this._quietTicks = 0;
        this._slow = false;
        this._motionId = 0;
    }

    addWatch(interval, callback) {
        const watch = new PointerWatch(this, interval, callback);
        this._watches.push(watch);
        this._updateTimer();
        return watch;
    }

    _removeWatch(watch) {
        const idx = this._watches.indexOf(watch);
        if (idx !== -1) {
            this._watches.splice(idx, 1);
            this._updateTimer();
        }
    }

    _tick() {
        let moved = false;
        try {
            const [x, y] = global.get_pointer();
            if (x !== this._lastX || y !== this._lastY) {
                moved = true;
                this._lastX = x;
                this._lastY = y;
                for (const watch of [...this._watches]) {
                    if (!watch.paused) {
                        try {
                            watch.callback(x, y);
                        } catch (e) {
                            console.error('[PointerWatcher] callback error:', e);
                        }
                    }
                }
            }
        } catch (e) {}
        return moved;
    }

    _schedule(ms) {
        this._idleId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => {
            this._idleId = 0;
            if (this._watches.length === 0)
                return GLib.SOURCE_REMOVE;
            this._quietTicks = this._tick() ? 0 : this._quietTicks + 1;
            this._slow = this._quietTicks >= IDLE_TICKS;
            this._schedule(this._slow ? SLOW_MS : FAST_MS);
            return GLib.SOURCE_REMOVE;
        });
    }

    // A motion event reached the stage: leave the slow poll right away.
    _wake() {
        if (!this._slow || this._watches.length === 0)
            return;
        this._slow = false;
        this._quietTicks = 0;
        if (this._idleId) {
            GLib.source_remove(this._idleId);
            this._idleId = 0;
        }
        this._schedule(FAST_MS);
    }

    _updateTimer() {
        if (this._watches.length > 0 && !this._idleId) {
            this._quietTicks = 0;
            this._slow = false;
            if (!this._motionId) {
                try {
                    this._motionId = global.stage.connect('captured-event', (_stage, event) => {
                        if (event.type() === Clutter.EventType.MOTION)
                            this._wake();
                        return Clutter.EVENT_PROPAGATE;
                    });
                } catch (e) {}
            }
            this._schedule(FAST_MS);
        } else if (this._watches.length === 0) {
            if (this._idleId) {
                GLib.source_remove(this._idleId);
                this._idleId = 0;
            }
            if (this._motionId) {
                try { global.stage.disconnect(this._motionId); } catch (e) {}
                this._motionId = 0;
            }
        }
    }
}

let _pointerWatcherInstance = null;
export function getPointerWatcher() {
    if (!_pointerWatcherInstance)
        _pointerWatcherInstance = new PointerWatcher();
    return _pointerWatcherInstance;
}
