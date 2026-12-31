/**
 * Pulsar OS - Search Hub Launcher Extension (formerly Spotlight)
 * Adds the Search Hub icon to GNOME top panel that launches the native pulsaros-search-hub binary.
 * Automatically ensures Spotlight window is always on top (make_above), intercepts demands-attention,
 * and provides native Wayland keystroke injection (Paste) via Clutter VirtualInputDevice over D-Bus.
 * 
 * Compatible with GNOME 45-50 & Wayland.
 *
 * Window switcher D-Bus API (session bus):
 *   bus name    es.inled.PulsarosSpotlight.Windows
 *   object path /es/inled/PulsarosSpotlight/Windows
 *   interface   es.inled.PulsarosSpotlight.Windows
 *   ListWindows() -> a(ussss)  (id, title, wm_class, app_id, workspace); normal windows only,
 *                              workspace is the 0-based index as a string ("-1" if sticky)
 *   Activate(u id)             switch to the workspace and focus the window
 *   Close(u id)                politely ask the window to close (Meta.Window.delete)
 *   Unknown ids return the D-Bus error org.freedesktop.DBus.Error.InvalidArgs.
 */

import * as PanelMenu from 'resource:///org/gnome/shell/ui/panelMenu.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

import St from 'gi://St';
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';

const DBUS_NAME = 'org.gnome.Shell.Extensions.PulsarSpotlight';
const DBUS_PATH = '/org/gnome/Shell/Extensions/PulsarSpotlight';
const DBUS_NODE = Gio.DBusNodeInfo.new_for_xml(`
<node>
  <interface name="org.gnome.Shell.Extensions.PulsarSpotlight">
    <method name="Paste"/>
    <method name="ShowApplications"/>
    <method name="ToggleApplications"/>
  </interface>
</node>
`);
const DBUS_INFO = DBUS_NODE.lookup_interface(DBUS_NAME);

const WIN_NAME = 'es.inled.PulsarosSpotlight.Windows';
const WIN_PATH = '/es/inled/PulsarosSpotlight/Windows';
const WIN_INFO = Gio.DBusNodeInfo.new_for_xml(`
<node>
  <interface name="${WIN_NAME}">
    <method name="ListWindows"><arg type="a(ussss)" direction="out" name="windows"/></method>
    <method name="Activate"><arg type="u" direction="in" name="id"/></method>
    <method name="Close"><arg type="u" direction="in" name="id"/></method>
  </interface>
</node>
`).lookup_interface(WIN_NAME);

// The Rust binary runs this as a tiny D-Bus *server* of its own (see
// pulsaros-search-hub/src/control_service.rs) purely so the extension can report
// "a click landed outside your window" — the one thing the compositor can see that the
// app process can't. Direction is inverted from the other interfaces above, which the
// extension serves and the Rust binary calls into.
const CONTROL_NAME = 'es.inled.PulsarosSpotlight.Control';
const CONTROL_PATH = '/es/inled/PulsarosSpotlight/Control';
const CONTROL_INFO = Gio.DBusNodeInfo.new_for_xml(`
<node>
  <interface name="${CONTROL_NAME}">
    <method name="Hide"/>
    <method name="Copied"><arg type="s" direction="in" name="text"/></method>
    <method name="PointerMoved"><arg type="d" direction="in" name="x"/><arg type="d" direction="in" name="y"/></method>
    <method name="Shapes"><arg type="a(ddddd)" direction="out" name="shapes"/></method>
  </interface>
</node>
`).lookup_interface(CONTROL_NAME);

/**
 * Pure geometry: is point (px, py) outside rect {x, y, width, height}?
 * A point exactly on an edge counts as inside (not outside), so clicking the window's
 * border pixel never dismisses it. Exported on the module object below for reuse/testing.
 */
function isPointOutsideRect(px, py, rect) {
    return px < rect.x || px > rect.x + rect.width ||
           py < rect.y || py > rect.y + rect.height;
}

function _windowList() {
    return global.get_window_actors()
        .map(a => a.meta_window)
        .filter(w => w && w.get_window_type() === Meta.WindowType.NORMAL && !w.skip_taskbar);
}

function _windowId(w) {
    return Number(w.get_id());
}

/**
 * Returns the default Clutter seat across GNOME Shell versions.
 * Devuelve el seat por defecto de Clutter entre versiones de GNOME Shell.
 *
 * GNOME 45-50: Clutter.get_default_backend() / Meta.get_backend().
 * GNOME 51+:   the shell exposes the backend as global.backend.
 */
function _getDefaultSeat() {
    const seatOf = backend =>
        backend && typeof backend.get_default_seat === 'function'
            ? backend.get_default_seat()
            : null;

    let seat = null;

    try {
        seat = seatOf(global.backend);
    } catch (_) {}

    if (!seat) {
        try {
            if (typeof Clutter.get_default_backend === 'function')
                seat = seatOf(Clutter.get_default_backend());
        } catch (_) {}
    }

    if (!seat) {
        try {
            if (typeof Meta.get_backend === 'function')
                seat = seatOf(Meta.get_backend());
        } catch (_) {}
    }

    return seat;
}

const SpotlightLauncherButton = GObject.registerClass(
    { GTypeName: `SpotlightLauncherButton_${Date.now()}` },
    class SpotlightLauncherButton extends PanelMenu.Button {
    _init(extensionPath) {
        super._init(0.5, "Search Hub", true);
        
        let gicon = null;
        try {
            if (extensionPath) {
                let iconFile = Gio.File.new_for_path(extensionPath + '/icons/spotlight-symbolic.svg');
                if (iconFile.query_exists(null)) {
                    gicon = new Gio.FileIcon({ file: iconFile });
                }
            }
        } catch (e) {}

        this.icon = new St.Icon({
            gicon: gicon,
            icon_name: gicon ? null : 'system-search-symbolic',
            style_class: 'system-status-icon'
        });
        
        this.add_child(this.icon);
    }
});

export class PulsarosSpotlightLauncherExtension {
    constructor(extension) {
        this._extension = extension;
        this.path = extension.path;
    }

    enable() {
        this._button = new SpotlightLauncherButton(this.path);
        this._clickedId = 0;
        this._touchId = 0;
        this._windowCreatedId = 0;
        this._demandsAttentionId = 0;
        this._markedUrgentId = 0;
        this._virtualKeyboard = null;
        this._dbusRegistrationId = 0;
        this._nameId = 0;
        this._winRegistrationId = 0;
        this._winNameId = 0;
        this._capturedEventId = 0;
        this._restackedId = 0;
        this._spotlightSignals = new Map();
        this._recenterTimeoutId = 0;
        this._blurActors = [];
        this._shapeTimeoutId = 0;
        this._controlProxy = null;

        // Initialize virtual keyboard device for injecting keystrokes into any Wayland window
        try {
            // GNOME 51 / mutter 51 removed Clutter.get_default_backend() and
            // Meta.get_backend(). The supported way to reach the default seat is
            // now the shell's global.backend object. We keep the old fallbacks
            // (guarded) so the extension still works on GNOME 45-50.
            const seat = _getDefaultSeat();
            if (seat) {
                this._virtualKeyboard = seat.create_virtual_device(Clutter.InputDeviceType.KEYBOARD_DEVICE);
            }
        } catch (e) {
            console.error('[SpotlightLauncher] Failed to create virtual keyboard device:', e);
        }

        // Register D-Bus object on session bus for programmatic auto-pasting
        try {
            this._dbusRegistrationId = Gio.DBus.session.register_object(
                DBUS_PATH,
                DBUS_INFO,
                (connection, sender, objectPath, interfaceName, methodName, parameters, invocation) => {
                    if (methodName === 'Paste') {
                        this.Paste();
                        invocation.return_value(null);
                    } else if (methodName === 'ShowApplications' || methodName === 'ToggleApplications') {
                        this.ToggleApplications();
                        invocation.return_value(null);
                    }
                },
                null,
                null
            );
            this._nameId = Gio.bus_own_name(
                Gio.BusType.SESSION,
                DBUS_NAME,
                Gio.BusNameOwnerFlags.NONE,
                null,
                null,
                null
            );
        } catch (e) {
            console.error('[SpotlightLauncher] Failed to register D-Bus interface:', e);
        }
        
        // Window switcher interface (separate name so clients can probe it independently)
        try {
            this._winRegistrationId = Gio.DBus.session.register_object(
                WIN_PATH,
                WIN_INFO,
                (connection, sender, objectPath, interfaceName, methodName, parameters, invocation) => {
                    try {
                        if (methodName === 'ListWindows') {
                            const rows = _windowList().map(w => [
                                _windowId(w),
                                w.get_title() || '',
                                w.get_wm_class() || '',
                                (w.get_gtk_application_id && w.get_gtk_application_id()) ||
                                    (w.get_sandboxed_app_id && w.get_sandboxed_app_id()) || '',
                                String(w.get_workspace() ? w.get_workspace().index() : -1),
                            ]);
                            invocation.return_value(new GLib.Variant('(a(ussss))', [rows]));
                            return;
                        }
                        const [id] = parameters.deepUnpack();
                        const win = _windowList().find(w => _windowId(w) === id);
                        if (!win) {
                            invocation.return_dbus_error('org.freedesktop.DBus.Error.InvalidArgs', `No window ${id}`);
                            return;
                        }
                        if (methodName === 'Activate') {
                            const ws = win.get_workspace();
                            if (ws) ws.activate_with_focus(win, global.get_current_time());
                            else win.activate(global.get_current_time());
                        } else if (methodName === 'Close') {
                            win.delete(global.get_current_time());
                        } else {
                            invocation.return_dbus_error('org.freedesktop.DBus.Error.UnknownMethod', methodName);
                            return;
                        }
                        invocation.return_value(null);
                    } catch (e) {
                        console.error('[SpotlightLauncher] Windows API error:', e);
                        invocation.return_dbus_error('org.freedesktop.DBus.Error.Failed', String(e));
                    }
                },
                null,
                null
            );
            this._winNameId = Gio.bus_own_name(
                Gio.BusType.SESSION, WIN_NAME, Gio.BusNameOwnerFlags.NONE, null, null, null);
        } catch (e) {
            console.error('[SpotlightLauncher] Failed to register Windows D-Bus interface:', e);
        }

        // The launcher only sees the clipboard while focused, so report every copy to it.
        this._selection = global.display.get_selection();
        this._selectionId = this._selection.connect('owner-changed', (selection, type) => {
            if (type === Meta.SelectionType.SELECTION_CLIPBOARD) this._reportCopy();
        });

        // Connect mouse button press event (left click)
        this._clickedId = this._button.connect('button-press-event', (actor, event) => {
            if (event.get_button() === 1) {
                this._launchSpotlight();
                return Clutter.EVENT_STOP;
            }
            return Clutter.EVENT_PROPAGATE;
        });
        
        // Connect touch events for touchscreen support
        this._touchId = this._button.connect('touch-event', (actor, event) => {
            if (event.type() === Clutter.EventType.TOUCH_END) {
                this._launchSpotlight();
                return Clutter.EVENT_STOP;
            }
            return Clutter.EVENT_PROPAGATE;
        });
        
        // Listen to window creation to automatically raise Spotlight (pre-filtered to eliminate event loop overhead)
        this._windowCreatedId = global.display.connect('window-created', (display, win) => {
            if (this._isSpotlightWindow(win)) {
                GLib.idle_add(GLib.PRIORITY_DEFAULT, () => {
                    this._ensureSpotlightOnTop(win);
                    return GLib.SOURCE_REMOVE;
                });
            }
        });

        // Intercept demands-attention and marked-urgent to prevent "is ready" banner and focus immediately
        this._demandsAttentionId = global.display.connect('window-demands-attention', (display, win) => {
            if (this._isSpotlightWindow(win)) {
                this._ensureSpotlightOnTop(win);
            }
        });

        this._markedUrgentId = global.display.connect('window-marked-urgent', (display, win) => {
            if (this._isSpotlightWindow(win)) {
                this._ensureSpotlightOnTop(win);
            }
        });

        // Global click observer & keyboard shortcut fallback (<Super>space or <Ctrl>space):
        // Intercepts clicks outside spotlight to hide it, and captures space hotkeys directly
        // at the compositor level even if gsd-media-keys is absent.
        this._capturedEventId = global.stage.connect('captured-event', (actor, event) => {
            const res = this._onCapturedEvent(event);
            return res === Clutter.EVENT_STOP ? Clutter.EVENT_STOP : Clutter.EVENT_PROPAGATE;
        });

        // Add the button to the right box of the panel, next to the system menu (index 0)
        Main.panel.addToStatusArea('pulsaros-search-hub', this._button, 0, 'right');

        // The Rust process may already be alive (hidden) when this extension is
        // enabled, so it never passes through window-created. Adopt it when it
        // is mapped and whenever the stacking order changes.
        this._restackedId = global.display.connect('restacked', () => this._adoptSpotlightWindows());
        this._adoptSpotlightWindows();
    }
    
    disable() {
        if (this._button) {
            if (this._clickedId) {
                this._button.disconnect(this._clickedId);
                this._clickedId = 0;
            }
            if (this._touchId) {
                this._button.disconnect(this._touchId);
                this._touchId = 0;
            }
            this._button.destroy();
            this._button = null;
        }

        if (this._selectionId) {
            this._selection.disconnect(this._selectionId);
            this._selectionId = 0;
            this._selection = null;
        }

        if (this._capturedEventId) {
            global.stage.disconnect(this._capturedEventId);
            this._capturedEventId = 0;
        }

        if (this._restackedId) {
            global.display.disconnect(this._restackedId);
            this._restackedId = 0;
        }

        if (this._windowCreatedId) {
            global.display.disconnect(this._windowCreatedId);
            this._windowCreatedId = 0;
        }
        if (this._demandsAttentionId) {
            global.display.disconnect(this._demandsAttentionId);
            this._demandsAttentionId = 0;
        }
        if (this._markedUrgentId) {
            global.display.disconnect(this._markedUrgentId);
            this._markedUrgentId = 0;
        }

        if (this._dbusRegistrationId) {
            Gio.DBus.session.unregister_object(this._dbusRegistrationId);
            this._dbusRegistrationId = 0;
        }
        if (this._nameId) {
            Gio.bus_unown_name(this._nameId);
            this._nameId = 0;
        }

        if (this._winRegistrationId) {
            Gio.DBus.session.unregister_object(this._winRegistrationId);
            this._winRegistrationId = 0;
        }
        if (this._winNameId) {
            Gio.bus_unown_name(this._winNameId);
            this._winNameId = 0;
        }

        if (this._recenterTimeoutId) {
            GLib.source_remove(this._recenterTimeoutId);
            this._recenterTimeoutId = 0;
        }
        this._destroyShapeBlur();
        for (const [win, entry] of this._spotlightSignals) {
            try {
                entry.cleanups?.forEach(c => c());
                win.disconnect(entry.unmanagedId);
            } catch (e) { /* window already gone */ }
        }
        this._spotlightSignals.clear();
        this._virtualKeyboard = null;
    }

    _reportCopy() {
        const clipboard = St.Clipboard.get_default();
        // Password managers mark secrets with this type; they never enter the history.
        if (clipboard.get_mimetypes(St.ClipboardType.CLIPBOARD).includes('x-kde-passwordManagerHint')) return;
        clipboard.get_text(St.ClipboardType.CLIPBOARD, (_clipboard, text) => {
            if (!text) return;
            Gio.DBus.session.call(
                CONTROL_NAME, CONTROL_PATH, CONTROL_NAME, 'Copied',
                new GLib.Variant('(s)', [text]), null, Gio.DBusCallFlags.NO_AUTO_START, -1, null,
                (connection, res) => {
                    try { connection.call_finish(res); } catch (e) { /* binary not running */ }
                }
            );
        });
    }

    ToggleApplications() {
        GLib.idle_add(GLib.PRIORITY_DEFAULT, () => {
            try {
                if (Main.overview.isDummy) return GLib.SOURCE_REMOVE;
                if (Main.overview.visible) {
                    Main.overview.hide();
                } else {
                    Main.overview.showApps();
                }
            } catch (e) {
                console.error('[SpotlightLauncher] Error toggling applications overview:', e);
            }
            return GLib.SOURCE_REMOVE;
        });
    }

    ShowApplications() {
        this.ToggleApplications();
    }

    /**
     * D-Bus Method: Paste
     * Simulates native Wayland Ctrl+V keypress into active window using Mutter VirtualInputDevice.
     */
    Paste() {
        GLib.timeout_add(GLib.PRIORITY_DEFAULT, 80, () => {
            if (this._virtualKeyboard) {
                const time = global.get_current_time();
                this._virtualKeyboard.notify_keyval(time, Clutter.KEY_Control_L, Clutter.KeyState.PRESSED);
                this._virtualKeyboard.notify_keyval(time, Clutter.KEY_v, Clutter.KeyState.PRESSED);
                this._virtualKeyboard.notify_keyval(time, Clutter.KEY_v, Clutter.KeyState.RELEASED);
                this._virtualKeyboard.notify_keyval(time, Clutter.KEY_Control_L, Clutter.KeyState.RELEASED);
            }
            return GLib.SOURCE_REMOVE;
        });
    }

    /**
     * Handles every button press seen by the stage. Only acts while a Spotlight window is
     * currently on screen; checks the press point against that window's live frame rect
     * (never a cached one) and, if the point is outside, asks the Rust binary to hide —
     * routed through its one existing hide path (see control_service.rs / window.rs).
     */
    _onCapturedEvent(event) {
        if (event.type() === Clutter.EventType.KEY_PRESS) {
            const keyval = event.get_key_symbol();
            const state = event.get_state();
            const isSpace = (keyval === Clutter.KEY_space);
            const hasSuper = (state & Clutter.ModifierType.SUPER_MASK) !== 0;
            const hasCtrl = (state & Clutter.ModifierType.CONTROL_MASK) !== 0;
            if (isSpace && (hasSuper || hasCtrl)) {
                this._launchSpotlight();
                return Clutter.EVENT_STOP;
            }
        }

        if (event.type() === Clutter.EventType.MOTION) {
            this._reportPointer(event);
            return;
        }
        if (event.type() !== Clutter.EventType.BUTTON_PRESS) return;

        const win = this._findVisibleSpotlightWindow();
        if (!win) return;

        const rect = win.get_frame_rect();
        const [x, y] = event.get_coords();
        if (isPointOutsideRect(x, y, rect)) {
            this._requestHide();
        }
    }

    /**
     * Reports pointer motion anywhere on the screen to the Rust binary (global coordinates), so
     * the idle bar can reveal its mode buttons when the pointer moves over any app. Throttled to
     * one call per 50 ms and only while a Spotlight window is on screen.
     */
    _reportPointer(event) {
        const now = GLib.get_monotonic_time();
        if (this._lastPointerReport && now - this._lastPointerReport < 50000) return;
        if (!this._findVisibleSpotlightWindow()) return;
        this._lastPointerReport = now;
        const [x, y] = event.get_coords();
        try {
            Gio.DBus.session.call(
                CONTROL_NAME, CONTROL_PATH, CONTROL_NAME, 'PointerMoved',
                new GLib.Variant('(dd)', [x, y]), null, Gio.DBusCallFlags.NO_AUTO_START, -1, null,
                (connection, res) => {
                    try { connection.call_finish(res); } catch (e) { /* binary not running */ }
                }
            );
        } catch (e) {
            console.error('[SpotlightLauncher] Failed to report pointer:', e);
        }
    }

    _findVisibleSpotlightWindow() {
        try {
            const wins = global.display.get_tab_list(Meta.TabList.NORMAL, null);
            return wins.find(w => this._isSpotlightWindow(w) && !w.minimized) || null;
        } catch (e) {
            return null;
        }
    }

    /**
     * Fire-and-forget call into the Rust binary's `Hide` method (control_service.rs). The
     * Rust side re-checks `hide_on_focus_loss` / `--keep-open` itself, so this only needs to
     * report "a qualifying click happened" — it never decides whether to hide.
     */
    _requestHide() {
        try {
            Gio.DBus.session.call(
                CONTROL_NAME, CONTROL_PATH, CONTROL_NAME, 'Hide',
                null, null, Gio.DBusCallFlags.NONE, -1, null,
                (connection, res) => {
                    try {
                        connection.call_finish(res);
                    } catch (e) {
                        // Expected when the Rust binary isn't running or hasn't claimed the
                        // name yet; nothing to do.
                    }
                }
            );
        } catch (e) {
            console.error('[SpotlightLauncher] Failed to request hide:', e);
        }
    }

    _isSpotlightWindow(win) {
        if (!win || win.is_override_redirect()) return false;
        const appId = win.get_gtk_application_id ? win.get_gtk_application_id() : '';
        const wmClass = win.get_wm_class ? win.get_wm_class() : '';

        return appId === 'es.inled.pulsaros-search-hub' ||
               appId === 'com.inled.spotlight' || 
               appId === 'org.pulsaros.Spotlight' || 
               wmClass === 'pulsaros-search-hub' ||
               wmClass === 'spotlight-gtk';
    }

    // Per-shape backdrop blur. The app reports the pill and each round button as
    // separate rectangles; each blur actor is inset so its rectangular bounds stay
    // inside the rounded shape. That keeps the gap transparent and avoids square
    // corners/spikes, without blurring the whole window bounding box.

    _getControlProxy() {
        if (!this._controlProxy) {
            this._controlProxy = new Gio.DBusProxy({
                g_connection: Gio.DBus.session,
                g_name: CONTROL_NAME,
                g_object_path: CONTROL_PATH,
                g_interface_info: CONTROL_INFO,
            });
        }
        return this._controlProxy;
    }

    _fetchShapes() {
        try {
            const result = this._getControlProxy().call_sync(
                'Shapes', null, Gio.DBusCallFlags.NO_AUTO_START, 300, null);
            return result.deepUnpack()[0] ?? [];
        } catch (e) {
            return [];
        }
    }

    _destroyShapeBlur() {
        if (this._shapeTimeoutId) {
            GLib.source_remove(this._shapeTimeoutId);
            this._shapeTimeoutId = 0;
        }
        for (const actor of this._blurActors) {
            try { actor.destroy(); } catch (e) { /* already gone */ }
        }
        this._blurActors = [];
    }

    _startShapeBlur(win) {
        // Intentionally disabled: Spotlight is now a single rounded surface and uses
        // the normal compositor glass/blur. No extra shell-side blur actors.
        return;
        /* Des activates: per-shape blur actors are no longer created.
        if (this._shapeTimeoutId)
            return;
        this._shapeTimeoutId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 120, () => {
            try {
                if (!win || !win.mapped) {
                    this._destroyShapeBlur();
                    return GLib.SOURCE_REMOVE;
                }
                this._syncShapeBlur(win);
                return GLib.SOURCE_CONTINUE;
            } catch (e) {
                console.error('[SpotlightLauncher] shape blur failed:', e);
                this._destroyShapeBlur();
                return GLib.SOURCE_REMOVE;
            }
        });
    }

    _syncShapeBlur(win) {
        const shapes = this._fetchShapes().filter(s => s && s.length >= 5);
        const frame = win.get_frame_rect();
        if (!frame) {
            this._destroyShapeBlur();
            return;
        }
        const group = global.get_window_group();
        const winActor = win.get_compositor_private();
        const scale = St.ThemeContext.get_for_stage(global.stage).scale_factor;

        while (this._blurActors.length > shapes.length)
            this._blurActors.pop().destroy();
        while (this._blurActors.length < shapes.length) {
            const actor = new Clutter.Actor({ reactive: false });
            actor.add_effect(new Shell.BlurEffect({
                brightness: 1.06,
                radius: Math.round(22 * scale),
                mode: Shell.BlurMode.BACKGROUND,
            }));
            group.add_child(actor);
            this._blurActors.push(actor);
        }

        shapes.forEach((shape, i) => {
            const [x, y, width, height, inset] = shape;
            const actor = this._blurActors[i];
            const bw = Math.max(1, width - inset * 2);
            const bh = Math.max(1, height - inset * 2);
            actor.set_position(frame.x + Math.max(0, x) + inset,
                frame.y + Math.max(0, y) + inset);
            actor.set_size(bw, bh);
            if (winActor)
                group.set_child_below_sibling(actor, winActor);
        });
    }
        */
    }

    _ensureSpotlightOnTop(win) {
        if (this._isSpotlightWindow(win)) {
            try {
                win.make_above();
                win.stick();
                this._startShapeBlur(win);
                this._watchSpotlightSize(win);
                this._scheduleSpotlightRecenter(win);
                Main.activateWindow(win);
                win.activate(global.get_current_time());
            } catch (e) {
                console.error('[SpotlightLauncher] Error raising spotlight window:', e);
            }
        }
    }

    /**
     * Adopt Spotlight windows that were already mapped when the extension was
     * loaded (for example the long-lived --hidden process). It only watches
     * them; it never activates or raises a hidden window just because the
     * extension reloaded.
     */
    _adoptSpotlightWindows() {
        try {
            for (const actor of global.get_window_actors()) {
                const win = actor.meta_window;
                if (!this._isSpotlightWindow(win)) continue;
                this._startShapeBlur(win);
                if (this._watchSpotlightSize(win))
                    this._scheduleSpotlightRecenter(win);
            }
        } catch (e) {
            console.error('[SpotlightLauncher] Error adopting spotlight window:', e);
        }
    }

    /** Re-center the expanded panel once its grow/shrink animation has settled. */
    _watchSpotlightSize(win) {
        if (!win || this._spotlightSignals.has(win)) return false;
        const sizeId = win.connect('size-changed', () => this._scheduleSpotlightRecenter(win));
        const unmanagedId = win.connect('unmanaged', () => {
            try {
                win.disconnect(sizeId);
                win.disconnect(unmanagedId);
            } catch (e) { /* already disconnected */ }
            this._spotlightSignals.delete(win);
        });
        this._spotlightSignals.set(win, { sizeId, unmanagedId });
        return true;
    }

    _scheduleSpotlightRecenter(win) {
        if (this._recenterTimeoutId) GLib.source_remove(this._recenterTimeoutId);
        // Wait 180ms for GTK resize transition to complete before gliding to center
        this._recenterTimeoutId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 180, () => {
            this._recenterTimeoutId = 0;
            this._centerSpotlight(win);
            return GLib.SOURCE_REMOVE;
        });
    }

    _centerSpotlight(win) {
        if (!win || !this._isSpotlightWindow(win)) return;
        const rect = win.get_frame_rect();
        if (!rect || rect.width <= 0 || rect.height <= 0) return;
        // win.get_work_area_current_monitor() aborts the whole shell (mutter assertion on a null
        // logical monitor) when the window has no monitor yet, or while monitors are changing.
        // Seen as a session crash to SDDM on a ThinkPad when opening Spotlight.
        const monitor = win.get_monitor();
        if (monitor < 0 || monitor >= global.display.get_n_monitors()) return;
        const area = global.display.get_workspace_manager().get_active_workspace()
            .get_work_area_for_monitor(monitor);
        if (!area) return;

        this._watchSpotlightSize(win);

        const targetX = area.x + Math.max(0, Math.floor((area.width - rect.width) / 2));
        const targetY = area.y + Math.max(0, Math.floor((area.height - rect.height) / 2));

        if (rect.x === targetX && rect.y === targetY) return;

        const deltaX = rect.x - targetX;
        const deltaY = rect.y - targetY;

        const actor = win.get_compositor_private();
        if (actor) {
            actor.translation_x = deltaX;
            actor.translation_y = deltaY;

            win.move_frame(true, targetX, targetY);

            actor.remove_transition('translation_x');
            actor.remove_transition('translation_y');
            actor.ease({
                translation_x: 0,
                translation_y: 0,
                duration: 250,
                mode: Clutter.AnimationMode.EASE_OUT_CUBIC,
            });
        } else {
            win.move_frame(true, targetX, targetY);
        }
    }

    _launchSpotlight() {
        // If window is already present, raise and focus it immediately
        try {
            const wins = global.display.get_tab_list(Meta.TabList.NORMAL, null);
            for (const win of wins) {
                if (this._isSpotlightWindow(win)) {
                    this._ensureSpotlightOnTop(win);
                    return;
                }
            }
        } catch (e) {}

        const cmd = GLib.find_program_in_path('pulsaros-search-hub') ||
                    GLib.find_program_in_path('spotlight-python') ||
                    GLib.find_program_in_path('spotlight-gtk');
        if (!cmd) {
            console.error('[SpotlightLauncher] No spotlight binary found');
            return;
        }
        try {
            // Debian: the session-wide LD_LIBRARY_PATH=/usr/lib/gtk-jelly (patched GTK 4.24) makes the hub
            // (built against the stock GTK 4.18) abort in g_type_register_static, so the popup never opens.
            const isDebian = GLib.file_test('/etc/debian_version', GLib.FileTest.EXISTS);
            const prefix = isDebian ? '/usr/bin/env -u LD_LIBRARY_PATH ' : '';
            GLib.spawn_command_line_async(prefix + GLib.shell_quote(cmd));
        } catch (e) {
            console.error(`[SpotlightLauncher] Failed to launch ${cmd}:`, e);
        }
    }
}

export function crea(extension) {
    return new PulsarosSpotlightLauncherExtension(extension);
}
