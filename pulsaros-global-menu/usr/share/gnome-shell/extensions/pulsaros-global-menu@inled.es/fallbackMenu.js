// Generic menu for applications that export no menu of their own and have no
// curated shortcut mapping either. Adapted from Global Menu for GNOME
// (globalmenu@ShiroOSL.github.io).
//
// Items act through window operations, the shell's own system actions, or a
// keyboard shortcut synthesized into the focused app. Nothing here shells out.

import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Shell from 'gi://Shell';

import * as SystemActions from 'resource:///org/gnome/shell/misc/systemActions.js';

import {MenuBarButton} from './menuBarButton.js';
import {addBarButton} from './panelBar.js';
import {WindowActions} from './windowActions.js';
import {sendShortcut} from './keySynth.js';
import {gettext as _} from 'resource:///org/gnome/shell/extensions/extension.js';

// Marks a string for translation without translating it: the menu tables below
// are built when the module loads, before the extension can look up its catalogue.
const N_ = s => s;

// Window action names double as action ids (windowActions.js, daemon over D-Bus),
// so only their display text is translated. Listed here so they get extracted.
const WINDOW_ACTION_LABELS = [
	N_('Minimize'), N_('Maximize'), N_('Unmaximize'), N_('Move'), N_('Resize'), N_('Close'),
	N_('Always on Top'), N_('Always on Visible Workspace'),
	N_('Move to Workspace Left'), N_('Move to Workspace Right'),
	N_('Move to Workspace Up'), N_('Move to Workspace Down'),
	N_('Move to Monitor Up'), N_('Move to Monitor Down'),
	N_('Move to Monitor Left'), N_('Move to Monitor Right'),
];

function actionLabel(action) {
	// State-carrying labels arrive with their tick still attached
	const ticked = action.endsWith(' ✓');
	const base = ticked ? action.slice(0, -2) : action;
	return _(base) + (ticked ? ' ✓' : '');
}

// The daemon briefly reports no menus while windows are switching, so wait
// this long before concluding an app really has none.
const SHOW_FALLBACK_DELAY_MS = 400;

// Actions with a real API behind them. Everything else in the menu is a
// keystroke, which is a guess; these are not.
const DIRECT_ACTIONS = {
	'open-files': () => openUri(`file://${GLib.get_home_dir()}`),
	'open-settings': () => launchDesktopApp('org.gnome.Settings.desktop', 'gnome-control-center.desktop'),
	'new-folder': () => makeDesktopFolder(),
	'empty-trash': () => emptyTrash(),
	'lock-screen': () => SystemActions.getDefault().activateLockScreen(),
	'suspend': () => SystemActions.getDefault().activateSuspend(),
	'log-out': () => SystemActions.getDefault().activateLogout(),
	'power-off': () => SystemActions.getDefault().activatePowerOff(),
	'close': () => new WindowActions().doAction('Close'),
	'show-desktop': () => minimizeEverything(),
	'hibernate': () => hibernate(),
};

// login1 is where the shell's own suspend ends up; it has no hibernate call
// of its own, so this is the same route with a different method name.
function hibernate() {
	Gio.DBus.system.call('org.freedesktop.login1', '/org/freedesktop/login1',
		'org.freedesktop.login1.Manager', 'Hibernate',
		new GLib.Variant('(b)', [true]), null, Gio.DBusCallFlags.NONE, -1, null,
		(bus, res) => {
			try {
				bus.call_finish(res);
			} catch (e) {
				console.error(`[global-menu-fallback] hibernate failed: ${e.message}`);
			}
		});
}

function openUri(uri) {
	Gio.AppInfo.launch_default_for_uri_async(uri, null, null, (_o, res) => {
		try {
			Gio.AppInfo.launch_default_for_uri_finish(res);
		} catch (e) {
			console.error(`[global-menu-fallback] could not open ${uri}: ${e.message}`);
		}
	});
}

function launchDesktopApp(id, fallbackId) {
	const system = Shell.AppSystem.get_default();
	const app = system.lookup_app(id) ?? system.lookup_app(fallbackId);
	if (app)
		app.activate();
	else
		console.warn(`[global-menu-fallback] ${id} is not installed`);
}

// A folder on the desktop, numbered if the plain name is taken, the way a
// file manager would do it.
function makeDesktopFolder() {
	const desktop = Gio.File.new_for_path(
		GLib.get_user_special_dir(GLib.UserDirectory.DIRECTORY_DESKTOP) ??
		GLib.build_filenamev([GLib.get_home_dir(), 'Desktop']));
	for (let n = 0; n < 100; n++) {
		const name = n === 0 ? 'Untitled Folder' : `Untitled Folder ${n + 1}`;
		try {
			desktop.get_child(name).make_directory_with_parents(null);
			return;
		} catch (e) {
			if (!e.matches(Gio.IOErrorEnum, Gio.IOErrorEnum.EXISTS)) {
				console.error(`[global-menu-fallback] could not create ${name}: ${e.message}`);
				return;
			}
		}
	}
}

// Gio has no empty-the-trash call, so the entries are deleted one by one.
// trash:/// hands back the top-level items only, and deleting one takes its
// contents with it.
function emptyTrash() {
	const trash = Gio.File.new_for_uri('trash:///');
	trash.enumerate_children_async(Gio.FILE_ATTRIBUTE_STANDARD_NAME,
		Gio.FileQueryInfoFlags.NOFOLLOW_SYMLINKS, GLib.PRIORITY_DEFAULT, null,
		(_o, res) => {
			let entries;
			try {
				entries = trash.enumerate_children_finish(res);
			} catch (e) {
				console.error(`[global-menu-fallback] could not read the trash: ${e.message}`);
				return;
			}
			let info;
			while ((info = entries.next_file(null)) !== null) {
				try {
					entries.get_child(info).delete(null);
				} catch (e) {
					console.error(`[global-menu-fallback] could not delete ${info.get_name()}: ${e.message}`);
				}
			}
			entries.close(null);
		});
}

function minimizeEverything() {
	global.workspace_manager.get_active_workspace().list_windows()
		.filter(w => !w.minimized && !w.is_skip_taskbar())
		.forEach(w => w.minimize());
}

// Actions sent to the focused app as keystrokes. These are the stock GNOME
// and application defaults, so a user who has rebound one gets a stale guess.
// There is no way to ask an app what its shortcut for Copy is.
const ACTION_SHORTCUTS = {
	'copy': '<Ctrl>C',
	'paste': '<Ctrl>V',
	'cut': '<Ctrl>X',
	'undo': '<Ctrl>Z',
	'redo': '<Ctrl>Y',
	'select-all': '<Ctrl>A',
	'new-tab': '<Ctrl>T',
	'go-back': '<Alt>Left',
	'go-forward': '<Alt>Right',
	'delete-item': 'Delete',
	'virtual-open': 'Return',
	'properties': '<Alt>Return',
	'screenshot-full': 'Print',
	'screenshot-window': '<Alt>Print',
	'screenshot-area': '<Shift>Print',
	'snap-left': '<Super>Left',
	'snap-right': '<Super>Right',
	'switch-windows': '<Super>Tab',
	'cycle-windows': '<Alt>Escape',
	'cycle-app-windows': "<Super>`",
	'window-menu': '<Alt>space',
	'next-workspace': '<Super>Page_Down',
	'previous-workspace': '<Super>Page_Up',
	'first-workspace': '<Super>Home',
	'show-applications': '<Super>A',
	'show-notifications': '<Super>V',
};

function executeFallbackAction(action) {
	const direct = DIRECT_ACTIONS[action];
	if (direct) {
		try {
			direct();
		} catch (e) {
			console.error(`[global-menu-fallback] ${action} failed: ${e.message}`);
		}
		return true;
	}

	const accel = ACTION_SHORTCUTS[action];
	if (accel)
		return sendShortcut(accel);

	return false;
}

// Mirrors gnome-shell's own window menu, so it is rebuilt on every open from
// the live window state, plus a static block of window-switching and tiling
// shortcuts that do not depend on the focused window.
function windowMenuSpecs() {
	const windowActions = new WindowActions();
	const actions = windowActions.getActions();
	const specs = actions.length === 0
		? [{label: _('No Window'), enabled: false}]
		: actions.map(action => ({
			label: actionLabel(action),
			onActivate: () => windowActions.doAction(action),
		}));
	specs.push(
		{separator: true},
		{label: _('Snap Window Left'), onActivate: () => executeFallbackAction('snap-left')},
		{label: _('Snap Window Right'), onActivate: () => executeFallbackAction('snap-right')},
		{separator: true},
		{label: _('Switch Between Windows'), onActivate: () => executeFallbackAction('switch-windows')},
		{label: _('Cycle Through Windows'), onActivate: () => executeFallbackAction('cycle-windows')},
		{label: _('Switch Windows of Same App'), onActivate: () => executeFallbackAction('cycle-app-windows')},
		{label: _('Window Menu'), onActivate: () => executeFallbackAction('window-menu')}
	);
	return specs;
}

function toSpecs(items) {
	return items.map(item => {
		if (item.separator)
			return {separator: true};
		return {label: _(item.label), onActivate: () => executeFallbackAction(item.action)};
	});
}

const MENU_DATA = [
	{
		label: 'Finder',
		appName: true,
		items: [
			{label: N_('Open Files'), action: 'open-files'},
			{label: N_('Settings'), action: 'open-settings'},
			{separator: true},
			{label: N_('Empty Trash'), action: 'empty-trash'},
		],
	},
	{
		label: N_('File'),
		items: [
			{label: N_('New Window'), action: 'open-files'},
			{label: N_('New Folder on Desktop'), action: 'new-folder'},
			{label: N_('New Tab'), action: 'new-tab'},
			{label: N_('Open'), action: 'virtual-open'},
			{separator: true},
			{label: N_('Properties'), action: 'properties'},
			{separator: true},
			{label: N_('Show Desktop'), action: 'show-desktop'},
			{separator: true},
			{label: N_('Close Window'), action: 'close'},
		],
	},
	{
		label: N_('Edit'),
		items: [
			{label: N_('Undo'), action: 'undo'},
			{label: N_('Redo'), action: 'redo'},
			{separator: true},
			{label: N_('Cut'), action: 'cut'},
			{label: N_('Copy'), action: 'copy'},
			{label: N_('Paste'), action: 'paste'},
			{label: N_('Delete'), action: 'delete-item'},
			{separator: true},
			{label: N_('Select All'), action: 'select-all'},
			{separator: true},
			{label: N_('Take Screenshot'), action: 'screenshot-full'},
			{label: N_('Screenshot of Window'), action: 'screenshot-window'},
			{label: N_('Screenshot of Area'), action: 'screenshot-area'},
		],
	},
	{
		label: N_('Go'),
		items: [
			{label: N_('Back'), action: 'go-back'},
			{label: N_('Forward'), action: 'go-forward'},
			{separator: true},
			{label: N_('Next Workspace'), action: 'next-workspace'},
			{label: N_('Previous Workspace'), action: 'previous-workspace'},
			{label: N_('First Workspace'), action: 'first-workspace'},
		],
	},
	{
		label: N_('Window'),
		windowActions: true,
	},
];

function appMenuSpecs() {
	const winTracker = Shell.WindowTracker.get_default();
	const focusApp = winTracker.focus_app;
	const win = focusApp?.get_windows()[0] || global.display.focus_window;
	let appName = focusApp?.get_name();
	if (!appName && win) {
		appName = win.get_wm_class_instance() || win.get_wm_class();
	}
	if (appName && appName.includes('.')) {
		const parts = appName.split('.');
		appName = parts[parts.length - 1];
	}
	if (!appName)
		appName = 'Finder';

	if (!win || appName === 'Finder') {
		return [
			{label: _('About Finder'), onActivate: () => executeFallbackAction('open-settings')},
			{separator: true},
			{label: _('Settings…'), onActivate: () => executeFallbackAction('open-settings')},
			{separator: true},
			{label: _('Empty Trash'), onActivate: () => executeFallbackAction('empty-trash')},
		];
	}

	return [
		{label: _('About %s').format(appName), onActivate: () => {
			const activeWin = global.display.focus_window;
			GLib.timeout_add(GLib.PRIORITY_DEFAULT, 100, () => {
				if (activeWin && !activeWin.is_destroyed?.() && typeof activeWin.activate === 'function')
					activeWin.activate(global.get_current_time());
				sendShortcut('<Ctrl>I');
				return GLib.SOURCE_REMOVE;
			});
		}},
		{separator: true},
		{label: _('Settings…'), onActivate: () => {
			const activeWin = global.display.focus_window;
			GLib.timeout_add(GLib.PRIORITY_DEFAULT, 100, () => {
				if (activeWin && !activeWin.is_destroyed?.() && typeof activeWin.activate === 'function')
					activeWin.activate(global.get_current_time());
				sendShortcut('<Ctrl>comma');
				return GLib.SOURCE_REMOVE;
			});
		}},
		{separator: true},
		{label: _('Hide %s').format(appName), onActivate: () => {
			new WindowActions().doAction('Minimize');
		}},
		{label: _('Hide Others'), onActivate: () => {
			const ws = global.workspace_manager.get_active_workspace();
			ws.list_windows().forEach(w => {
				if (w !== win && !w.minimized && !w.is_skip_taskbar())
					w.minimize();
			});
		}},
		{label: _('Show All'), onActivate: () => {
			const ws = global.workspace_manager.get_active_workspace();
			ws.list_windows().forEach(w => {
				if (w.minimized && !w.is_skip_taskbar())
					w.unminimize();
			});
		}},
		{separator: true},
		{label: _('Quit %s').format(appName), onActivate: () => {
			new WindowActions().doAction('Close');
		}},
	];
}

/**
 * The first button always shows the focused app's name. The generic ones are
 * hidden by MenuBar whenever the app has a menu of its own.
 */
export class FallbackMenu {
	constructor(uuid) {
		this._buttons = [];
		this._appButton = null;
		this._showTimeoutId = 0;

		MENU_DATA.forEach((entry, index) => {
			const btn = new MenuBarButton(_(entry.label), entry.appName ? {appName: true} : {});
			if (entry.appName)
				btn.setItems(appMenuSpecs);
			else if (entry.windowActions)
				btn.setItems(windowMenuSpecs);
			else
				btn.setItems(toSpecs(entry.items));
			// MENU_DATA[0] is the app name, so the index doubles as the rank
			addBarButton(`${uuid}-fallback-${index}`, btn, index);
			this._buttons.push(btn);
			if (entry.appName)
				this._appButton = btn;
		});

		this.updateAppName();
	}

	updateAppName() {
		const winTracker = Shell.WindowTracker.get_default();
		const focusApp = winTracker.focus_app;
		const win = focusApp?.get_windows()[0] || global.display.focus_window;
		let name = focusApp?.get_name();
		if (!name && win) {
			name = win.get_wm_class_instance() || win.get_wm_class();
		}
		if (name && name.includes('.')) {
			const parts = name.split('.');
			name = parts[parts.length - 1];
		}
		this._appButton?.setLabel(name || 'Finder');
	}

	setNativeMenusPresent(present) {
		this._cancelPendingShow();
		if (present) {
			this._genericButtons().forEach(btn => btn.hide());
			return;
		}
		this._showTimeoutId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, SHOW_FALLBACK_DELAY_MS, () => {
			this._genericButtons().forEach(btn => btn.show());
			this._showTimeoutId = 0;
			return GLib.SOURCE_REMOVE;
		});
	}

	closeAllMenus() {
		this._buttons.forEach(btn => btn.menu.close());
	}

	destroy() {
		this._cancelPendingShow();
		this._buttons.forEach(btn => btn.destroy());
		this._buttons = [];
		this._appButton = null;
	}

	_genericButtons() {
		return this._buttons.filter(btn => btn !== this._appButton);
	}

	_cancelPendingShow() {
		if (!this._showTimeoutId)
			return;
		GLib.source_remove(this._showTimeoutId);
		this._showTimeoutId = 0;
	}
}
