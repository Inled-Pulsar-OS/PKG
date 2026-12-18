// Smooth fade-to-black used before session and power transitions.
// The overlay is placed on Main.uiGroup so it covers the panel, windows,
// modal dialogs and the Pulsar lock screen, on every monitor.

import St from 'gi://St';
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

const FADE_OUT_MS = 500;
const FADE_IN_MS = 350;
// Safety net: if the animation callback is lost, still perform the action.
const ACTION_FALLBACK_MS = FADE_OUT_MS + 150;
// If logout/reboot fails, or the machine stays awake after a suspend request,
// bring the desktop back instead of leaving a permanent black screen.
const SAFETY_TIMEOUT_SEC = 8;

class FadeToBlack {
	constructor() {
		this._actor = null;
		this._running = false;
		this._executed = false;
		this._keepBlack = false;
		this._safetyId = 0;
		this._actionId = 0;
		this._hidden = [];
		this._addedId = 0;
		this._stageAddedId = 0;
		this._blackedOut = false;
		this._guards = [];
		this._sleepId = Gio.DBus.system.signal_subscribe(
			'org.freedesktop.login1',
			'org.freedesktop.login1.Manager',
			'PrepareForSleep',
			'/org/freedesktop/login1',
			null,
			Gio.DBusSignalFlags.NONE,
			(_conn, _sender, _path, _iface, _signal, params) => {
				try {
					const args = typeof params.deepUnpack === 'function'
						? params.deepUnpack()
						: params.recursiveUnpack();
					// Resume: the request that triggered the fade has completed.
					if (args[0] === false)
						this.fadeBack();
				} catch (e) {
					// A malformed signal must never leave the screen black.
					this.fadeBack();
				}
			});
	}

	_bounds() {
		const monitors = Main.layoutManager?.monitors ?? [];
		if (monitors.length === 0) {
			return {
				x: 0,
				y: 0,
				width: global.stage?.width ?? global.screen_width ?? 1920,
				height: global.stage?.height ?? global.screen_height ?? 1080,
			};
		}

		let minX = monitors[0].x;
		let minY = monitors[0].y;
		let maxX = monitors[0].x + monitors[0].width;
		let maxY = monitors[0].y + monitors[0].height;
		for (const monitor of monitors.slice(1)) {
			minX = Math.min(minX, monitor.x);
			minY = Math.min(minY, monitor.y);
			maxX = Math.max(maxX, monitor.x + monitor.width);
			maxY = Math.max(maxY, monitor.y + monitor.height);
		}
		// A couple of pixels of overscan avoid hairline gaps on fractional layouts.
		return {x: minX - 2, y: minY - 2, width: maxX - minX + 4, height: maxY - minY + 4};
	}

	_ensureActor() {
		if (this._actor)
			return this._actor;

		this._actor = new St.Widget({
			// Inline style so the overlay is black even if the extension
			// stylesheet has not been (re)loaded yet.
			style: 'background-color: #000000;',
			style_class: 'pulsaros-fade-to-black',
			// Never swallow input: a stuck overlay must not freeze the desktop.
			reactive: false,
			visible: false,
			opacity: 0,
		});
		Main.uiGroup.add_child(this._actor);
		return this._actor;
	}

	_positionActor() {
		if (!this._actor)
			return;
		const bounds = this._bounds();
		this._actor.set_position(bounds.x, bounds.y);
		this._actor.set_size(bounds.width, bounds.height);
	}

	_clearTimers() {
		if (this._safetyId) {
			GLib.source_remove(this._safetyId);
			this._safetyId = 0;
		}
		if (this._actionId) {
			GLib.source_remove(this._actionId);
			this._actionId = 0;
		}
	}

	// Once the action is under way the black rectangle must be the ONLY thing on screen: anything the shell
	// (or another extension) shows or adds while it tears itself down, a lock screen, the desktop under a
	// re-created panel, a dock, would break the effect for the seconds the system takes to go down. So hide
	// everything else and keep the overlay on top of whatever gets added.
	_blackout() {
		if (this._blackedOut || !this._actor)
			return;
		this._blackedOut = true;
		this._hidden = [];
		this._guards = [];
		const hide = actor => {
			// The lock screen reacts to being hidden (it could read it as an unlock): it stays, under the overlay.
			if (!actor || actor === this._actor || actor.get_name?.() === 'pulsaros-lockscreen')
				return;
			if (actor.visible)
				this._hidden.push(actor);
			actor.hide();
			// While the shell tears itself down it re-shows things (the wallpaper group, panels...): keep them off.
			try {
				const id = actor.connect('notify::visible', () => {
					if (this._blackedOut && actor.visible)
						actor.hide();
				});
				this._guards.push([actor, id]);
			} catch (e) {}
		};
		try {
			// The overlay goes to the stage itself, above uiGroup, so it outlives the shell's own UI being torn down.
			const stage = global.stage;
			const parent = this._actor.get_parent();
			if (parent !== stage) {
				parent?.remove_child(this._actor);
				stage.add_child(this._actor);
			}
			stage.set_child_above_sibling(this._actor, null);
			for (const child of stage.get_children())
				if (child !== Main.uiGroup)
					hide(child);
			for (const child of Main.uiGroup.get_children())
				hide(child);
			this._addedId = Main.uiGroup.connect('child-added', (_g, child) => {
				try {
					hide(child);
					stage.set_child_above_sibling(this._actor, null);
				} catch (e) {}
			});
			this._stageAddedId = stage.connect('child-added', (_s, child) => {
				try {
					hide(child);
					stage.set_child_above_sibling(this._actor, null);
				} catch (e) {}
			});
		} catch (e) {
			console.error('[GlobalMenu] Blackout failed:', e);
		}
	}

	_unblackout() {
		this._blackedOut = false;
		if (this._addedId) {
			try { Main.uiGroup.disconnect(this._addedId); } catch (e) {}
			this._addedId = 0;
		}
		if (this._stageAddedId) {
			try { global.stage.disconnect(this._stageAddedId); } catch (e) {}
			this._stageAddedId = 0;
		}
		for (const [actor, id] of this._guards ?? []) {
			try { actor.disconnect(id); } catch (e) {}
		}
		this._guards = [];
		for (const actor of this._hidden) {
			try { actor.show(); } catch (e) {}
		}
		this._hidden = [];
	}

	_finish() {
		this._running = false;
		this._clearTimers();
	}

	// Fade the whole screen to black, then run the action (logout, suspend,
	// reboot, power off). Extra triggers while a transition is pending are
	// ignored so a double click cannot queue two destructive actions.
	run(callback, keepBlack = false) {
		if (this._running)
			return;
		this._running = true;
		this._executed = false;
		this._keepBlack = Boolean(keepBlack);

		const execute = () => {
			if (this._executed || !this._running)
				return;
			this._executed = true;
			this._blackout();
			if (this._actionId) {
				GLib.source_remove(this._actionId);
				this._actionId = 0;
			}
			try {
				if (callback)
					callback();
			} catch (e) {
				console.error('[GlobalMenu] Fade transition action failed:', e);
				this.fadeBack();
			}
		};

		// Schedule fallback and safety timers FIRST so a Clutter error can never block power/session actions.
		this._actionId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, ACTION_FALLBACK_MS, () => {
			this._actionId = 0;
			execute();
			return GLib.SOURCE_REMOVE;
		});

		if (!this._keepBlack) {
			this._safetyId = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, SAFETY_TIMEOUT_SEC, () => {
				this._safetyId = 0;
				this.fadeBack();
				return GLib.SOURCE_REMOVE;
			});
		}

		try {
			const actor = this._ensureActor();
			actor.remove_all_transitions();
			this._positionActor();
			actor.opacity = 0;
			actor.show();
			if (actor.get_parent() !== Main.uiGroup) {
				// (a previous blackout moved it to the stage)
				actor.get_parent()?.remove_child(actor);
				Main.uiGroup.add_child(actor);
			}
			Main.uiGroup.set_child_above_sibling(actor, null);

			actor.ease({
				opacity: 255,
				duration: FADE_OUT_MS,
				mode: Clutter.AnimationMode.EASE_IN_OUT_QUAD,
				onComplete: execute,
			});
			// Ensure first frame is scheduled in VMs/compositors where ease after show() needs a tick
			GLib.idle_add(GLib.PRIORITY_DEFAULT, () => {
				if (this._actor && this._running && !this._executed && this._actor.opacity === 0) {
					this._actor.ease({
						opacity: 255,
						duration: FADE_OUT_MS,
						mode: Clutter.AnimationMode.EASE_IN_OUT_QUAD,
						onComplete: execute,
					});
				}
				return GLib.SOURCE_REMOVE;
			});
		} catch (e) {
			console.error('[GlobalMenu] Fade animation failed, executing action directly:', e);
			execute();
		}
	}

	// Used after a resume or when the requested action did not take the system
	// down, so the desktop is never left behind a black rectangle.
	fadeBack() {
		if (!this._actor || !this._actor.visible) {
			this._finish();
			return;
		}
		this._finish();
		this._unblackout();
		this._actor.remove_all_transitions();
		this._positionActor();
		this._actor.ease({
			opacity: 0,
			duration: FADE_IN_MS,
			mode: Clutter.AnimationMode.EASE_OUT_QUAD,
			onComplete: () => {
				if (this._actor)
					this._actor.hide();
			},
		});
	}

	destroy(preserveIfActive = false) {
		this._finish();
		if (this._sleepId) {
			Gio.DBus.system.signal_unsubscribe(this._sleepId);
			this._sleepId = 0;
		}
		if (preserveIfActive && this._keepBlack && this._actor && this._actor.visible)
			return;
		if (this._actor) {
			this._actor.remove_all_transitions();
			this._actor.get_parent()?.remove_child(this._actor);
			this._actor.destroy();
			this._actor = null;
		}
	}
}

let instance = null;

export function fadeToBlack(callback, keepBlack = false) {
	if (!instance)
		instance = new FadeToBlack();
	instance.run(callback, keepBlack);
}

export function cancelFade() {
	if (!instance)
		return;
	// During logout/reboot/poweroff, GNOME Shell calls disable() before the
	// compositor actually exits. Keep the black overlay intact so the desktop
	// never flashes right before Plymouth or SDDM takes over.
	instance.destroy(true);
	if (!instance._keepBlack || !instance._actor)
		instance = null;
}
