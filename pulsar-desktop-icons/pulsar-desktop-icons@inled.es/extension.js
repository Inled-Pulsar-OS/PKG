/**
 * Pulsar Desktop Icons - macOS Finder-style desktop for Pulsar OS
 *
 * In-process desktop icon manager attached to Main.layoutManager._backgroundGroup
 * (above the wallpaper, below every window).
 *
 * - Real previews (images, videos, PDF, office documents, audio covers) from the
 *   freedesktop thumbnail cache; missing ones are generated asynchronously with
 *   `pulsar-thumbnailer` (fallbacks: ffmpegthumbnailer, gdk-pixbuf-thumbnailer,
 *   the image itself, the themed icon).
 * - macOS look: top-right grid, label with 2 lines + middle ellipsis, translucent
 *   icon highlight + accent coloured label pill, rubber band, Cmd/Ctrl/Shift
 *   selection, type-to-select, arrow keys, inline rename, Trash and external
 *   volumes on the desktop, Sort By / Clean Up / View Options.
 *
 * Pure logic (grid, sorting, labels, queue ...) lives in logic.js (unit tested).
 * Settings: ~/.config/pulsar/desktop-settings.json
 * Positions: ~/.config/pulsar/desktop-layout.json (per file name, right-anchored)
 */

import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Clutter from 'gi://Clutter';
import St from 'gi://St';
import GdkPixbuf from 'gi://GdkPixbuf';
import Cogl from 'gi://Cogl';
import Meta from 'gi://Meta';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';
import * as Slider from 'resource:///org/gnome/shell/ui/slider.js';
import * as ModalDialog from 'resource:///org/gnome/shell/ui/modalDialog.js';
import {Extension, gettext as _, ngettext} from 'resource:///org/gnome/shell/extensions/extension.js';

import * as L from './logic.js';

const DRAG_THRESHOLD = 6;
const THUMB_SIZE = 256;
const THUMB_CONCURRENCY = 2;
const THUMB_TIMEOUT_MS = 30000;
const AREA_MARGIN = 8;
const TRASH_ID = 'trash:///';

const FILE_ATTRS = [
    'standard::name', 'standard::display-name', 'standard::icon', 'standard::type',
    'standard::content-type', 'standard::size',
    'time::modified', 'time::created', 'time::changed',
    'thumbnail::path', 'thumbnail::is-valid', 'thumbnail::failed',
].join(',');

const MOD_COMMAND = Clutter.ModifierType.CONTROL_MASK | Clutter.ModifierType.META_MASK;

/* ------------------------------------------------------------------ */
/* small async helpers                                                 */
/* ------------------------------------------------------------------ */

function loadPixbuf(path, w, h, cancellable) {
    return new Promise((resolve, reject) => {
        Gio.File.new_for_path(path).read_async(GLib.PRIORITY_LOW, cancellable, (f, res) => {
            let stream;
            try {
                stream = f.read_finish(res);
            } catch (e) {
                reject(e);
                return;
            }
            GdkPixbuf.Pixbuf.new_from_stream_at_scale_async(stream, w, h, true, cancellable, (_o, r2) => {
                try {
                    resolve(GdkPixbuf.Pixbuf.new_from_stream_finish(r2));
                } catch (e) {
                    reject(e);
                }
                stream.close_async(GLib.PRIORITY_LOW, null, (s, r3) => {
                    try { s.close_finish(r3); } catch (e) { /* ignore */ }
                });
            });
        });
    });
}

function infoUint64(info, attr) {
    return info.has_attribute(attr) ? Number(info.get_attribute_uint64(attr)) : 0;
}

export default class PulsarDesktopIconsExtension extends Extension {
    /* ============================================================== */
    /* lifecycle                                                       */
    /* ============================================================== */

    enable() {
        this._items = new Map();           // id -> item
        this._selected = new Set();
        this._anchorId = null;
        this._signals = [];                // {obj, id}
        this._timeouts = new Set();
        this._procs = new Set();
        this._failedThumbs = new Set();
        this._cancellable = new Gio.Cancellable();
        this._settings = this._loadSettings();
        this._positions = this._loadPositions();
        this._desktopDir = this._resolveDesktopDir();
        this._press = null;
        this._band = null;
        this._renaming = null;
        this._typeBuffer = '';
        this._pendingRename = null;
        this._refreshing = false;
        this._refreshAgain = false;
        this._trashFull = false;
        this._accent = L.accentColor('blue');

        this._queue = new L.ThumbnailQueue(THUMB_CONCURRENCY, (payload, cancelled) =>
            this._generateThumbnail(payload, cancelled));

        this._container = new St.Widget({
            name: 'pulsar-desktop-icons-container',
            style_class: 'pulsar-desktop-container',
            reactive: true,
            can_focus: true,
            layout_manager: new Clutter.FixedLayout(),
        });
        this._container.connect('button-press-event', (_a, ev) => this._onContainerPress(ev));
        this._container.connect('key-press-event', (_a, ev) => this._onKeyPress(ev));

        const bg = Main.layoutManager?._backgroundGroup;
        if (bg) {
            bg.add_child(this._container);
            this._restack();
            // Other extensions add their own actors to the same group later (e.g. the Liquid Glass desktop widgets).
            // Our container covers the whole monitor and is reactive, so it must never end up above them.
            this._connect(bg, 'child-added', (_g, actor) => {
                if (actor !== this._container) this._restack();
            });
        }
        this._updateContainerGeometry();

        this._watchAccent();
        this._monitorDesktop();
        this._monitorVolumes();
        this._monitorTrash();

        this._connect(Main.layoutManager, 'monitors-changed', () => this._onMonitorsChanged());
        this._connect(global.display, 'workareas-changed', () => this._onMonitorsChanged());

        this._refreshFiles();
    }

    disable() {
        this._flushSave();
        this._closeMenu();
        this._endPress();
        this._endBand();
        this._cancelRename();

        if (this._dialog) {
            try { this._dialog.destroy(); } catch (e) { /* ignore */ }
            this._dialog = null;
        }

        this._cancellable?.cancel();
        this._cancellable = null;
        this._queue?.destroy();
        this._queue = null;
        for (const p of this._procs) {
            try { p.force_exit(); } catch (e) { /* ignore */ }
        }
        this._procs = null;

        for (const id of this._timeouts) GLib.source_remove(id);
        this._timeouts = null;

        for (const s of this._signals) {
            try { s.obj.disconnect(s.id); } catch (e) { /* ignore */ }
        }
        this._signals = null;

        for (const m of [this._fileMonitor, this._trashMonitor]) {
            try { m?.cancel(); } catch (e) { /* ignore */ }
        }
        this._fileMonitor = null;
        this._trashMonitor = null;
        this._volumeMonitor = null;
        this._ifaceSettings = null;

        for (const item of this._items.values()) this._destroyActors(item);
        this._items = null;

        this._container?.destroy();
        this._container = null;
        this._menuManager = null;

        this._selected = null;
        this._positions = null;
        this._settings = null;
        this._failedThumbs = null;
    }

    _connect(obj, name, cb) {
        if (!obj) return;
        this._signals.push({obj, id: obj.connect(name, cb)});
    }

    _addTimeout(ms, fn) {
        const id = GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => {
            this._timeouts?.delete(id);
            fn();
            return GLib.SOURCE_REMOVE;
        });
        this._timeouts.add(id);
        return id;
    }

    _clearTimeout(id) {
        if (id && this._timeouts?.delete(id))
            GLib.source_remove(id);
        return 0;
    }

    /* ============================================================== */
    /* settings / persistence                                          */
    /* ============================================================== */

    _configPath(name) {
        const dir = GLib.build_filenamev([GLib.get_user_config_dir(), 'pulsar']);
        GLib.mkdir_with_parents(dir, 0o755);
        return GLib.build_filenamev([dir, name]);
    }

    _readJson(name) {
        try {
            const path = this._configPath(name);
            if (GLib.file_test(path, GLib.FileTest.EXISTS)) {
                const [ok, content] = GLib.file_get_contents(path);
                if (ok) return JSON.parse(new TextDecoder().decode(content));
            }
        } catch (e) { /* corrupt file: use defaults */ }
        return null;
    }

    _writeJson(name, data) {
        try {
            GLib.file_set_contents(this._configPath(name), new TextEncoder().encode(JSON.stringify(data, null, 2)));
        } catch (e) {
            console.warn(`[pulsar-desktop-icons] cannot save ${name}: ${e}`);
        }
    }

    _loadSettings() {
        return L.sanitizeSettings(this._readJson('desktop-settings.json'));
    }

    _loadPositions() {
        return L.sanitizePositions(this._readJson('desktop-layout.json'));
    }

    _saveSoon() {
        this._saveTimeout = this._clearTimeout(this._saveTimeout);
        this._saveTimeout = this._addTimeout(400, () => {
            this._saveTimeout = 0;
            this._flushSave();
        });
    }

    _flushSave() {
        if (!this._positions) return;
        this._saveTimeout = this._clearTimeout(this._saveTimeout);
        this._writeJson('desktop-layout.json', this._positions);
        this._writeJson('desktop-settings.json', this._settings);
    }

    /* ============================================================== */
    /* desktop directory / monitors                                    */
    /* ============================================================== */

    _resolveDesktopDir() {
        let dir = GLib.get_user_special_dir(GLib.UserDirectory.DIRECTORY_DESKTOP);
        if (!dir || !GLib.file_test(dir, GLib.FileTest.IS_DIR)) {
            const home = GLib.get_home_dir();
            for (const cand of ['Escritorio', 'Desktop', 'Bureau', 'Schreibtisch', 'Área de Trabalho']) {
                const p = GLib.build_filenamev([home, cand]);
                if (GLib.file_test(p, GLib.FileTest.IS_DIR)) {
                    dir = p;
                    break;
                }
            }
        }
        if (!dir)
            dir = GLib.build_filenamev([GLib.get_home_dir(), 'Desktop']);

        // Localized desktop but no ~/Desktop: make ~/Desktop point to it.
        const defaultDesk = GLib.build_filenamev([GLib.get_home_dir(), 'Desktop']);
        if (dir !== defaultDesk && !GLib.file_test(defaultDesk, GLib.FileTest.EXISTS)) {
            try {
                Gio.File.new_for_path(defaultDesk).make_symbolic_link(dir, null);
            } catch (e) { /* ignore */ }
        }
        return dir;
    }

    _monitorRect() {
        return Main.layoutManager.primaryMonitor ?? {x: 0, y: 0, width: 1920, height: 1080};
    }

    _updateContainerGeometry() {
        const m = this._monitorRect();
        this._container.set_position(m.x, m.y);
        this._container.set_size(m.width, m.height);
    }

    _geom() {
        const m = this._monitorRect();
        let wa = {x: m.x, y: m.y, width: m.width, height: m.height};
        try {
            const idx = Main.layoutManager.primaryIndex;
            wa = Main.layoutManager.getWorkAreaForMonitor(idx) ?? wa;
        } catch (e) { /* use full monitor */ }
        const cs = L.cellSize(this._settings.iconSize, this._settings.textSize);
        return {
            areaX: wa.x - m.x + AREA_MARGIN,
            areaY: wa.y - m.y + AREA_MARGIN,
            areaW: wa.width - 2 * AREA_MARGIN,
            areaH: wa.height - 2 * AREA_MARGIN,
            cellW: cs.w,
            cellH: cs.h,
            spacing: this._settings.gridSpacing,
        };
    }

    _onMonitorsChanged() {
        if (!this._container) return;
        this._updateContainerGeometry();
        this._layout();
    }

    _scale() {
        try {
            return St.ThemeContext.get_for_stage(global.stage).scale_factor || 1;
        } catch (e) {
            return 1;
        }
    }

    /* ============================================================== */
    /* accent colour                                                   */
    /* ============================================================== */

    _watchAccent() {
        try {
            const src = Gio.SettingsSchemaSource.get_default();
            const schema = src?.lookup('org.gnome.desktop.interface', true);
            if (!schema || !schema.has_key('accent-color')) return;
            this._ifaceSettings = new Gio.Settings({settings_schema: schema});
            const upd = () => {
                this._accent = L.accentColor(this._ifaceSettings.get_string('accent-color'));
                this._applySelectionStyle();
            };
            this._connect(this._ifaceSettings, 'changed::accent-color', upd);
            this._accent = L.accentColor(this._ifaceSettings.get_string('accent-color'));
        } catch (e) { /* GNOME < 47: keep blue */ }
    }

    /* ============================================================== */
    /* monitors: desktop dir, volumes, trash                           */
    /* ============================================================== */

    _monitorDesktop() {
        try {
            const dir = Gio.File.new_for_path(this._desktopDir);
            if (!dir.query_exists(null))
                dir.make_directory_with_parents(null);
            this._fileMonitor = dir.monitor_directory(Gio.FileMonitorFlags.WATCH_MOVES, null);
            this._connect(this._fileMonitor, 'changed', (_m, _f, _o, ev) => {
                const E = Gio.FileMonitorEvent;
                if ([E.CREATED, E.DELETED, E.MOVED_IN, E.MOVED_OUT, E.RENAMED,
                    E.CHANGES_DONE_HINT, E.ATTRIBUTE_CHANGED].includes(ev))
                    this._scheduleRefresh();
            });
        } catch (e) {
            console.warn(`[pulsar-desktop-icons] Failed to monitor desktop directory: ${e}`);
        }
    }

    _monitorVolumes() {
        try {
            this._volumeMonitor = Gio.VolumeMonitor.get();
            for (const sig of ['mount-added', 'mount-removed', 'mount-changed'])
                this._connect(this._volumeMonitor, sig, () => this._scheduleRefresh());
        } catch (e) { /* no gvfs */ }
    }

    _monitorTrash() {
        try {
            this._trashMonitor = Gio.File.new_for_uri(TRASH_ID).monitor_directory(Gio.FileMonitorFlags.NONE, null);
            this._connect(this._trashMonitor, 'changed', () => this._queryTrash());
        } catch (e) { /* no trash backend */ }
    }

    _queryTrash() {
        if (!this._container) return;
        Gio.File.new_for_uri(TRASH_ID).query_info_async('trash::item-count', Gio.FileQueryInfoFlags.NONE,
            GLib.PRIORITY_LOW, this._cancellable, (f, res) => {
                if (!this._container) return;
                try {
                    const info = f.query_info_finish(res);
                    const full = info.get_attribute_uint32('trash::item-count') > 0;
                    if (full !== this._trashFull) {
                        this._trashFull = full;
                        const it = this._items.get(TRASH_ID);
                        if (it) {
                            it.gicon = this._trashIcon();
                            this._setStaticIcon(it);
                        }
                    }
                } catch (e) { /* ignore */ }
            });
    }

    _trashIcon() {
        return Gio.ThemedIcon.new_from_names(this._trashFull
            ? ['user-trash-full', 'user-trash', 'folder']
            : ['user-trash', 'folder']);
    }

    _scheduleRefresh() {
        this._refreshTimeout = this._clearTimeout(this._refreshTimeout);
        this._refreshTimeout = this._addTimeout(150, () => {
            this._refreshTimeout = 0;
            this._refreshFiles();
        });
    }

    /* ============================================================== */
    /* enumerating items                                               */
    /* ============================================================== */

    _refreshFiles() {
        if (!this._container) return;
        if (this._refreshing) {
            this._refreshAgain = true;
            return;
        }
        this._refreshing = true;
        const finish = () => {
            this._refreshing = false;
            if (this._container && this._refreshAgain) {
                this._refreshAgain = false;
                this._refreshFiles();
            }
        };

        const dir = Gio.File.new_for_path(this._desktopDir);
        dir.enumerate_children_async(FILE_ATTRS, Gio.FileQueryInfoFlags.NONE, GLib.PRIORITY_DEFAULT,
            this._cancellable, (d, res) => {
                if (!this._container) return;
                let en;
                try {
                    en = d.enumerate_children_finish(res);
                } catch (e) {
                    finish();
                    return;
                }
                const infos = [];
                const next = () => en.next_files_async(64, GLib.PRIORITY_DEFAULT, this._cancellable, (e, r) => {
                    if (!this._container) return;
                    let batch;
                    try {
                        batch = e.next_files_finish(r);
                    } catch (err) {
                        batch = [];
                    }
                    if (batch.length) {
                        infos.push(...batch);
                        next();
                        return;
                    }
                    en.close_async(GLib.PRIORITY_LOW, null, () => {});
                    this._mergeItems(infos);
                    finish();
                });
                next();
            });
    }

    _fileData(info) {
        const name = info.get_name();
        const filePath = GLib.build_filenamev([this._desktopDir, name]);
        let displayName = info.get_display_name() || name;
        let gicon = info.get_icon();
        if (name.endsWith('.desktop')) {
            try {
                const appInfo = Gio.DesktopAppInfo.new_from_filename(filePath);
                if (appInfo) {
                    displayName = appInfo.get_name() || displayName;
                    gicon = appInfo.get_icon() || gicon;
                } else {
                    const kf = new GLib.KeyFile();
                    if (kf.load_from_file(filePath, GLib.KeyFileFlags.NONE)) {
                        displayName = kf.get_locale_string('Desktop Entry', 'Name', null) || displayName;
                        const iconName = kf.get_string('Desktop Entry', 'Icon');
                        if (iconName) {
                            gicon = iconName.startsWith('/')
                                ? Gio.FileIcon.new(Gio.File.new_for_path(iconName))
                                : Gio.ThemedIcon.new_with_default_fallbacks(iconName);
                        }
                    }
                }
            } catch (e) { /* keep the generic info */ }
        }
        const isDir = info.get_file_type() === Gio.FileType.DIRECTORY;
        const contentType = info.get_content_type() || '';
        const modified = infoUint64(info, 'time::modified');
        const thumbPath = info.has_attribute('thumbnail::path')
            ? info.get_attribute_byte_string('thumbnail::path') : null;
        return {
            id: name,
            type: 'file',
            name,
            displayName,
            path: filePath,
            gicon,
            isDir,
            contentType,
            kind: isDir ? _('Folder') : (Gio.content_type_get_description(contentType) || contentType),
            modified,
            added: infoUint64(info, 'time::created') || infoUint64(info, 'time::changed') || modified,
            size: Number(info.get_size()),
            thumbPath,
            thumbValid: info.has_attribute('thumbnail::is-valid') ? info.get_attribute_boolean('thumbnail::is-valid') : !!thumbPath,
            thumbFailed: info.has_attribute('thumbnail::failed') && info.get_attribute_boolean('thumbnail::failed'),
        };
    }

    _volumeData() {
        const out = [];
        if (!this._volumeMonitor || !this._settings.showVolumes) return out;
        for (const mount of this._volumeMonitor.get_mounts()) {
            try {
                if (mount.is_shadowed()) continue;
                const root = mount.get_root();
                const path = root.get_path();
                if (path && (path === '/' || path === '/home' || path.startsWith('/boot') || path.startsWith('/efi')))
                    continue;
                const drive = mount.get_drive();
                if (!(mount.can_eject() || drive?.is_removable() || !path || path.startsWith('/run/media') ||
                    path.startsWith('/media')))
                    continue;
                const name = mount.get_name();
                out.push({
                    id: `mount:${root.get_uri()}`,
                    type: 'mount',
                    name,
                    displayName: name,
                    path,
                    uri: root.get_uri(),
                    mount,
                    gicon: mount.get_icon(),
                    isDir: true,
                    contentType: 'inode/directory',
                    kind: _('Volume'),
                    modified: 0, added: 0, size: 0,
                });
            } catch (e) { /* mount vanished */ }
        }
        return out;
    }

    _trashData() {
        return {
            id: TRASH_ID,
            type: 'trash',
            name: _('Trash'),
            displayName: _('Trash'),
            path: null,
            uri: TRASH_ID,
            gicon: this._trashIcon(),
            isDir: true,
            contentType: 'inode/directory',
            kind: _('Trash'),
            modified: 0, added: 0, size: 0,
        };
    }

    _mergeItems(fileInfos) {
        const wanted = new Map();
        for (const info of fileInfos) {
            if (info.get_name().startsWith('.')) continue;
            const d = this._fileData(info);
            wanted.set(d.id, d);
        }
        for (const d of this._volumeData()) wanted.set(d.id, d);
        if (this._settings.showTrash) wanted.set(TRASH_ID, this._trashData());

        for (const [id, item] of [...this._items]) {
            if (!wanted.has(id)) {
                this._selected.delete(id);
                this._destroyActors(item);
                this._items.delete(id);
            }
        }
        for (const [id, data] of wanted) {
            const item = this._items.get(id);
            if (!item) {
                const fresh = {...data, actor: null, lastClick: 0};
                this._items.set(id, fresh);
                this._buildActors(fresh);
            } else {
                this._updateItem(item, data);
            }
        }
        this._queryTrash();
        this._layout();
        this._applySelectionStyle();

        if (this._pendingSelect && this._items.has(this._pendingSelect)) {
            this._setSelection([this._pendingSelect], this._pendingSelect);
            this._pendingSelect = null;
        }
        if (this._pendingRename && this._items.has(this._pendingRename)) {
            const id = this._pendingRename;
            this._pendingRename = null;
            this._setSelection([id]);
            this._beginRename(this._items.get(id));
        }
    }

    _updateItem(item, data) {
        const changedFile = item.modified !== data.modified || item.contentType !== data.contentType;
        const textChanged = item.displayName !== data.displayName;
        const iconChanged = !item.gicon || !data.gicon || !item.gicon.equal(data.gicon);
        Object.assign(item, data);
        if (textChanged) this._updateLabel(item);
        if (changedFile) {
            item.thumbDone = null;
            item.thumbRequested = null;
        }
        if (item.thumbWrap && !L.wantsThumbnail(item.contentType, item.isDir))
            this._setStaticIcon(item);
        else if ((iconChanged || changedFile) && !item.thumbWrap)
            this._setStaticIcon(item);
        this._requestThumbnail(item);
    }

    /* ============================================================== */
    /* actors                                                          */
    /* ============================================================== */

    _lineUnits() {
        const g = L.cellSize(this._settings.iconSize, this._settings.textSize);
        return Math.max(6, Math.floor((g.w - 14) / (this._settings.textSize * 0.56)));
    }

    _buildActors(item) {
        const cs = L.cellSize(this._settings.iconSize, this._settings.textSize);
        const boxSize = this._settings.iconSize + 8;

        const actor = new St.BoxLayout({
            orientation: Clutter.Orientation.VERTICAL,
            style_class: 'pulsar-desktop-item',
            reactive: true,
            width: cs.w,
            height: cs.h,
        });

        const iconBox = new St.Bin({
            style_class: 'pulsar-desktop-icon-box',
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.START,
            width: boxSize,
            height: boxSize,
        });
        actor.add_child(iconBox);

        const labelBin = new St.Bin({
            style_class: 'pulsar-desktop-label-box',
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.START,
            x_expand: false,
        });
        const label = new St.Label({
            style_class: 'pulsar-desktop-label',
            style: `font-size: ${this._settings.textSize}px;`,
        });
        label.clutter_text.line_wrap = false;
        labelBin.set_child(label);
        actor.add_child(labelBin);

        Object.assign(item, {actor, iconBox, labelBin, label, iconActor: null, thumbWrap: null});
        this._updateLabel(item);
        this._setStaticIcon(item);

        actor.connect('button-press-event', (_a, ev) => this._onItemPress(item, ev));
        this._container.add_child(actor);
        this._requestThumbnail(item);
    }

    _destroyActors(item) {
        if (this._renaming?.item === item) this._cancelRename();
        item.thumbGen = (item.thumbGen ?? 0) + 1;
        if (item.actor) {
            try { item.actor.destroy(); } catch (e) { /* ignore */ }
        }
        Object.assign(item, {actor: null, iconBox: null, labelBin: null, label: null, iconActor: null, thumbWrap: null});
    }

    _updateLabel(item) {
        if (!item.label) return;
        item.label.text = L.wrapLabel(item.displayName, this._lineUnits(), 2);
    }

    _setIconChild(item, actor) {
        const old = item.iconBox.get_child();
        item.iconBox.set_child(actor);
        old?.destroy();
    }

    _setStaticIcon(item) {
        if (!item.iconBox) return;
        const icon = new St.Icon({
            gicon: item.gicon ?? Gio.ThemedIcon.new('text-x-generic'),
            icon_size: this._settings.iconSize,
            style_class: 'pulsar-desktop-icon',
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.CENTER,
        });
        item.thumbWrap = null;
        item.iconActor = icon;
        this._setIconChild(item, icon);
    }

    /* ============================================================== */
    /* thumbnails                                                      */
    /* ============================================================== */

    _requestThumbnail(item) {
        if (!item.iconBox || item.type !== 'file' || !L.wantsThumbnail(item.contentType, item.isDir)) return;
        const key = L.thumbKey(item.path, item.modified, this._settings.iconSize);
        if (item.thumbDone === key || item.thumbRequested === key) return;
        item.thumbRequested = key;
        const gen = item.thumbGen = (item.thumbGen ?? 0) + 1;

        const apply = path => {
            if (!item.iconBox || item.thumbGen !== gen) return;
            this._applyThumb(item, path, key, gen);
        };

        if (item.thumbPath && item.thumbValid) {
            apply(item.thumbPath);
            return;
        }
        const failKey = L.thumbKey(item.path, item.modified);
        if (this._failedThumbs.has(failKey)) return;
        if (item.thumbFailed && item.thumbValid !== false) return;

        this._queue.enqueue(failKey, {
            path: item.path,
            contentType: item.contentType,
            mtime: item.modified,
            key: failKey,
        }).then(path => {
            if (this._container) apply(path);
        }).catch(e => {
            console.debug(`[pulsar-desktop-icons] no thumbnail for ${item.name}: ${e.message}`);
            // keep the themed icon; do not retry until the file changes
            this._failedThumbs?.add(failKey);
        });
    }

    _applyThumb(item, path, key, gen) {
        const scale = this._scale();
        const box = this._settings.iconSize;
        loadPixbuf(path, Math.round(box * scale), Math.round(box * scale), this._cancellable).then(pix => {
            if (!item.iconBox || item.thumbGen !== gen || !this._container) return;
            const withAlpha = pix.get_has_alpha() ? pix : pix.add_alpha(false, 0, 0, 0);
            const pw = withAlpha.get_width();
            const ph = withAlpha.get_height();
            const lw = Math.max(1, Math.round(pw / scale));
            const lh = Math.max(1, Math.round(ph / scale));

            const content = new St.ImageContent({preferred_width: pw, preferred_height: ph});
            // GNOME 48+ takes the Cogl context as first argument
            const ctx = [];
            const backend = global.stage?.context?.get_backend?.();
            if (content.set_bytes.length === 6 && backend?.get_cogl_context)
                ctx.push(backend.get_cogl_context());
            content.set_bytes(...ctx, withAlpha.read_pixel_bytes(), Cogl.PixelFormat.RGBA_8888, pw, ph,
                withAlpha.get_rowstride());
            const img = new Clutter.Actor({
                content,
                content_gravity: Clutter.ContentGravity.RESIZE_FILL,
                width: lw,
                height: lh,
            });
            const wrap = new St.Bin({
                style_class: 'pulsar-desktop-thumb',
                x_align: Clutter.ActorAlign.CENTER,
                y_align: Clutter.ActorAlign.CENTER,
                width: lw + 2,
                height: lh + 2,
                child: img,
            });
            item.thumbWrap = wrap;
            item.iconActor = null;
            item.thumbDone = key;
            this._setIconChild(item, wrap);
        }).catch(e => {
            console.debug(`[pulsar-desktop-icons] cannot load thumbnail ${path}: ${e.message}`);
            item.thumbDone = null;
        });
    }

    async _spawn(argv) {
        const proc = new Gio.Subprocess({
            argv,
            flags: Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_SILENCE,
        });
        proc.init(null);
        this._procs.add(proc);
        const killer = this._addTimeout(THUMB_TIMEOUT_MS, () => {
            try { proc.force_exit(); } catch (e) { /* ignore */ }
        });
        try {
            return await new Promise((resolve, reject) => {
                proc.communicate_utf8_async(null, this._cancellable, (p, res) => {
                    try {
                        const [, out] = p.communicate_utf8_finish(res);
                        resolve({ok: p.get_successful(), stdout: out ?? ''});
                    } catch (e) {
                        reject(e);
                    }
                });
            });
        } finally {
            this._procs?.delete(proc);
            this._clearTimeout(killer);
        }
    }

    /**
     * Contract with `pulsar-thumbnailer --cache -s 256 <path>`: exit 0 and the
     * generated PNG path on stdout (last non-empty line). Any other result =
     * failure (the tool itself leaves the spec's fail marker).
     */
    async _generateThumbnail(payload, cancelled) {
        const cacheDir = GLib.build_filenamev([GLib.get_user_cache_dir(), 'pulsar', 'desktop-thumbs']);
        GLib.mkdir_with_parents(cacheDir, 0o755);
        const out = GLib.build_filenamev([
            cacheDir, `${GLib.compute_checksum_for_string(GLib.ChecksumType.SHA1, payload.key, -1)}.png`,
        ]);

        for (const tool of L.thumbnailToolsFor(payload.contentType)) {
            if (cancelled()) throw new Error('cancelled');
            if (!GLib.find_program_in_path(tool)) continue;
            const argv = L.thumbnailArgv(tool, payload.path, out, THUMB_SIZE);
            try {
                const r = await this._spawn(argv);
                if (!r.ok) continue;
                const result = tool === 'pulsar-thumbnailer'
                    ? r.stdout.split('\n').map(s => s.trim()).filter(Boolean).pop()
                    : out;
                if (result && GLib.file_test(result, GLib.FileTest.EXISTS)) return result;
            } catch (e) {
                if (cancelled()) throw e;
            }
        }

        // Last resort for plain images: use the picture itself (scaled on load).
        if (payload.contentType.startsWith('image/')) {
            const info = Gio.File.new_for_path(payload.path).query_info('standard::size',
                Gio.FileQueryInfoFlags.NONE, null);
            if (info.get_size() < 64 * 1024 * 1024) return payload.path;
        }
        throw new Error('no thumbnail');
    }

    /* ============================================================== */
    /* layout                                                          */
    /* ============================================================== */

    /* Directly above the wallpaper actors and below everything else in the layer. Other extensions put their own
       desktop actors there (the Liquid Glass clock and widgets); our container covers the whole monitor and is
       reactive, so anything above the wallpaper that is not ours must stay above us or it never gets a click. */
    _restack() {
        const bg = this._container?.get_parent();
        if (!bg) return;
        const others = bg.get_children().filter(a => a !== this._container);
        const firstOther = others.find(a => !(a instanceof Meta.BackgroundActor));
        if (firstOther) {
            if (this._container.get_next_sibling() !== firstOther)
                bg.set_child_below_sibling(this._container, firstOther);
        } else {
            bg.set_child_above_sibling(this._container, null);
        }
    }

    _itemRect(item) {
        const [x, y] = item.actor.get_position();
        return {id: item.id, x, y, w: item.actor.width, h: item.actor.height};
    }

    _layout() {
        if (!this._container) return;
        this._restack();

        const g = this._geom();
        const {rows} = L.gridDims(g);
        const occupied = new Set();
        const loose = [];

        for (const item of this._items.values()) {
            const stored = this._positions[item.id];
            if (stored) {
                const raw = L.fromStored(g, stored);
                const p = L.clampPosition(g, raw.x, raw.y);
                this._moveActor(item, p.x, p.y);
                const c = L.nearestCell(g, p.x, p.y);
                occupied.add(L.cellKey(c.col, c.row));
            } else {
                loose.push(item);
            }
        }

        if (loose.length) {
            // Trash defaults to the bottom of the right-most column.
            const trash = loose.find(i => i.type === 'trash');
            const rest = loose.filter(i => i !== trash);
            const cells = new Map();
            if (trash) {
                const c = L.findFreeCell(g, occupied, 0, rows - 1) ?? {col: 0, row: rows - 1};
                occupied.add(L.cellKey(c.col, c.row));
                cells.set(trash.id, c);
            }
            const order = L.sortEntries(rest.map(i => ({
                id: i.id, name: i.displayName, kind: i.kind, modified: i.modified, added: i.added, size: i.size,
                mount: i.type === 'mount' ? 0 : 1,
            })), this._settings.sortBy === 'none' ? 'name' : this._settings.sortBy)
                .sort((a, b) => a.mount - b.mount);   // volumes first, like Finder
            for (const [id, c] of L.placeSequential(g, order.map(o => o.id), occupied))
                cells.set(id, c);
            for (const [id, c] of cells) {
                const p = L.cellPosition(g, c.col, c.row);
                this._moveActor(this._items.get(id), p.x, p.y);
                this._positions[id] = L.toStored(g, p.x, p.y);
            }
            this._saveSoon();
        }
    }

    _moveActor(item, x, y, animate = false) {
        if (!item?.actor) return;
        if (animate) {
            item.actor.ease({x, y, duration: 150, mode: Clutter.AnimationMode.EASE_OUT_QUAD});
        } else {
            item.actor.remove_all_transitions();
            item.actor.set_position(x, y);
        }
    }

    /** Reposition everything on the grid following `cells` (Map id -> cell). */
    _applyCells(cells, animate = true) {
        const g = this._geom();
        for (const [id, c] of cells) {
            const p = L.cellPosition(g, c.col, c.row);
            this._moveActor(this._items.get(id), p.x, p.y, animate);
            this._positions[id] = L.toStored(g, p.x, p.y);
        }
        this._saveSoon();
    }

    _sortBy(key) {
        this._settings.sortBy = key;
        const g = this._geom();
        const order = L.sortEntries([...this._items.values()].map(i => ({
            id: i.id, name: i.displayName, kind: i.kind, modified: i.modified, added: i.added, size: i.size,
            first: i.type === 'mount' ? 0 : i.type === 'trash' ? 2 : 1,
        })), key).sort((a, b) => a.first - b.first);
        this._positions = {};
        this._applyCells(L.placeSequential(g, order.map(o => o.id)));
    }

    _cleanUp() {
        const g = this._geom();
        const moves = [...this._items.values()].map(i => {
            const r = this._itemRect(i);
            return {id: i.id, x: r.x, y: r.y};
        });
        this._applyCells(L.cleanUp(g, moves));
    }

    /* ============================================================== */
    /* selection                                                       */
    /* ============================================================== */

    _setSelection(ids, anchor = undefined) {
        this._selected = new Set(ids.filter(id => this._items.has(id)));
        if (anchor !== undefined) this._anchorId = anchor;
        else if (!this._selected.has(this._anchorId)) this._anchorId = [...this._selected][0] ?? null;
        this._applySelectionStyle();
    }

    _applySelectionStyle() {
        if (!this._items) return;
        for (const item of this._items.values()) {
            if (!item.actor) continue;
            const sel = this._selected.has(item.id);
            for (const w of [item.actor, item.iconBox, item.labelBin]) {
                if (sel) w.add_style_pseudo_class('selected');
                else w.remove_style_pseudo_class('selected');
            }
            item.labelBin.style = sel ? `background-color: ${this._accent};` : '';
        }
    }

    _selectedItems() {
        return [...this._selected].map(id => this._items.get(id)).filter(Boolean);
    }

    _selectedFiles() {
        return this._selectedItems().filter(i => i.type === 'file');
    }

    _allRects() {
        return [...this._items.values()].filter(i => i.actor).map(i => this._itemRect(i));
    }

    /* ============================================================== */
    /* pointer: items                                                  */
    /* ============================================================== */

    _containerCoords(x, y) {
        const [ok, cx, cy] = this._container.transform_stage_point(x, y);
        return ok ? [cx, cy] : [x - this._container.x, y - this._container.y];
    }

    _doubleClickTime() {
        try {
            return Clutter.Settings.get_default().double_click_time;
        } catch (e) {
            return 400;
        }
    }

    _onItemPress(item, event) {
        this._closeMenu();
        this._commitRename();
        this._container.grab_key_focus();
        const button = event.get_button();
        const state = event.get_state();
        const cmd = !!(state & MOD_COMMAND);
        const shift = !!(state & Clutter.ModifierType.SHIFT_MASK);

        if (button === Clutter.BUTTON_SECONDARY) {
            if (!this._selected.has(item.id)) this._setSelection([item.id], item.id);
            this._showItemMenu(event);
            return Clutter.EVENT_STOP;
        }
        if (button !== Clutter.BUTTON_PRIMARY) return Clutter.EVENT_PROPAGATE;

        const now = GLib.get_monotonic_time() / 1000;
        if (!cmd && !shift && item.lastClick && now - item.lastClick < this._doubleClickTime()) {
            item.lastClick = 0;
            this._openItems([item]);
            return Clutter.EVENT_STOP;
        }
        item.lastClick = now;

        let collapseOnRelease = false;
        if (cmd) {
            const s = new Set(this._selected);
            if (s.has(item.id)) s.delete(item.id); else s.add(item.id);
            this._setSelection([...s], item.id);
        } else if (shift) {
            this._setSelection(L.rangeBetween(this._allRects(), this._anchorId ?? item.id, item.id),
                this._anchorId ?? item.id);
        } else if (this._selected.has(item.id)) {
            collapseOnRelease = this._selected.size > 1;
        } else {
            this._setSelection([item.id], item.id);
        }
        if (!this._selected.has(item.id)) return Clutter.EVENT_STOP;

        const [sx, sy] = event.get_coords();
        this._press = {
            item,
            sx,
            sy,
            collapseOnRelease,
            dragging: false,
            origins: new Map(this._selectedItems().map(i => [i.id, i.actor.get_position()])),
            target: null,
        };
        this._press.grab = global.stage.connect('captured-event', (_s, ev) => this._onPressCaptured(ev));
        return Clutter.EVENT_STOP;
    }

    _onPressCaptured(ev) {
        const press = this._press;
        if (!press) return Clutter.EVENT_PROPAGATE;
        const type = ev.type();

        if (type === Clutter.EventType.MOTION) {
            const [mx, my] = ev.get_coords();
            const dx = mx - press.sx;
            const dy = my - press.sy;
            if (!press.dragging && Math.hypot(dx, dy) >= DRAG_THRESHOLD) {
                press.dragging = true;
                for (const it of this._selectedItems()) {
                    it.actor.remove_all_transitions();
                    this._container.set_child_above_sibling(it.actor, null);
                    it.actor.opacity = 210;
                }
            }
            if (press.dragging) {
                const g = this._geom();
                for (const it of this._selectedItems()) {
                    const o = press.origins.get(it.id);
                    if (!o) continue;
                    const p = L.clampPosition(g, o[0] + dx, o[1] + dy);
                    it.actor.set_position(p.x, p.y);
                }
                this._updateDropTarget(mx, my);
            }
            return Clutter.EVENT_PROPAGATE;
        }

        if (type === Clutter.EventType.BUTTON_RELEASE) {
            const wasDragging = press.dragging;
            const target = press.target;
            const collapse = press.collapseOnRelease;
            const item = press.item;
            this._endPress();
            if (wasDragging) this._finishDrag(target);
            else if (collapse) this._setSelection([item.id], item.id);
            return Clutter.EVENT_PROPAGATE;
        }
        return Clutter.EVENT_PROPAGATE;
    }

    _endPress() {
        const press = this._press;
        if (!press) return;
        this._press = null;
        if (press.grab) global.stage.disconnect(press.grab);
        if (press.target?.actor) press.target.actor.remove_style_pseudo_class('drop-target');
        if (this._items) {
            for (const it of this._selectedItems())
                if (it.actor) it.actor.opacity = 255;
        }
    }

    _updateDropTarget(sx, sy) {
        const press = this._press;
        const [x, y] = this._containerCoords(sx, sy);
        let target = null;
        for (const it of this._items.values()) {
            if (!it.actor || this._selected.has(it.id)) continue;
            if (!(it.type === 'trash' || (it.type === 'file' && it.isDir))) continue;
            const r = this._itemRect(it);
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
                target = it;
                break;
            }
        }
        if (press.target !== target) {
            press.target?.actor?.remove_style_pseudo_class('drop-target');
            target?.actor?.add_style_pseudo_class('drop-target');
            press.target = target;
        }
    }

    _finishDrag(target) {
        const files = this._selectedFiles();
        if (target?.type === 'trash' && files.length) {
            this._trashItems(files);
            return;
        }
        if (target?.type === 'file' && target.isDir && files.length) {
            this._moveInto(files, target.path);
            return;
        }
        const g = this._geom();
        const moving = this._selectedItems();
        const movingIds = new Set(moving.map(i => i.id));
        if (this._settings.snapToGrid) {
            const occupied = new Set();
            for (const it of this._items.values()) {
                if (movingIds.has(it.id) || !it.actor) continue;
                const r = this._itemRect(it);
                const c = L.nearestCell(g, r.x, r.y);
                occupied.add(L.cellKey(c.col, c.row));
            }
            const moves = moving.map(i => {
                const r = this._itemRect(i);
                return {id: i.id, x: r.x, y: r.y};
            });
            this._applyCells(L.snapMoves(g, moves, occupied));
        } else {
            for (const it of moving) {
                const r = this._itemRect(it);
                const p = L.clampPosition(g, r.x, r.y);
                this._positions[it.id] = L.toStored(g, p.x, p.y);
            }
            this._saveSoon();
        }
    }

    /* ============================================================== */
    /* pointer: container (empty desktop, rubber band)                 */
    /* ============================================================== */

    _onContainerPress(event) {
        this._closeMenu();
        this._commitRename();
        this._container.grab_key_focus();
        const button = event.get_button();
        const state = event.get_state();
        const cmd = !!(state & (MOD_COMMAND | Clutter.ModifierType.SHIFT_MASK));

        if (button === Clutter.BUTTON_SECONDARY) {
            this._setSelection([]);
            this._showDesktopMenu(event);
            return Clutter.EVENT_STOP;
        }
        if (button !== Clutter.BUTTON_PRIMARY) return Clutter.EVENT_PROPAGATE;

        const [sx, sy] = event.get_coords();
        const [x, y] = this._containerCoords(sx, sy);
        const base = cmd ? new Set(this._selected) : new Set();
        if (!cmd) this._setSelection([]);

        const actor = new St.Widget({style_class: 'pulsar-desktop-band', reactive: false, visible: false});
        this._container.add_child(actor);
        this._band = {x0: x, y0: y, base, actor, active: false};
        this._band.grab = global.stage.connect('captured-event', (_s, ev) => this._onBandCaptured(ev));
        return Clutter.EVENT_STOP;
    }

    _onBandCaptured(ev) {
        const band = this._band;
        if (!band) return Clutter.EVENT_PROPAGATE;
        const type = ev.type();
        if (type === Clutter.EventType.MOTION) {
            const [sx, sy] = ev.get_coords();
            const [x, y] = this._containerCoords(sx, sy);
            const r = L.rectFromPoints(band.x0, band.y0, x, y);
            if (!band.active && Math.hypot(r.w, r.h) < 4) return Clutter.EVENT_PROPAGATE;
            band.active = true;
            band.actor.set_position(r.x, r.y);
            band.actor.set_size(Math.max(1, r.w), Math.max(1, r.h));
            band.actor.show();
            this._container.set_child_above_sibling(band.actor, null);
            const hits = new Set(L.itemsInRect(this._allRects(), r));
            const next = new Set(band.base);
            for (const id of hits) {
                if (band.base.has(id)) next.delete(id);   // Cmd/Shift toggles
                else next.add(id);
            }
            this._setSelection([...next]);
            return Clutter.EVENT_STOP;
        }
        if (type === Clutter.EventType.BUTTON_RELEASE) {
            this._endBand();
            return Clutter.EVENT_PROPAGATE;
        }
        return Clutter.EVENT_PROPAGATE;
    }

    _endBand() {
        const band = this._band;
        if (!band) return;
        this._band = null;
        if (band.grab) global.stage.disconnect(band.grab);
        band.actor.destroy();
    }

    /* ============================================================== */
    /* keyboard                                                        */
    /* ============================================================== */

    _onKeyPress(event) {
        if (this._renaming) return Clutter.EVENT_PROPAGATE;
        const sym = event.get_key_symbol();
        const state = event.get_state();
        const cmd = !!(state & MOD_COMMAND);
        const shift = !!(state & Clutter.ModifierType.SHIFT_MASK);
        const sel = this._selectedItems();
        const K = Clutter;

        if (sym === K.KEY_Escape) {
            this._setSelection([]);
            return K.EVENT_STOP;
        }
        if (sym === K.KEY_F2 || (!cmd && (sym === K.KEY_Return || sym === K.KEY_KP_Enter))) {
            if (sel.length === 1) this._beginRename(sel[0]);
            return K.EVENT_STOP;
        }
        if (cmd && (sym === K.KEY_Down || sym === K.KEY_o || sym === K.KEY_O)) {
            this._openItems(sel);
            return K.EVENT_STOP;
        }
        if (sym === K.KEY_Delete || sym === K.KEY_KP_Delete || (cmd && sym === K.KEY_BackSpace)) {
            this._trashItems(sel.filter(i => i.type === 'file'));
            return K.EVENT_STOP;
        }
        if (cmd) {
            const k = String.fromCharCode(K.keysym_to_unicode(sym) || 0).toLowerCase();
            if (k === 'a') { this._setSelection([...this._items.keys()]); return K.EVENT_STOP; }
            if (k === 'c') { this._copy(sel, 'copy'); return K.EVENT_STOP; }
            if (k === 'x') { this._copy(sel, 'cut'); return K.EVENT_STOP; }
            if (k === 'v') { this._paste(); return K.EVENT_STOP; }
            if (k === 'i') { this._getInfo(sel); return K.EVENT_STOP; }
            if (k === 'n' && shift) { this._newFolder(); return K.EVENT_STOP; }
            return K.EVENT_PROPAGATE;
        }

        const dirs = {
            [K.KEY_Left]: 'left', [K.KEY_Right]: 'right', [K.KEY_Up]: 'up', [K.KEY_Down]: 'down',
        };
        if (dirs[sym]) {
            const rects = this._allRects();
            const cur = this._anchorId && this._selected.has(this._anchorId) ? this._anchorId : [...this._selected].pop();
            const to = L.navigate(rects, cur ?? null, dirs[sym]);
            if (to) {
                if (shift) this._setSelection([...this._selected, to], this._anchorId ?? to);
                else this._setSelection([to], to);
            }
            return K.EVENT_STOP;
        }

        const ch = K.keysym_to_unicode(sym);
        if (ch && ch >= 32 && !(state & Clutter.ModifierType.MOD1_MASK)) {
            this._typeBuffer += String.fromCodePoint(ch);
            this._typeTimeout = this._clearTimeout(this._typeTimeout);
            this._typeTimeout = this._addTimeout(1000, () => {
                this._typeTimeout = 0;
                this._typeBuffer = '';
            });
            const ordered = L.visualOrder(this._allRects()).map(r => ({
                id: r.id, name: this._items.get(r.id).displayName,
            }));
            const hit = L.findByPrefix(ordered, this._typeBuffer, [...this._selected].pop() ?? null);
            if (hit) this._setSelection([hit], hit);
            return K.EVENT_STOP;
        }
        return K.EVENT_PROPAGATE;
    }

    /* ============================================================== */
    /* actions                                                         */
    /* ============================================================== */

    _launchContext() {
        try {
            return global.create_app_launch_context(0, -1);
        } catch (e) {
            return null;
        }
    }

    _openItems(items) {
        for (const item of items) {
            try {
                if (item.type === 'file' && item.name.endsWith('.desktop')) {
                    const appInfo = Gio.DesktopAppInfo.new_from_filename(item.path);
                    if (appInfo) {
                        appInfo.launch([], this._launchContext());
                        continue;
                    }
                }
                const uri = item.type === 'file' ? Gio.File.new_for_path(item.path).get_uri() : item.uri;
                Gio.AppInfo.launch_default_for_uri(uri, this._launchContext());
            } catch (e) {
                console.warn(`[pulsar-desktop-icons] Launch failed for ${item.id}: ${e}`);
            }
        }
    }

    _trashItems(items) {
        for (const item of items) {
            const file = Gio.File.new_for_path(item.path);
            file.trash_async(GLib.PRIORITY_DEFAULT, this._cancellable, (f, res) => {
                try {
                    f.trash_finish(res);
                } catch (e) {
                    console.warn(`[pulsar-desktop-icons] Failed to trash ${item.id}: ${e}`);
                }
                this._scheduleRefresh();
            });
        }
    }

    async _runCommand(argv) {
        try {
            const proc = Gio.Subprocess.new(argv, Gio.SubprocessFlags.STDERR_SILENCE);
            this._procs.add(proc);
            await new Promise((resolve, reject) => proc.wait_check_async(this._cancellable, (p, res) => {
                try { resolve(p.wait_check_finish(res)); } catch (e) { reject(e); }
            }));
            this._procs?.delete(proc);
            return true;
        } catch (e) {
            return false;
        }
    }

    _existingNames() {
        return new Set([...this._items.values()].filter(i => i.type === 'file').map(i => i.name));
    }

    _moveInto(items, destDir) {
        Promise.all(items.map(i => this._runCommand(['mv', '-n', '--', i.path, destDir + '/'])))
            .then(() => this._scheduleRefresh());
    }

    _newFolder() {
        const name = L.uniqueName(_('untitled folder'), this._existingNames());
        const file = Gio.File.new_for_path(GLib.build_filenamev([this._desktopDir, name]));
        file.make_directory_async(GLib.PRIORITY_DEFAULT, this._cancellable, (f, res) => {
            try {
                f.make_directory_finish(res);
                this._pendingRename = name;
                this._refreshFiles();
            } catch (e) {
                console.warn(`[pulsar-desktop-icons] cannot create folder: ${e}`);
            }
        });
    }

    _copy(items, action) {
        const files = items.filter(i => i.type === 'file');
        if (!files.length) return;
        const uris = files.map(i => Gio.File.new_for_path(i.path).get_uri());
        St.Clipboard.get_default().set_content(St.ClipboardType.CLIPBOARD, 'x-special/gnome-copied-files',
            new GLib.Bytes(new TextEncoder().encode(L.formatCopiedFiles(action, uris))));
    }

    _paste() {
        St.Clipboard.get_default().get_content(St.ClipboardType.CLIPBOARD, 'x-special/gnome-copied-files',
            (_c, bytes) => {
                if (!this._container || !bytes) return;
                const parsed = L.parseCopiedFiles(new TextDecoder().decode(bytes.get_data()));
                if (!parsed) return;
                const existing = this._existingNames();
                const jobs = [];
                for (const uri of parsed.uris) {
                    const src = Gio.File.new_for_uri(uri);
                    const srcPath = src.get_path();
                    if (!srcPath) continue;
                    const base = src.get_basename();
                    const inPlace = src.get_parent()?.get_path() === this._desktopDir;
                    if (parsed.action === 'cut' && inPlace) continue;
                    const name = L.copyName(base, existing, _('copy'));
                    existing.add(name);
                    const dest = GLib.build_filenamev([this._desktopDir, name]);
                    jobs.push(this._runCommand(parsed.action === 'cut'
                        ? ['mv', '-n', '--', srcPath, dest]
                        : ['cp', '-a', '--', srcPath, dest]));
                }
                Promise.all(jobs).then(() => this._scheduleRefresh());
            });
    }

    _getInfo(items) {
        const uris = items.map(i => (i.type === 'file' ? Gio.File.new_for_path(i.path).get_uri() : i.uri));
        if (!uris.length) uris.push(Gio.File.new_for_path(this._desktopDir).get_uri());
        Gio.DBus.session.call('org.freedesktop.FileManager1', '/org/freedesktop/FileManager1',
            'org.freedesktop.FileManager1', 'ShowItemProperties', new GLib.Variant('(ass)', [uris, '']),
            null, Gio.DBusCallFlags.NONE, -1, this._cancellable, (c, res) => {
                try {
                    c.call_finish(res);
                } catch (e) {
                    if (!e.matches?.(Gio.IOErrorEnum, Gio.IOErrorEnum.CANCELLED))
                        console.warn(`[pulsar-desktop-icons] Get Info needs a file manager implementing org.freedesktop.FileManager1: ${e.message}`);
                }
            });
    }

    _changeWallpaper() {
        const candidates = [
            ['system-settings', '--panel', 'appearance'],
            ['gnome-control-center', 'background'],
        ];
        for (const argv of candidates) {
            if (!GLib.find_program_in_path(argv[0])) continue;
            try {
                Gio.Subprocess.new(argv, Gio.SubprocessFlags.NONE);
                return;
            } catch (e) { /* try next */ }
        }
    }

    _eject(item) {
        const mount = item.mount;
        const op = new Gio.MountOperation();
        const done = (m, res, fin) => {
            try { m[fin](res); } catch (e) {
                console.warn(`[pulsar-desktop-icons] eject failed: ${e.message}`);
            }
            this._scheduleRefresh();
        };
        if (mount.can_eject())
            mount.eject_with_operation(Gio.MountUnmountFlags.NONE, op, this._cancellable,
                (m, r) => done(m, r, 'eject_with_operation_finish'));
        else
            mount.unmount_with_operation(Gio.MountUnmountFlags.NONE, op, this._cancellable,
                (m, r) => done(m, r, 'unmount_with_operation_finish'));
    }

    _emptyTrash() {
        const close = () => {
            this._dialog?.close();
            this._dialog = null;
        };
        const dialog = new ModalDialog.ModalDialog({destroyOnClose: true});
        dialog.contentLayout.add_child(new St.Label({
            text: _('Are you sure you want to permanently erase the items in the Trash?') + '\n' +
                _('You cannot undo this action.'),
            style: 'text-align: center; max-width: 24em;',
        }));
        dialog.setButtons([
            {label: _('Cancel'), action: close, key: Clutter.KEY_Escape},
            {
                label: _('Empty Trash'),
                default: true,
                action: () => {
                    close();
                    this._doEmptyTrash();
                },
            },
        ]);
        this._dialog = dialog;
        dialog.open();
    }

    _doEmptyTrash() {
        const trash = Gio.File.new_for_uri(TRASH_ID);
        trash.enumerate_children_async('standard::name', Gio.FileQueryInfoFlags.NOFOLLOW_SYMLINKS,
            GLib.PRIORITY_DEFAULT, this._cancellable, (t, res) => {
                try {
                    const en = t.enumerate_children_finish(res);
                    const names = [];
                    let info;
                    while ((info = en.next_file(this._cancellable)) !== null)
                        names.push(info.get_name());
                    en.close(null);
                    for (const n of names) {
                        t.get_child(n).delete_async(GLib.PRIORITY_DEFAULT, this._cancellable, (f, r) => {
                            try { f.delete_finish(r); } catch (e) { /* skip */ }
                            this._queryTrash();
                        });
                    }
                } catch (e) { /* ignore */ }
            });
    }

    /* ============================================================== */
    /* inline rename                                                   */
    /* ============================================================== */

    _beginRename(item) {
        if (!item || item.type !== 'file' || !item.labelBin) return;
        this._commitRename();
        const entry = new St.Entry({
            style_class: 'pulsar-desktop-rename',
            text: item.name,
            width: L.cellSize(this._settings.iconSize, this._settings.textSize).w - 6,
        });
        entry.style = `font-size: ${this._settings.textSize}px;`;
        item.labelBin.set_child(entry);
        item.labelBin.style = '';
        const ct = entry.clutter_text;
        const state = {item, entry, done: false};
        this._renaming = state;
        ct.connect('key-press-event', (_a, ev) => {
            const s = ev.get_key_symbol();
            if (s === Clutter.KEY_Return || s === Clutter.KEY_KP_Enter) {
                this._commitRename();
                return Clutter.EVENT_STOP;
            }
            if (s === Clutter.KEY_Escape) {
                this._cancelRename();
                return Clutter.EVENT_STOP;
            }
            return Clutter.EVENT_PROPAGATE;
        });
        ct.connect('key-focus-out', () => this._commitRename());
        entry.grab_key_focus();
        ct.set_selection(0, L.stemLength(item.name));
    }

    _endRename() {
        const r = this._renaming;
        if (!r) return null;
        this._renaming = null;
        r.done = true;
        if (r.item.labelBin) {
            r.item.labelBin.set_child(r.item.label);
        }
        r.entry.destroy();
        this._container?.grab_key_focus();
        this._applySelectionStyle();
        return r;
    }

    _cancelRename() {
        this._endRename();
    }

    _commitRename() {
        const r = this._renaming;
        if (!r) return;
        const text = r.entry.get_text().trim();
        this._endRename();
        if (!text || text === r.item.name || text.includes('/')) return;
        Gio.File.new_for_path(r.item.path).set_display_name_async(text, GLib.PRIORITY_DEFAULT,
            this._cancellable, (f, res) => {
                try {
                    const dest = f.set_display_name_finish(res);
                    const oldId = r.item.id;
                    const stored = this._positions?.[oldId];
                    if (stored) {
                        this._positions[dest.get_basename()] = stored;
                        delete this._positions[oldId];
                    }
                    this._selected?.delete(oldId);
                    this._pendingSelect = dest.get_basename();
                } catch (e) {
                    console.warn(`[pulsar-desktop-icons] rename failed: ${e.message}`);
                }
                if (this._container) this._refreshFiles();
            });
    }

    /* ============================================================== */
    /* menus                                                           */
    /* ============================================================== */

    _closeMenu() {
        const menu = this._menu;
        if (!menu) return;
        this._menu = null;
        try { menu.close(false); } catch (e) { /* ignore */ }
        try { this._menuManager?.removeMenu(menu); } catch (e) { /* ignore */ }
        menu.destroy();
    }

    _openMenu(coords, build) {
        this._closeMenu();
        const [x, y] = coords;
        Main.layoutManager.setDummyCursorGeometry(x, y, 0, 0);
        const menu = new PopupMenu.PopupMenu(Main.layoutManager.dummyCursor, 0, St.Side.TOP);
        Main.uiGroup.add_child(menu.actor);
        this._menu = menu;
        if (!this._menuManager)
            this._menuManager = new PopupMenu.PopupMenuManager(this._container);
        this._menuManager.addMenu(menu);
        build(menu);
        menu.connect('open-state-changed', (_m, open) => {
            if (open) return;
            // destroy after the activated item finished running
            this._addTimeout(0, () => {
                if (this._menu === menu) this._closeMenu();
            });
        });
        menu.open(true);
    }

    _showItemMenu(event) {
        const coords = event.get_coords();
        const items = this._selectedItems();
        if (!items.length) return;
        const single = items.length === 1 ? items[0] : null;
        this._openMenu(coords, menu => {
            if (single?.type === 'trash') {
                menu.addAction(_('Open'), () => this._openItems(items));
                menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
                menu.addAction(_('Empty Trash'), () => this._emptyTrash());
                return;
            }
            menu.addAction(_('Open'), () => this._openItems(items));
            menu.addAction(_('Show in Files'), () => {
                try {
                    Gio.AppInfo.launch_default_for_uri(Gio.File.new_for_path(this._desktopDir).get_uri(),
                        this._launchContext());
                } catch (e) { /* ignore */ }
            });
            menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
            if (items.every(i => i.type === 'file')) {
                const n = items.length;
                menu.addAction(n === 1
                    ? _('Move to Trash')
                    : ngettext('Move {count} Item to Trash', 'Move {count} Items to Trash', n)
                        .replace('{count}', String(n)), () => this._trashItems(items));
                menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
            }
            menu.addAction(_('Get Info'), () => this._getInfo(items));
            if (single?.type === 'file')
                menu.addAction(_('Rename'), () => this._beginRename(single));
            if (items.every(i => i.type === 'file')) {
                menu.addAction(_('Copy'), () => this._copy(items, 'copy'));
                menu.addAction(_('Cut'), () => this._copy(items, 'cut'));
            }
            if (single?.type === 'mount') {
                menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
                menu.addAction(_('Eject'), () => this._eject(single));
            }
        });
    }

    _showDesktopMenu(event) {
        const coords = event.get_coords();
        this._openMenu(coords, menu => {
            menu.addAction(_('New Folder'), () => this._newFolder());
            menu.addAction(_('Paste'), () => this._paste());
            menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
            menu.addAction(_('Get Info'), () => this._getInfo([]));
            menu.addAction(_('Change Wallpaper…'), () => this._changeWallpaper());
            menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

            const sort = new PopupMenu.PopupSubMenuMenuItem(_('Sort By'));
            const keys = [
                ['name', _('Name')], ['kind', _('Kind')], ['modified', _('Date Modified')],
                ['added', _('Date Added')], ['size', _('Size')],
            ];
            for (const [key, label] of keys)
                sort.menu.addAction(label, () => this._sortBy(key));
            sort.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
            const snap = new PopupMenu.PopupMenuItem(_('Snap to Grid'));
            snap.setOrnament(this._settings.snapToGrid ? PopupMenu.Ornament.CHECK : PopupMenu.Ornament.NONE);
            snap.connect('activate', () => {
                this._settings.snapToGrid = !this._settings.snapToGrid;
                if (this._settings.snapToGrid) this._cleanUp();
                this._flushSave();
            });
            sort.menu.addMenuItem(snap);
            menu.addMenuItem(sort);

            menu.addAction(_('Clean Up'), () => this._cleanUp());
            menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
            menu.addAction(_('Show View Options'), () => this._showViewOptions(coords));
        });
    }

    _showViewOptions(coords) {
        this._addTimeout(0, () => this._openMenu(coords, menu => {
            const s = this._settings;
            const rows = [
                ['iconSize', _('Icon size: {value} px'), L.LIMITS.iconSize],
                ['gridSpacing', _('Grid spacing: {value} px'), L.LIMITS.gridSpacing],
                ['textSize', _('Text size: {value} pt'), L.LIMITS.textSize],
            ];
            for (const [key, fmt, [min, max]] of rows) {
                const title = new PopupMenu.PopupMenuItem(fmt.replace('{value}', String(s[key])), {reactive: false});
                title.setSensitive?.(false);
                menu.addMenuItem(title);
                const holder = new PopupMenu.PopupBaseMenuItem({activate: false});
                const slider = new Slider.Slider((s[key] - min) / (max - min));
                slider.x_expand = true;
                slider.min_width = 180;
                slider.connect('notify::value', () => {
                    const v = Math.round(min + slider.value * (max - min));
                    title.label.text = fmt.replace('{value}', String(v));
                    this._viewOptionsChanged({[key]: v});
                });
                holder.add_child(slider);
                menu.addMenuItem(holder);
            }
            menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
            const toggles = [
                ['showTrash', _('Show Trash')],
                ['showVolumes', _('Show External Disks')],
            ];
            for (const [key, label] of toggles) {
                const sw = new PopupMenu.PopupSwitchMenuItem(label, s[key]);
                sw.connect('toggled', (_i, state) => {
                    this._settings[key] = state;
                    this._flushSave();
                    this._refreshFiles();
                });
                menu.addMenuItem(sw);
            }
        }));
    }

    _viewOptionsChanged(patch) {
        this._pendingView = {...(this._pendingView ?? {}), ...patch};
        this._viewTimeout = this._clearTimeout(this._viewTimeout);
        this._viewTimeout = this._addTimeout(250, () => {
            this._viewTimeout = 0;
            this._settings = L.sanitizeSettings({...this._settings, ...this._pendingView});
            this._pendingView = null;
            this._flushSave();
            for (const item of this._items.values()) {
                item.thumbDone = null;
                item.thumbRequested = null;
                this._destroyActors(item);
                this._buildActors(item);
            }
            this._layout();
            if (this._settings.snapToGrid) this._cleanUp();
            this._applySelectionStyle();
        });
    }
}
