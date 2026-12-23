// SPDX-License-Identifier: GPL-3.0-or-later
// Pulsar OS: the Shelf's FlyDrop tab. Lists the devices FlyDrop (es.pulsaros.FlyDrop) has found and sends them the
// Shelf's files or what is on the clipboard, without opening FlyDrop's own window.

import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import St from 'gi://St';

import {VERTICAL, iconSize} from '../compat.js';
import {icon, iconButton, label, pillButton} from '../widgets.js';

const NAME = 'es.pulsaros.FlyDrop';
const PATH = '/es/pulsaros/FlyDrop';
const IFACE = 'es.pulsaros.FlyDrop';
/** A look for devices that found none yet: the daemon announces itself and phones answer within this long. */
const SCAN_MS = 2500;
/** How long a "Sent" or an error stays in a row. */
const RESULT_MS = 6000;
/** Clipboard pictures are written here for FlyDrop to read; older ones go on the next send. */
const KEEP_IMAGES_S = 3600;

/** The icon for a LocalSend device type. */
function deviceGicon(type) {
    switch (type) {
    case 'mobile':
        return icon('isle-smartphone-symbolic');
    case 'tablet':
        return icon('isle-tablet-symbolic');
    default:
        return icon('isle-laptop-symbolic');
    }
}

/** What the clipboard holds, short, for a button's tooltip and the header: "Text", "Image", "2 files". */
export function describeClipboard(clip) {
    switch (clip?.kind) {
    case 'text':
        return 'Text';
    case 'image':
        return 'Image';
    case 'files':
        return clip.uris.length === 1 ? '1 file' : `${clip.uris.length} files`;
    default:
        return null;
    }
}

/** Calls a FlyDrop method over D-Bus; resolves to its result's unpacked values, rejects if FlyDrop is not there. */
function call(method, args = null, signature = null) {
    return new Promise((resolve, reject) => {
        Gio.DBus.session.call(NAME, PATH, IFACE, method, args ? new GLib.Variant(signature, args) : null, null,
            Gio.DBusCallFlags.NONE, 5000, null, (conn, result) => {
                try {
                    resolve(conn.call_finish(result).deepUnpack());
                } catch (e) {
                    reject(e);
                }
            });
    });
}

/**
 * The devices FlyDrop sees, each with buttons to send it the Shelf's files or the clipboard.
 * `getShelfPaths()` gives the files on the Shelf now; `readClipboard()` resolves to what the clipboard holds
 * ({kind: 'text'|'image'|'files'|'secret'|'empty', ...}, see ClipboardHistory.readCurrent).
 */
export const FlyDropView = GObject.registerClass(
class FlyDropView extends St.BoxLayout {
    _init({getShelfPaths, readClipboard}) {
        super._init({...VERTICAL, style_class: 'isle-flydrop', x_expand: true, y_expand: true, y_align: Clutter.ActorAlign.FILL});
        this._getShelfPaths = getShelfPaths;
        this._readClipboard = readClipboard;
        /** Devices by fingerprint, as FlyDrop gives them; their rows. */
        this._devices = new Map();
        this._rows = new Map();
        /** Sessions started here, by FlyDrop's session id, to put the result on the right row. */
        this._sessions = new Map();
        this._clip = null;
        this._state = 'loading';
        this._signalIds = [];
        this._watchId = 0;
        this._timeouts = new Set();
        this._shown = false;

        const header = new St.BoxLayout({style_class: 'isle-flydrop-header'});
        this._title = label('Send with FlyDrop', 'isle-flydrop-title', {x_expand: true});
        header.add_child(this._title);
        this._rescan = iconButton('isle-wifi-symbolic', 'isle-button-round isle-button-small', () => this._scan(true),
            {size: 13, accessibleName: 'Look for devices again'});
        header.add_child(this._rescan);
        this.add_child(header);

        this._scroll = new St.ScrollView({
            style_class: 'isle-flydrop-scroll',
            hscrollbar_policy: St.PolicyType.NEVER,
            vscrollbar_policy: St.PolicyType.EXTERNAL,
            x_expand: true,
            y_expand: true,
        });
        this._list = new St.BoxLayout({...VERTICAL, style_class: 'isle-flydrop-list', x_expand: true});
        this._scroll.set_child(this._list);
        this.add_child(this._scroll);

        // Loading, empty and error messages take the list's place.
        this._message = new St.BoxLayout({...VERTICAL, style_class: 'isle-flydrop-message', x_expand: true, y_expand: true,
            y_align: Clutter.ActorAlign.CENTER});
        this._messageText = label('', 'isle-flydrop-message-text', {x_align: Clutter.ActorAlign.CENTER});
        this._messageText.clutter_text.line_wrap = true;
        this._messageAction = pillButton('', 'isle-pill-small', () => this._onAction());
        this._messageAction.x_align = Clutter.ActorAlign.CENTER;
        this._message.add_child(this._messageText);
        this._message.add_child(this._messageAction);
        this.add_child(this._message);

        this.connect('destroy', () => this._release());
        this._render();
    }

    // Shown or hidden: FlyDrop is only asked while the tab is in view.

    /** The tab came into view. */
    activate() {
        if (this._shown)
            return;
        this._shown = true;
        // The name watch asks FlyDrop for its devices as soon as it sees it, or says it is not there.
        this._subscribe();
        this._refreshClipboard();
    }

    /** The tab went out of view. */
    deactivate() {
        this._shown = false;
        this._unsubscribe();
    }

    /** The Shelf's files or the clipboard changed while the tab is in view. */
    refreshPayload() {
        if (!this._shown)
            return;
        this._refreshClipboard();
        this._updateButtons();
    }

    _subscribe() {
        if (this._signalIds.length)
            return;
        const on = (signal, handler) => this._signalIds.push(Gio.DBus.session.signal_subscribe(
            NAME, IFACE, signal, PATH, null, Gio.DBusSignalFlags.NONE, (_c, _s, _p, _i, _n, params) => handler(params.deepUnpack())));
        on('DeviceFound', ([json]) => {
            try {
                const device = JSON.parse(json);
                this._devices.set(device.fingerprint, device);
                if (this._state === 'error' || this._state === 'loading')
                    this._state = 'list';
                this._render();
            } catch (e) {
                console.warn(`Isle: bad FlyDrop device: ${e.message}`);
            }
        });
        on('DeviceLost', ([fingerprint]) => {
            this._devices.delete(fingerprint);
            this._render();
        });
        on('TransferCompleted', ([session, success, message]) => this._onCompleted(session, success, message));
        // FlyDrop leaving or coming back.
        this._watchId = Gio.bus_watch_name(Gio.BusType.SESSION, NAME, Gio.BusNameWatcherFlags.NONE, () => this._refresh(), () => {
            this._devices.clear();
            this._state = 'error';
            this._render();
        });
    }

    _unsubscribe() {
        this._signalIds.splice(0).forEach(id => Gio.DBus.session.signal_unsubscribe(id));
        if (this._watchId) {
            Gio.bus_unwatch_name(this._watchId);
            this._watchId = 0;
        }
    }

    _release() {
        this._unsubscribe();
        this._shown = false;
        this._destroyed = true;
        this._timeouts.forEach(id => GLib.source_remove(id));
        this._timeouts.clear();
    }

    _later(ms, fn) {
        const id = GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => {
            this._timeouts.delete(id);
            if (!this._destroyed)
                fn();
            return GLib.SOURCE_REMOVE;
        });
        this._timeouts.add(id);
    }

    // Devices

    /** Asks FlyDrop for the devices it has found now. */
    async _refresh() {
        try {
            const [json] = await call('GetDiscoveredDevices');
            if (this._destroyed)
                return;
            const devices = JSON.parse(json);
            this._devices = new Map(devices.map(device => [device.fingerprint, device]));
            this._state = 'list';
            this._render();
            // None yet: ask the network once, then say there are none.
            if (!devices.length)
                this._scan(false);
        } catch (e) {
            if (this._destroyed)
                return;
            console.warn(`Isle: FlyDrop is not answering: ${e.message}`);
            this._state = 'error';
            this._render();
        }
    }

    /** Announces this computer so devices answer; `manual` is the user pressing the button. */
    async _scan(manual) {
        if (this._scanning)
            return;
        this._scanning = true;
        this._render();
        try {
            await call('TriggerScan');
        } catch (e) {
            this._scanning = false;
            this._state = 'error';
            this._render();
            return;
        }
        this._later(SCAN_MS, () => {
            this._scanning = false;
            if (manual)
                this._refresh();
            else
                this._render();
        });
    }

    async _refreshClipboard() {
        try {
            const clip = await this._readClipboard();
            if (this._destroyed)
                return;
            this._clip = clip;
            this._updateButtons();
        } catch (e) {
            console.warn(`Isle: could not read the clipboard: ${e.message}`);
        }
    }

    // Drawing

    _render() {
        const devices = [...this._devices.values()].sort((a, b) => a.alias.localeCompare(b.alias));
        const showList = this._state === 'list' && devices.length > 0;
        this._scroll.visible = showList;
        this._message.visible = !showList;
        this._rescan.reactive = !this._scanning;
        this._rescan.opacity = this._scanning ? 120 : 255;
        if (showList) {
            // Rows kept while the device stays (a button under the pointer is not rebuilt).
            for (const [fingerprint, row] of this._rows) {
                if (!this._devices.has(fingerprint)) {
                    row.actor.destroy();
                    this._rows.delete(fingerprint);
                }
            }
            for (const device of devices) {
                let row = this._rows.get(device.fingerprint);
                if (!row) {
                    row = this._buildRow(device);
                    this._rows.set(device.fingerprint, row);
                }
                row.device = device;
                row.name.text = device.alias;
                row.detail.text = [device.deviceModel, device.ip].filter(Boolean).join(' · ');
            }
            // Same order as the sort.
            devices.forEach((device, i) => this._list.set_child_at_index(this._rows.get(device.fingerprint).actor, i));
            this._updateButtons();
            return;
        }
        for (const row of this._rows.values())
            row.actor.destroy();
        this._rows.clear();
        let text, action = null;
        if (this._state === 'error') {
            text = 'FlyDrop is not running';
            action = 'Open FlyDrop';
        } else if (this._state === 'loading' || this._scanning) {
            text = 'Looking for devices…';
        } else {
            text = 'No devices found. Open FlyDrop (or LocalSend) on the other device, on the same Wi-Fi.';
            action = 'Look again';
        }
        this._messageText.text = text;
        this._messageAction.visible = action !== null;
        if (action)
            this._messageAction.label = action;
    }

    /** The message's button: start FlyDrop (its window opens, as an explicit fallback), or look again. */
    _onAction() {
        if (this._state === 'error') {
            call('OpenSend').then(() => this._refresh()).catch(e => console.warn(`Isle: FlyDrop did not open: ${e.message}`));
            return;
        }
        this._scan(true);
    }

    _buildRow(device) {
        const actor = new St.BoxLayout({style_class: 'isle-device-card isle-flydrop-row', x_expand: true});
        const tile = new St.Bin({style_class: 'isle-device-tile', y_align: Clutter.ActorAlign.CENTER,
            child: new St.Icon({gicon: deviceGicon(device.deviceType), icon_size: iconSize(16), style_class: 'isle-device-icon'})});
        actor.add_child(tile);
        const texts = new St.BoxLayout({...VERTICAL, style_class: 'isle-device-texts', x_expand: true, y_align: Clutter.ActorAlign.CENTER});
        const name = label('', 'isle-device-name', {x_align: Clutter.ActorAlign.START});
        const detail = label('', 'isle-device-none', {x_align: Clutter.ActorAlign.START});
        texts.add_child(name);
        texts.add_child(detail);
        actor.add_child(texts);

        const status = label('', 'isle-flydrop-status', {y_align: Clutter.ActorAlign.CENTER});
        status.hide();
        actor.add_child(status);
        const row = {actor, name, detail, status, device, busy: false};
        row.shelf = pillButton('Shelf', 'isle-pill-small', () => this._send(row, 'shelf'));
        row.clipboard = pillButton('Clipboard', 'isle-pill-small', () => this._send(row, 'clipboard'));
        actor.add_child(row.shelf);
        actor.add_child(row.clipboard);
        this._list.add_child(actor);
        return row;
    }

    /** Which buttons can send what: Shelf needs files on it, Clipboard needs something sendable. */
    _updateButtons() {
        const files = this._getShelfPaths().length;
        const clip = describeClipboard(this._clip);
        for (const row of this._rows.values()) {
            const shelfOk = files > 0 && !row.busy;
            const clipOk = clip !== null && !row.busy;
            row.shelf.label = files > 0 ? `Shelf · ${files}` : 'Shelf';
            row.clipboard.label = clip ? `Clipboard · ${clip}` : 'Clipboard';
            for (const [button, ok, why] of [
                [row.shelf, shelfOk, 'The Shelf has no files'],
                [row.clipboard, clipOk, this._clip?.kind === 'secret' ? 'A password is never sent' : 'The clipboard is empty']]) {
                button.reactive = ok;
                button.can_focus = ok;
                button.opacity = ok ? 255 : 90;
                button.accessible_description = ok ? '' : why;
            }
        }
    }

    // Sending

    /** `what` is 'shelf' or 'clipboard': hands it to FlyDrop for `row`'s device and follows the result. */
    async _send(row, what) {
        if (row.busy)
            return;
        row.busy = true;
        this._setStatus(row, 'Sending…', 'working');
        this._updateButtons();
        try {
            const session = what === 'shelf' ? await this._sendShelf(row.device) : await this._sendClipboard(row.device);
            if (this._destroyed)
                return;
            if (!session || session.startsWith('error')) {
                this._finish(row, false, session ? session.replace(/^error:\s*/, '') : 'FlyDrop did not start the transfer');
                return;
            }
            this._sessions.set(session, row);
            // FlyDrop reports the end with TransferCompleted; a transfer that never reports is given up on later.
            this._later(120 * 1000, () => {
                if (this._sessions.delete(session))
                    this._finish(row, false, 'No answer from the device');
            });
        } catch (e) {
            if (!this._destroyed)
                this._finish(row, false, e.message.includes('ServiceUnknown') ? 'FlyDrop is not running' : e.message);
        }
    }

    async _sendShelf(device) {
        const paths = this._getShelfPaths();
        if (!paths.length)
            throw new Error('The Shelf has no files');
        const [session] = await call('SendFiles', [device.ip, JSON.stringify(paths)], '(ss)');
        return session;
    }

    async _sendClipboard(device) {
        // Read again now: it may have changed since the tab opened.
        const clip = await this._readClipboard();
        if (this._destroyed)
            return null;
        this._clip = clip;
        switch (clip.kind) {
        case 'text': {
            const [session] = await call('SendText', [device.ip, clip.text], '(ss)');
            return session;
        }
        case 'files': {
            const paths = clip.uris.map(uri => Gio.File.new_for_uri(uri).get_path()).filter(Boolean);
            if (!paths.length)
                throw new Error('Those files are not on this computer');
            const [session] = await call('SendFiles', [device.ip, JSON.stringify(paths)], '(ss)');
            return session;
        }
        case 'image': {
            const path = this._saveImage(clip.bytes);
            const [session] = await call('SendFiles', [device.ip, JSON.stringify([path])], '(ss)');
            return session;
        }
        case 'secret':
            throw new Error('A password is never sent');
        default:
            throw new Error('The clipboard is empty');
        }
    }

    /** Writes a clipboard picture where FlyDrop can read it; pictures from earlier sends are cleaned up. */
    _saveImage(bytes) {
        const dir = GLib.build_filenamev([GLib.get_user_runtime_dir(), 'isle-flydrop']);
        GLib.mkdir_with_parents(dir, 0o700);
        const now = GLib.get_real_time() / 1e6;
        try {
            const enumerator = Gio.File.new_for_path(dir).enumerate_children('standard::name,time::modified', 0, null);
            for (let info = enumerator.next_file(null); info; info = enumerator.next_file(null)) {
                if (now - info.get_modification_date_time().to_unix() > KEEP_IMAGES_S)
                    enumerator.get_child(info).delete(null);
            }
        } catch (e) {
            console.warn(`Isle: could not clean ${dir}: ${e.message}`);
        }
        const stamp = GLib.DateTime.new_now_local().format('%Y%m%d-%H%M%S');
        const path = GLib.build_filenamev([dir, `clipboard-${stamp}.png`]);
        GLib.file_set_contents(path, bytes.get_data());
        return path;
    }

    _onCompleted(session, success, message) {
        const row = this._sessions.get(session);
        if (!row)
            return;
        this._sessions.delete(session);
        this._finish(row, success, message);
    }

    /** The row says how it went for a few seconds, then its buttons come back. */
    _finish(row, success, message) {
        row.busy = false;
        this._setStatus(row, success ? 'Sent' : (message || 'Not sent'), success ? 'ok' : 'error');
        this._updateButtons();
        this._later(RESULT_MS, () => this._setStatus(row, '', null));
    }

    _setStatus(row, text, kind) {
        for (const name of ['working', 'ok', 'error'])
            row.status.remove_style_class_name(`isle-flydrop-${name}`);
        row.status.text = text;
        row.status.visible = text !== '';
        if (kind)
            row.status.add_style_class_name(`isle-flydrop-${kind}`);
        // The buttons give way to the status while it shows.
        row.shelf.visible = row.clipboard.visible = text === '';
    }
});
