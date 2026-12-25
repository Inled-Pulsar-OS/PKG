// Shake to find: draws a bigger copy of the pointer while it is being shaken.
//
// Same technique GNOME's own magnifier uses for its mouse sprite: the cursor texture
// comes from Meta.CursorTracker and is painted by a Clutter actor that follows the
// pointer. The real cursor is hidden only while the copy is shown, and it is always
// shown again (hide(), destroy() and the extension's disable() all release it).
//
// Nothing here runs while the effect is not showing: no timers, no signal handlers.

import Clutter from 'gi://Clutter';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Meta from 'gi://Meta';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';

const GROW_MS = 230;
const SHRINK_MS = 300;
const CHECK_MS = 120;

const SpriteContent = GObject.registerClass({
    Implements: [Clutter.Content],
}, class SpriteContent extends GObject.Object {
    _init() {
        super._init();
        this._texture = null;
        this._scale = 1;
        this._monitorScale = 1;
    }

    vfunc_get_preferred_size() {
        if (!this._texture)
            return [false, 0, 0];
        return [true, this._texture.get_width() / this._scale, this._texture.get_height() / this._scale];
    }

    vfunc_paint_content(actor, node, _paintContext) {
        if (!this._texture)
            return;
        const [minFilter, magFilter] = actor.get_content_scaling_filters();
        const textureNode = new Clutter.TextureNode(this._texture, null, minFilter, magFilter);
        textureNode.set_name('PulsarCursorFinder');
        node.add_child(textureNode);
        textureNode.add_rectangle(actor.get_content_box());
    }

    // Size of the sprite in logical pixels (0, 0 until there is a texture).
    logicalSize() {
        if (!this._texture)
            return [0, 0];
        return [this._texture.get_width() / this._scale, this._texture.get_height() / this._scale];
    }

    _recomputeScale() {
        let guess = 1;
        if (this._texture) {
            // The same guess the magnifier makes about the sprite scale.
            const avg = (this._texture.get_width() + this._texture.get_height()) / 2;
            guess = Math.max(1, Math.floor(avg / Meta.prefs_get_cursor_size() + .1));
        }
        const scale = guess / this._monitorScale;
        if (scale === this._scale)
            return false;
        this._scale = scale;
        return true;
    }

    set monitorScale(value) {
        this._monitorScale = value;
        if (this._recomputeScale())
            this.invalidate_size();
    }

    set texture(texture) {
        if (this._texture === texture)
            return;
        const old = this._texture;
        this._texture = texture;
        this.invalidate();
        if (!old || !texture || old.get_width() !== texture.get_width() ||
            old.get_height() !== texture.get_height()) {
            this._recomputeScale();
            this.invalidate_size();
        }
    }
});

export class CursorFinder {
    // `isShaking()` must say whether the shake is still going on; it is asked a few
    // times per second while the effect shows, so the pointer can be given back.
    constructor(isShaking) {
        this._isShaking = isShaking;
        this._tracker = null;
        this._actor = null;
        this._content = null;
        this._inhibited = false;
        this._cursorChangedId = 0;
        this._timeoutId = 0;
        this._showing = false;
        this.factor = 3;
    }

    get showing() {
        return this._showing;
    }

    // Visible at all, including while it shrinks back.
    get visible() {
        return Boolean(this._actor?.visible);
    }

    // Is the machinery available on this shell? Probed once, lazily.
    _ensure() {
        if (this._actor)
            return true;
        try {
            this._tracker = global.backend.get_cursor_tracker?.() ??
                Meta.CursorTracker.get_for_display(global.display);
            if (!this._tracker)
                return false;
            this._content = new SpriteContent();
            this._actor = new Clutter.Actor({
                request_mode: Clutter.RequestMode.CONTENT_SIZE,
                reactive: false,
                visible: false,
            });
            this._actor.content = this._content;
            Main.layoutManager.uiGroup.add_child(this._actor);
            return true;
        } catch (e) {
            console.warn(`[Draw to Search] shake to find is not available: ${e.message}`);
            this._actor?.destroy();
            this._actor = null;
            this._content = null;
            return false;
        }
    }

    _hideRealCursor(hide) {
        if (hide === this._inhibited || !this._tracker)
            return;
        this._inhibited = hide;
        try {
            if (typeof this._tracker.inhibit_cursor_visibility === 'function') {
                if (hide)
                    this._tracker.inhibit_cursor_visibility();
                else
                    this._tracker.uninhibit_cursor_visibility();
            } else {
                this._tracker.set_pointer_visible(!hide);
            }
        } catch (e) {
            this._inhibited = false;
        }
    }

    _updateSprite() {
        const sprite = this._tracker.get_sprite();
        if (!sprite) {
            this._actor.hide();
            return;
        }
        this._content.texture = sprite;
        const monitor = global.display.get_current_monitor();
        this._content.monitorScale = global.display.get_monitor_scale(monitor);
        // Size it explicitly: the allocation of a new actor is not there yet, and the
        // pivot below needs the size.
        const [w, h] = this._content.logicalSize();
        this._actor.set_size(w, h);
        this._actor.show();
        this._place(this._lastX, this._lastY);
    }

    _place(x, y) {
        const [hotX, hotY] = this._tracker.get_hot();
        const [w, h] = this._content.logicalSize();
        if (!w || !h)
            return;
        this._actor.set_pivot_point(hotX / w, hotY / h);
        this._actor.set_position(x - hotX, y - hotY);
    }

    // Called with every pointer position while the shake goes on.
    follow(x, y) {
        this._lastX = x;
        this._lastY = y;
        if (this._actor?.visible)
            this._place(x, y);
    }

    show(x, y, factor) {
        if (this._showing || !this._ensure())
            return;
        this.factor = factor;
        this._lastX = x;
        this._lastY = y;
        this._showing = true;

        if (!this._cursorChangedId)
            this._cursorChangedId = this._tracker.connect('cursor-changed', () => this._updateSprite());
        this._updateSprite();
        this._hideRealCursor(true);

        this._actor.remove_all_transitions();
        this._actor.set({scale_x: 1, scale_y: 1, opacity: 255});
        this._actor.ease({
            scale_x: factor,
            scale_y: factor,
            duration: GROW_MS,
            mode: Clutter.AnimationMode.EASE_OUT_BACK,
        });

        this._timeoutId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, CHECK_MS, () => {
            if (!this._showing) {
                this._timeoutId = 0;
                return GLib.SOURCE_REMOVE;
            }
            if (this._isShaking())
                return GLib.SOURCE_CONTINUE;
            this._timeoutId = 0;
            this.hide();
            return GLib.SOURCE_REMOVE;
        });
    }

    // Back to normal size, then the real cursor returns.
    hide(immediately = false) {
        if (!this._showing)
            return;
        this._showing = false;

        if (this._timeoutId) {
            GLib.source_remove(this._timeoutId);
            this._timeoutId = 0;
        }

        const finish = () => {
            if (this._showing)
                return; // shown again meanwhile
            if (this._cursorChangedId && this._tracker) {
                this._tracker.disconnect(this._cursorChangedId);
                this._cursorChangedId = 0;
            }
            this._hideRealCursor(false);
            this._actor?.hide();
        };

        if (immediately || !this._actor) {
            this._actor?.remove_all_transitions();
            finish();
            return;
        }

        this._actor.remove_all_transitions();
        this._actor.ease({
            scale_x: 1,
            scale_y: 1,
            duration: SHRINK_MS,
            mode: Clutter.AnimationMode.EASE_IN_OUT_CUBIC,
            onStopped: finish,
        });
    }

    destroy() {
        this.hide(true);
        if (this._cursorChangedId && this._tracker) {
            this._tracker.disconnect(this._cursorChangedId);
            this._cursorChangedId = 0;
        }
        this._hideRealCursor(false);
        this._actor?.destroy();
        this._actor = null;
        this._content = null;
        this._tracker = null;
    }
}
