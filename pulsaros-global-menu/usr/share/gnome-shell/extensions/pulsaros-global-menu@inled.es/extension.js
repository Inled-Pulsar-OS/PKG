// Pulsar OS Global Menu Extension
// Extensión para mostrar menús de aplicación reales nativos (DBusMenu) y curados al estilo macOS.
// Compatible with GNOME 45-50 & Wayland.

import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Shell from 'gi://Shell';
import Meta from 'gi://Meta';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as SystemActions from 'resource:///org/gnome/shell/misc/systemActions.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

import {createManager as createAppearanceManager} from './appearance.js';
import {DaemonManager} from './daemon.js';
import {FallbackMenu} from './fallbackMenu.js';
import {NativeMenu} from './nativeMenu.js';
import {ShortcutMenu} from './shortcutMenu.js';
import {ShortcutStore} from './shortcutStore.js';
import {WindowActions, cancelPendingActions} from './windowActions.js';
import * as KeySynth from './keySynth.js';

import {PulsarLogoButton, ThemeLogoutPromptDialog} from './pulsarAppleMenu.js';
import {LockScreen} from './pulsarLockScreen.js';
import {cancelFade} from './fadeTransition.js';
import {DesktopLiveWallpaperManager} from './pulsarWallpaper.js';
import {MacOSFullscreenManager} from './pulsarFullscreen.js';

const BUS_NAME = 'space.unmade.GlobalMenu';
const BUS_PATH = '/space/unmade/GlobalMenu';

// Extensions that can take over the shell backdrop. Toggling them on some
// systems has been reported to leave the shell on the stock Adwaita theme, so
// the Pulsar theme is re-asserted whenever one of these changes state.
const GLASS_UUIDS = [
	'liquid-glass@thinkingcoding1231.gmail.com',
	'pulsaros-liquid-glass@inled.es',
];

class MenuTreeCache {
	constructor(size = 10) {
		this._size = size;
		this._lru = [];
		this._entries = new Map();
		this._lastQueried = '';
	}

	get(appId) {
		this._lastQueried = appId;
		return this._entries.get(appId);
	}

	storeForLastQuery(items) {
		const key = this._lastQueried;
		if (this._entries.has(key))
			this._lru.splice(this._lru.indexOf(key), 1);
		this._lru.push(key);
		this._entries.set(key, items);

		if (this._lru.length > this._size)
			this._entries.delete(this._lru.shift());
	}
}

class MenuBar {
	constructor(proxy, fallbackMenu, uuid, store, settings) {
		this._winTracker = Shell.WindowTracker.get_default();
		this._proxy = proxy;
		this._fallback = fallbackMenu ?? null;
		this._native = new NativeMenu(proxy, uuid);
		this._shortcuts = new ShortcutMenu(uuid);
		this._store = store;
		this._settings = settings;
		this._shortcutMapping = null;
		this._cache = new MenuTreeCache();

		this._notifyFocusWinId = global.display.connect('notify::focus-window',
			() => this.refresh());
		this._onTreeReceived = items => {
			this._cache.storeForLastQuery(items);
			this.setMenuTree(items);
		};
		this._proxy.listeners['SendMenuTree'].push(this._onTreeReceived);
		this._overviewHandler = Main.overview.connect('showing', () => this._closeAllMenus());
	}

	setFallback(fallbackMenu) {
		this._fallback = fallbackMenu;
		this._fallback?.setNativeMenusPresent(this._native.hasMenus() || this._shortcuts.hasMenus());
	}

	setMenuTree(items) {
		this._native.setItems(items);
		if (items.length > 0) {
			this._shortcuts.setMapping(null);
			this._fallback?.setNativeMenusPresent(true);
		} else if (this._shortcutMapping) {
			this._shortcuts.setMapping(this._shortcutMapping);
			this._fallback?.setNativeMenusPresent(true);
		} else {
			this._shortcuts.setMapping(null);
			this._fallback?.setNativeMenusPresent(false);
		}
	}

	refresh() {
		this._fallback?.updateAppName();
		this._shortcutMapping = null;

		const focusApp = this._winTracker.focus_app;
		const win = focusApp?.get_windows()[0];
		if (!win) {
			this._showNothing();
			return;
		}

		const candidates = this._shortcutCandidates(focusApp, win);
		const mapping = this._store.resolveMapping(candidates, win, focusApp);
		this._shortcutMapping = mapping && this._shortcutsEnabledForApp(mapping) ? mapping : null;
		if (this._settings.get_boolean('debug-shortcut-menus')) {
			console.log(`[global-menu-shortcuts] resolution: candidates=[${candidates}] ` +
				`matched ${this._shortcutMapping?.app ?? 'nothing'}`);
		}

		const appId = focusApp.get_id();
		const cached = this._cache.get(appId);
		if (cached) {
			this.setMenuTree(cached);
		} else if (this._shortcutMapping) {
			this._native.clear();
			this._shortcuts.setMapping(this._shortcutMapping);
			this._fallback?.setNativeMenusPresent(true);
		} else {
			this._showNothing();
		}

		this._proxy.WindowSwitched(this._windowData(win));
	}

	destroy() {
		global.display.disconnect(this._notifyFocusWinId);
		Main.overview.disconnect(this._overviewHandler);
		const treeListeners = this._proxy.listeners['SendMenuTree'];
		const idx = treeListeners.indexOf(this._onTreeReceived);
		if (idx !== -1)
			treeListeners.splice(idx, 1);
		this._native.destroy();
		this._native = null;
		this._shortcuts.destroy();
		this._shortcuts = null;
		this._shortcutMapping = null;
		this._store = null;
		this._settings = null;
		this._winTracker = null;
	}

	_closeAllMenus() {
		this._native.closeAllMenus();
		this._shortcuts.closeAllMenus();
		this._fallback?.closeAllMenus();
	}

	_showNothing() {
		this._native.clear();
		this._shortcuts.setMapping(null);
		this._fallback?.setNativeMenusPresent(false);
	}

	_shortcutsEnabledForApp(mapping) {
		return this._settings.get_boolean('shortcut-menus-enabled') &&
			!this._settings.get_strv('shortcut-disabled-apps').includes(mapping.app);
	}

	_shortcutCandidates(focusApp, win) {
		const candidates = new Set();
		const add = value => {
			if (value)
				candidates.add(String(value).toLowerCase());
		};
		const appId = focusApp.get_id();
		add(appId);
		if (appId?.endsWith('.desktop'))
			add(appId.slice(0, -'.desktop'.length));
		add(win.get_wm_class());
		add(win.get_wm_class_instance());
		add(focusApp.get_name());
		return [...candidates];
	}

	_windowData(win) {
		const data = {xid: '0'};
		const description = win.get_description()?.match(/0x[0-9a-f]+/);
		if (description)
			data.xid = String(parseInt(description[0]));

		const gtkProps = [
			'gtk_unique_bus_name',
			'gtk_application_id',
			'gtk_application_object_path',
			'gtk_window_object_path',
			'gtk_app_menu_object_path',
			'gtk_menubar_object_path',
		];
		for (const prop of gtkProps) {
			if (win[prop] != null)
				data[prop] = win[prop];
		}
		return data;
	}
}

const ifaceXml = `
<node>
  <interface name="space.unmade.GlobalMenu">
	<method name="WindowSwitched">
	  <arg name="win_data" type="a{ss}" direction="in"/>
	</method>

	<signal name="SendMenuTree">
	  <arg name="tree_json" type="s"/>
	</signal>
	<method name="ActivateMenuItem">
	  <arg name="item_path" type="s" direction="in"/>
	</method>
	<method name="RequestMenuTree"/>

	<signal name="RequestWindowActionsSignal"/>
	<method name="ListWindowActions">
	  <arg name="actions" type="as" direction="in"/>
	</method>
	<signal name="ActivateWindowActionSignal">
	  <arg name="action" type="s"/>
	</signal>
  </interface>
</node>`;

const MenuProxy = Gio.DBusProxy.makeProxyWrapper(ifaceXml);

class DaemonProxy {
	constructor() {
		this._handlerIds = [];
		this._destroyed = false;
		this._currentWindow = null;
		this.listeners = {
			'SendMenuTree': [],
		};
		this._proxy = new MenuProxy(
			Gio.DBus.session,
			BUS_NAME,
			BUS_PATH,
			this._onProxyReady.bind(this)
		);
	}

	WindowSwitched(windowData) {
		this._proxy.WindowSwitchedRemote(windowData);
	}

	ActivateMenuItem(itemPath) {
		this._proxy.ActivateMenuItemRemote(itemPath);
	}

	RequestMenuTree() {
		this._proxy.RequestMenuTreeRemote();
	}

	destroy() {
		this._destroyed = true;
		for (const id of this._handlerIds)
			this._proxy.disconnectSignal(id);
		this._handlerIds = [];
		this._currentWindow = null;
	}

	_onProxyReady(result, error) {
		if (this._destroyed)
			return;
		if (error)
			return;

		this._handlerIds.push(
			this._proxy.connectSignal('SendMenuTree', this._onSendMenuTree.bind(this)),
			this._proxy.connectSignal('RequestWindowActionsSignal', this._onRequestWindowActions.bind(this)),
			this._proxy.connectSignal('ActivateWindowActionSignal', this._onActivateWindowAction.bind(this))
		);
	}

	_onSendMenuTree(proxy, nameOwner, args) {
		let items = [];
		try {
			items = JSON.parse(args[0]);
		} catch (e) {
			console.warn(`[global-menu] daemon sent an unreadable menu tree: ${e.message}`);
		}
		for (const callback of this.listeners['SendMenuTree'])
			callback(items);
	}

	_onRequestWindowActions() {
		this._currentWindow = new WindowActions();
		this._proxy.ListWindowActionsRemote(this._currentWindow.getActions());
	}

	_onActivateWindowAction(proxy, nameOwner, args) {
		this._currentWindow?.doAction(args[0]);
	}
}

export default class PulsarosGlobalMenuExtension extends Extension {
	enable() {
		// Ensure global.backend provides get_default_seat for virtual keyboard synthesis (GNOME 51 compatibility)
		try {
			const stageContext = (typeof global !== 'undefined' && global.stage)
				? (typeof global.stage.get_context === 'function' ? global.stage.get_context() : global.stage.context)
				: null;
			const realBackend = stageContext && typeof stageContext.get_backend === 'function'
				? stageContext.get_backend()
				: null;
			if (realBackend) {
				if (!global.backend) {
					global.backend = realBackend;
				} else if (typeof global.backend.get_default_seat !== 'function') {
					global.backend.get_default_seat = () => realBackend.get_default_seat();
				}
			}
		} catch (e) {
			console.error('[GlobalMenu] Failed to initialize backend seat provider:', e);
		}

		this._settings = this.getSettings();
		this._settingsHandlerIds = [];
		this._activePowerDialog = null;

		// 1. Pulsar Apple Logo Button at the leftmost panel position
		try {
			this._appleLogoButton = new PulsarLogoButton(this);
			Main.panel.addToStatusArea('pulsaros-apple-menu', this._appleLogoButton, 0, 'left');
		} catch (e) {
			console.error("[GlobalMenu] Failed to create Apple logo button:", e);
		}

		// 2. LockScreen Overlay
		try {
			this._lockScreenOverlay = new LockScreen(this);
			Main.uiGroup.add_child(this._lockScreenOverlay);

			// Native screen lock integration.
			//
			// Ctrl+L / Super+L are handled by gsd-media-keys, which calls
			// org.gnome.ScreenSaver.Lock() -> ScreenShield.LockAsync() ->
			// Main.screenShield.lock(). We must NOT register a competing
			// keybinding here: the previous attempt failed silently and hid
			// the real (native) path. Instead we redirect the native
			// ScreenShield to the custom overlay while preserving its public
			// state and D-Bus contract (active, lock/unlock, and the
			// lock-screen-shown / active-changed / wake-up-screen signals).
			try {
				const shield = Main.screenShield;
				const overlay = this._lockScreenOverlay;

				if (shield && overlay) {
					// Save originals so disable() can restore them.
					this._origLock = shield.lock;
					this._origActivate = shield.activate;
					this._origDeactivate = shield.deactivate;
					this._origBecomeModal = shield._becomeModal;
					this._origActivateFade = shield._activateFade;
					this._origActiveDesc = Object.getOwnPropertyDescriptor(shield, 'active');

					// 1. Neutralize the native shield's own visuals and modal
					//    grab: it must never paint a black lightbox nor push a
					//    second modal grab on top of the custom overlay.
					//    Keep the idle active watch so user activity during
					//    the pre-lock idle fade still cancels _lockTimeoutId.
					shield._becomeModal = function () {};
					shield._activateFade = function () {
						try {
							if (shield._becameActiveId === 0 && shield.idleMonitor && shield._onUserBecameActive) {
								shield._becameActiveId = shield.idleMonitor.add_user_active_watch(
									shield._onUserBecameActive.bind(shield)
								);
							}
						} catch (e) {}
					};

					// 2. Report the overlay's locked state as the shield's
					//    active state so GetActive() and every consumer agree.
					Object.defineProperty(shield, 'active', {
						configurable: true,
						get: () => overlay._isLocked,
					});

					// 3. Wrap overlay.lock()/unlock() to keep the shield's
					//    private _isLocked flag and its signals in sync.
					overlay._pulsarosOrigLock = overlay.lock;
					overlay._pulsarosOrigUnlock = overlay.unlock;

					// Mirror exactly what the native _lockScreenShown() /
					// _completeDeactivate() do: update the private active
					// flag (so _syncInhibitor() releases/acquires the
					// "GNOME needs to lock the screen" delay inhibitor and
					// the locked state is consistent) and emit the public
					// signals the D-Bus ScreenSaver interface depends on
					// (active-changed -> ActiveChanged, lock-screen-shown ->
					// LockAsync resolves, wake-up-screen -> WakeUpScreen).
					const clearPendingShieldState = () => {
						try {
							if (shield._becameActiveId) {
								shield.idleMonitor?.remove_watch(shield._becameActiveId);
								shield._becameActiveId = 0;
							}
						} catch (e) {}
						try {
							if (shield._lockTimeoutId) {
								GLib.source_remove(shield._lockTimeoutId);
								shield._lockTimeoutId = 0;
							}
						} catch (e) {}
						try { shield._activationTime = 0; } catch (e) {}
					};

					const emitShieldSignals = locked => {
						clearPendingShieldState();
						try { shield._setLocked(locked); } catch (e) {}
						if (locked) {
							try { shield._setActive(true); } catch (e) {}
							try { shield.emit('lock-screen-shown'); } catch (e) {}
							// Unblank display immediately so the lockscreen, biometrics, and clock remain visible
							try { shield.emit('wake-up-screen'); } catch (e) {}
						} else {
							try { shield._setActive(false); } catch (e) {}
							try { shield.emit('wake-up-screen'); } catch (e) {}
						}
					};

					overlay.lock = function (...args) {
						const wasLocked = overlay._isLocked;
						overlay._pulsarosOrigLock.apply(overlay, args);
						if (!wasLocked && overlay._isLocked)
							emitShieldSignals(true);
					};
					overlay.unlock = function (...args) {
						const wasLocked = overlay._isLocked;
						overlay._pulsarosOrigUnlock.apply(overlay, args);
						if (wasLocked && !overlay._isLocked)
							emitShieldSignals(false);
					};

					// 4. Route the shield's public API to the overlay.
					shield.lock = () => {
						try { overlay.lock(); } catch (e) {}
						return true;
					};
					shield.activate = () => {
						try { overlay.lockAuto('shield.activate'); } catch (e) {}
					};
					shield.deactivate = () => {
						clearPendingShieldState();
						try { overlay.unlock(); } catch (e) {}
						return true;
					};
				}
			} catch (e) {
				console.error("[GlobalMenu] Failed to integrate screen lock:", e);
			}

			// Login1 Session Lock signal
			this._login1SessionLockId = Gio.DBus.system.signal_subscribe(
				'org.freedesktop.login1',
				'org.freedesktop.login1.Session',
				'Lock',
				null,
				null,
				Gio.DBusSignalFlags.NONE,
				() => {
					if (this._lockScreenOverlay) {
						this._lockScreenOverlay.lockAuto('login1 Session.Lock');
					}
				}
			);
		} catch (e) {
			console.error("[GlobalMenu] Failed to initialize lock screen:", e);
		}

		// 3. Prepare for sleep signal (cleanup dialogs)
		try {
			this._prepareForSleepId = Gio.DBus.system.signal_subscribe(
				'org.freedesktop.login1',
				'org.freedesktop.login1.Manager',
				'PrepareForSleep',
				'/org/freedesktop/login1',
				null,
				Gio.DBusSignalFlags.NONE,
				(connection, senderName, objectPath, interfaceName, signalName, parameters) => {
					if (this._activePowerDialog) {
						this._activePowerDialog._cleanup();
						this._activePowerDialog.close();
						this._activePowerDialog = null;
					}
					// On resume (aboutToSuspend === false) show the lockscreen
					// immediately, guaranteeing the shield is up after S3/S4
					// even if the pre-suspend lock was skipped.
					try {
						const args = parameters && typeof parameters.deepUnpack === 'function'
							? parameters.deepUnpack()
							: parameters;
						if (args && args[0] === false && this._lockScreenOverlay)
							this._lockScreenOverlay.lockAuto('resume');
					} catch (e) {}
				}
			);
		} catch (e) {}

		// 4. Live Wallpaper Manager
		try {
			this._desktopLiveWallpaperManager = new DesktopLiveWallpaperManager(this);
		} catch (e) {
			console.error("[GlobalMenu] Failed to start live wallpaper manager:", e);
		}

		// 5. macOS Fullscreen Spaces Manager
		try {
			this._macOSFullscreenManager = new MacOSFullscreenManager(this);
		} catch (e) {
			console.error("[GlobalMenu] Failed to start fullscreen manager:", e);
		}

		// 6. Native Menus & Shortcuts Manager
		this._daemon = new DaemonManager();
		this._daemon.start();
		this._proxy = new DaemonProxy();

		KeySynth.setDebug(this._settings.get_boolean('debug-shortcut-menus'));
		this._store = new ShortcutStore(
			this.dir.get_child('shortcuts'),
			Gio.File.new_for_path(GLib.build_filenamev(
				[GLib.get_user_config_dir(), 'global-menu', 'shortcuts']))
		);
		this._store.load();

		this._appearance = createAppearanceManager(this._settings);
		this._fallback = this._settings.get_boolean('enable-fallback-menu')
			? new FallbackMenu(this.uuid) : null;
		this._menubar = new MenuBar(this._proxy, this._fallback, this.uuid, this._store, this._settings);

		this._watch('enable-fallback-menu', () => this._toggleFallback());
		this._watch('shortcuts-revision', () => {
			this._store.load();
			this._menubar.refresh();
		});
		this._watch('debug-shortcut-menus', () => {
			KeySynth.setDebug(this._settings.get_boolean('debug-shortcut-menus'));
		});

		// 7. Auto-sync MacTahoe Light / Dark theme & show logout countdown prompt
		try {
			this._ifaceSettings = new Gio.Settings({ schema_id: 'org.gnome.desktop.interface' });
			let userThemeSource = Gio.SettingsSchemaSource.get_default();
			this._userThemeSettings = (userThemeSource && userThemeSource.lookup('org.gnome.shell.extensions.user-theme', true))
				? new Gio.Settings({ schema_id: 'org.gnome.shell.extensions.user-theme' })
				: null;

			this._activeThemePrompt = null;
			let lastScheme = this._ifaceSettings.get_string('color-scheme');

			this._syncThemes = (interactive = false) => {
				let colorScheme = this._ifaceSettings.get_string('color-scheme');
				let targetTheme = (colorScheme === 'prefer-dark') ? 'MacTahoe-Dark' : 'MacTahoe-Light';
				let targetIcons = (colorScheme === 'prefer-dark') ? 'MacTahoe-blue-dark' : 'MacTahoe-blue-light';
				
				let currentGtk = this._ifaceSettings.get_string('gtk-theme');
				if (currentGtk !== targetTheme) {
					this._ifaceSettings.set_string('gtk-theme', targetTheme);
				}
				let currentIcons = this._ifaceSettings.get_string('icon-theme');
				if (GLib.file_test('/usr/share/icons/PulsarSymbols', GLib.FileTest.IS_DIR)) {
					targetIcons = 'PulsarSymbols';
				}
				// The user's tinted icon theme (pulsaros-tint-icons) is not replaced by the default one.
				if (currentIcons !== targetIcons && !currentIcons.startsWith('Pulsar-Tinted')) {
					this._ifaceSettings.set_string('icon-theme', targetIcons);
				}

				if (this._userThemeSettings) {
					let currentShell = this._userThemeSettings.get_string('name');
					if (currentShell !== targetTheme) {
						this._userThemeSettings.set_string('name', targetTheme);
					}
				}

				if (interactive) {
					if (this._activeThemePrompt) {
						try {
							this._activeThemePrompt._cleanup();
							this._activeThemePrompt.close();
						} catch (e) {}
						this._activeThemePrompt = null;
					}
					this._activeThemePrompt = new ThemeLogoutPromptDialog();
					this._activeThemePrompt.open();
				}
			};

			this._colorSchemeChangeId = this._ifaceSettings.connect('changed::color-scheme', () => {
				let current = this._ifaceSettings.get_string('color-scheme');
				if (current !== lastScheme) {
					lastScheme = current;
					this._syncThemes(true);
				}
			});
			this._syncThemes(false);

			// Re-assert the Pulsar theme if a glass/blur extension toggles state.
			this._glassStateId = Main.extensionManager.connect('extension-state-changed', (_mgr, extension) => {
				if (extension && GLASS_UUIDS.includes(extension.uuid))
					this._syncThemes(false);
			});
		} catch (e) {
			console.error("[GlobalMenu] Theme sync error:", e);
		}

		// Hook SystemActions & EndSessionDialog so Restart, Suspend, Log Out, and
		// Shut Down anywhere in GNOME always use Pulsar's fadeToBlack without
		// showing GNOME's native EndSessionDialog.
		try {
			const sysActions = SystemActions.getDefault();
			this._origSysActions = {
				activatePowerOff: sysActions.activatePowerOff.bind(sysActions),
				activateRestart: sysActions.activateRestart?.bind(sysActions),
				activateLogout: sysActions.activateLogout.bind(sysActions),
				activateSuspend: sysActions.activateSuspend.bind(sysActions),
			};
			sysActions.activatePowerOff = () => {
				if (global._pulsarTriggerPowerAction) global._pulsarTriggerPowerAction('power-off');
				else this._origSysActions.activatePowerOff();
			};
			if (sysActions.activateRestart) {
				sysActions.activateRestart = () => {
					if (global._pulsarTriggerPowerAction) global._pulsarTriggerPowerAction('restart');
					else this._origSysActions.activateRestart();
				};
			}
			sysActions.activateLogout = () => {
				if (global._pulsarTriggerPowerAction) global._pulsarTriggerPowerAction('logout');
				else this._origSysActions.activateLogout();
			};
			sysActions.activateSuspend = () => {
				if (global._pulsarTriggerPowerAction) global._pulsarTriggerPowerAction('suspend');
				else this._origSysActions.activateSuspend();
			};

			if (Main.endSessionDialog && typeof Main.endSessionDialog.open === 'function') {
				this._origEndSessionOpen = Main.endSessionDialog.open.bind(Main.endSessionDialog);
				Main.endSessionDialog.open = (type, ...rest) => {
					if (global._pulsarTriggerPowerAction) {
						// 0=logout, 1=shutdown, 2=restart, 3=restart-update
						const act = type === 0 ? 'logout' : (type === 2 || type === 3) ? 'restart' : 'power-off';
						global._pulsarTriggerPowerAction(act);
						return true;
					}
					return this._origEndSessionOpen(type, ...rest);
				};
			}
		} catch (e) {
			console.error("[GlobalMenu] SystemActions/EndSessionDialog hook error:", e);
		}

		// (macOS Fullscreen Spaces & Top Bar Auto-hide is started in step 5 above.)
	}

	disable() {
		// Never leave a black overlay behind if the extension is reloaded
		// while a session/power transition is in progress.
		cancelFade();

		if (this._origSysActions) {
			try {
				const sysActions = SystemActions.getDefault();
				sysActions.activatePowerOff = this._origSysActions.activatePowerOff;
				if (this._origSysActions.activateRestart)
					sysActions.activateRestart = this._origSysActions.activateRestart;
				sysActions.activateLogout = this._origSysActions.activateLogout;
				sysActions.activateSuspend = this._origSysActions.activateSuspend;
			} catch (e) {}
			this._origSysActions = null;
		}
		if (this._origEndSessionOpen && Main.endSessionDialog) {
			try { Main.endSessionDialog.open = this._origEndSessionOpen; } catch (e) {}
			this._origEndSessionOpen = null;
		}

		if (this._activeThemePrompt) {
			try {
				this._activeThemePrompt._cleanup();
				this._activeThemePrompt.close();
			} catch (e) {}
			this._activeThemePrompt = null;
		}

		if (this._ifaceSettings && this._colorSchemeChangeId) {
			this._ifaceSettings.disconnect(this._colorSchemeChangeId);
			this._colorSchemeChangeId = 0;
		}

		if (this._glassStateId) {
			try { Main.extensionManager.disconnect(this._glassStateId); } catch (e) {}
			this._glassStateId = 0;
		}

		if (this._appleLogoButton) {
			this._appleLogoButton.destroy();
			this._appleLogoButton = null;
		}

		if (Main.screenShield) {
			const shield = Main.screenShield;
			if (this._origLock) {
				shield.lock = this._origLock;
				this._origLock = null;
			}
			if (this._origActivate) {
				shield.activate = this._origActivate;
				this._origActivate = null;
			}
			if (this._origDeactivate) {
				shield.deactivate = this._origDeactivate;
				this._origDeactivate = null;
			}
			if (this._origBecomeModal) {
				shield._becomeModal = this._origBecomeModal;
				this._origBecomeModal = null;
			}
			if (this._origActivateFade) {
				shield._activateFade = this._origActivateFade;
				this._origActivateFade = null;
			}
			if (this._origActiveDesc) {
				try { Object.defineProperty(shield, 'active', this._origActiveDesc); } catch (e) {}
				this._origActiveDesc = null;
			} else {
				try { delete shield.active; } catch (e) {}
			}
		}

		if (this._lockScreenOverlay) {
			// Restore the overlay's own methods before it is destroyed.
			if (this._lockScreenOverlay._pulsarosOrigLock)
				this._lockScreenOverlay.lock = this._lockScreenOverlay._pulsarosOrigLock;
			if (this._lockScreenOverlay._pulsarosOrigUnlock)
				this._lockScreenOverlay.unlock = this._lockScreenOverlay._pulsarosOrigUnlock;
		}

		if (this._prepareForSleepId) {
			try { Gio.DBus.system.signal_unsubscribe(this._prepareForSleepId); } catch (e) {}
			this._prepareForSleepId = 0;
		}
		if (this._login1SessionLockId) {
			try { Gio.DBus.system.signal_unsubscribe(this._login1SessionLockId); } catch (e) {}
			this._login1SessionLockId = 0;
		}

		if (this._activePowerDialog) {
			try {
				this._activePowerDialog._cleanup();
				this._activePowerDialog.close();
			} catch (e) {}
			this._activePowerDialog = null;
		}

		if (this._lockScreenOverlay) {
			Main.uiGroup.remove_child(this._lockScreenOverlay);
			this._lockScreenOverlay.destroy();
			this._lockScreenOverlay = null;
		}

		if (this._desktopLiveWallpaperManager) {
			this._desktopLiveWallpaperManager.destroy();
			this._desktopLiveWallpaperManager = null;
		}

		if (this._macOSFullscreenManager) {
			this._macOSFullscreenManager.destroy();
			this._macOSFullscreenManager = null;
		}

		for (const id of this._settingsHandlerIds)
			this._settings.disconnect(id);
		this._settingsHandlerIds = [];
		this._settings = null;

		this._appearance?.destroy();
		this._appearance = null;
		this._menubar?.destroy();
		this._menubar = null;
		this._fallback?.destroy();
		this._fallback = null;
		this._store = null;
		this._proxy?.destroy();
		this._proxy = null;
		this._daemon?.destroy();
		this._daemon = null;
		cancelPendingActions();
	}

	_toggleFallback() {
		if (this._settings.get_boolean('enable-fallback-menu')) {
			// Destroy the previous instance first. Creating a second FallbackMenu
			// re-registers the same panel roles (${uuid}-fallback-N) and
			// Main.panel.addToStatusArea() throws "Extension point conflict",
			// aborting the rebuild. This runs when enable-fallback-menu changes,
			// which also happens right after an update (recompiled schemas emit
			// changed:: for keys whose default moved).
			this._fallback?.destroy();
			this._fallback = new FallbackMenu(this.uuid);
			this._menubar.setFallback(this._fallback);
		} else {
			this._menubar.setFallback(null);
			this._fallback?.destroy();
			this._fallback = null;
		}
	}

	_watch(key, callback) {
		this._settingsHandlerIds.push(
			this._settings.connect(`changed::${key}`, callback));
	}
}
