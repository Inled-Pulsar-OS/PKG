import * as PanelMenu from 'resource:///org/gnome/shell/ui/panelMenu.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as ModalDialog from 'resource:///org/gnome/shell/ui/modalDialog.js';
import St from 'gi://St';
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Pango from 'gi://Pango';
import * as Appearance from './appearance.js';
import {fadeToBlack} from './fadeTransition.js';
import {gettext as _} from 'resource:///org/gnome/shell/extensions/extension.js';


const AboutDialog = GObject.registerClass({
    GTypeName: 'PulsarosAboutDialog'
}, class AboutDialog extends ModalDialog.ModalDialog {
    _init(osName, osVersion, hostName, cpuModel, memTotal, gpuModel, diskInfo) {
        let isDark = true;
        try {
            let ifaceSettings = new Gio.Settings({ schema_id: 'org.gnome.desktop.interface' });
            isDark = ifaceSettings.get_string('color-scheme') === 'prefer-dark';
        } catch (e) {}

        let themeClass = isDark ? 'pulsaros-about-dark' : 'pulsaros-about-light';
        super._init({ styleClass: `pulsaros-about-dialog ${themeClass}` });

        let mainBox = new St.BoxLayout({
            orientation: Clutter.Orientation.VERTICAL,
            style_class: 'pulsaros-about-mainbox'
        });
        this.contentLayout.add_child(mainBox);

        // Add a nice Logo at the top
        let logoTexture = new St.Icon({
            icon_name: 'pulsar-logo',
            icon_size: 96,
            style_class: 'pulsaros-about-logo',
            x_align: Clutter.ActorAlign.CENTER
        });
        
        let logoBox = new St.BoxLayout({
            style_class: 'pulsaros-about-logobox',
            x_align: Clutter.ActorAlign.CENTER
        });
        logoBox.add_child(logoTexture);
        mainBox.add_child(logoBox);

        // Title
        let titleLabel = new St.Label({
            text: osName || "Pulsar OS",
            style_class: 'pulsaros-about-title',
            x_align: Clutter.ActorAlign.CENTER
        });
        titleLabel.clutter_text.line_wrap = true;
        titleLabel.clutter_text.line_wrap_mode = Pango.WrapMode.WORD;
        titleLabel.clutter_text.ellipsize = Pango.EllipsizeMode.NONE;
        titleLabel.clutter_text.selectable = true;
        mainBox.add_child(titleLabel);

        // Version Info
        let verLabel = new St.Label({
            text: `${_('Version')} ${osVersion}`,
            style_class: 'pulsaros-about-subtitle',
            x_align: Clutter.ActorAlign.CENTER
        });
        verLabel.clutter_text.selectable = true;
        mainBox.add_child(verLabel);

        // Details Grid/Table
        let detailsBox = new St.BoxLayout({
            orientation: Clutter.Orientation.VERTICAL,
            style_class: 'pulsaros-about-details'
        });
        mainBox.add_child(detailsBox);

        let addDetail = (label, value) => {
            let row = new St.BoxLayout({
                orientation: Clutter.Orientation.HORIZONTAL,
                style_class: 'pulsaros-about-row'
            });
            let lbl = new St.Label({
                text: label,
                style_class: 'pulsaros-about-row-label',
                width: 140
            });
            let val = new St.Label({
                text: value,
                style_class: 'pulsaros-about-row-value'
            });
            val.clutter_text.selectable = true;
            row.add_child(lbl);
            row.add_child(val);
            detailsBox.add_child(row);
        };

        addDetail(_('Device Name:'), hostName);
        addDetail(_('Processor:'), cpuModel);
        addDetail(_('Memory:'), memTotal);
        addDetail(_('Graphics:'), gpuModel);
        addDetail(_('Storage:'), diskInfo);

        // View Logs Button
        this.addButton({
            label: _('View Logs'),
            action: () => {
                try {
                    let logsDir = "/var/log/pulsaros";
                    let file = Gio.File.new_for_path(logsDir);
                    if (!file.query_exists(null)) {
                        GLib.mkdir_with_parents(logsDir, 0o755);
                    }
                    let context = global.create_app_launch_context(0, -1);
                    Gio.AppInfo.launch_default_for_uri(`file://${logsDir}`, context);
                } catch (e) {
                    logError(e);
                }
            }
        });

        // Copy Info Button
        this.addButton({
            label: _('Copy Info'),
            action: () => {
                let clipboardText = `${osName || "Pulsar OS"}\n` +
                                    `Version: ${osVersion}\n` +
                                    `Device Name: ${hostName}\n` +
                                    `Processor: ${cpuModel}\n` +
                                    `Memory: ${memTotal}\n` +
                                    `Graphics: ${gpuModel}\n` +
                                    `Storage: ${diskInfo}`;
                St.Clipboard.get_default().set_text(St.ClipboardType.CLIPBOARD, clipboardText);
            }
        });

        // Close Button
        this.addButton({
            label: _('Close'),
            action: () => {
                this.close();
            },
            key: Clutter.KEY_Escape
        });
    }
});

const PowerConfirmDialog = GObject.registerClass({
    GTypeName: 'PulsarosPowerConfirmDialog'
}, class PowerConfirmDialog extends ModalDialog.ModalDialog {
    _init(actionType, callback) {
        super._init({ styleClass: 'pulsaros-power-dialog' });

        this._actionType = actionType; // 'shutdown' | 'restart'
        this._callback = callback;
        this._restoreSession = false;
        this._countdown = 60;
        this._timerId = 0;
        this._progressTimerId = 0;

        let mainBox = new St.BoxLayout({
            orientation: Clutter.Orientation.VERTICAL,
            style_class: 'pulsaros-power-mainbox'
        });
        this.contentLayout.add_child(mainBox);
        this._mainBox = mainBox;

        // Circular Icon Badge matching macOS Tahoe (properly centered)
        let circleBox = new St.Bin({
            style_class: 'pulsaros-power-circle-badge',
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.CENTER,
            x_expand: false,
            y_expand: false
        });
        let iconName = actionType === 'restart' ? 'system-restart-symbolic' : 'system-shutdown-symbolic';
        this._icon = new St.Icon({
            icon_name: iconName,
            icon_size: 32,
            style_class: 'pulsaros-power-circle-icon'
        });
        circleBox.set_child(this._icon);

        let iconContainer = new St.BoxLayout({
            orientation: Clutter.Orientation.HORIZONTAL,
            x_align: Clutter.ActorAlign.START,
            style_class: 'pulsaros-power-icon-container'
        });
        iconContainer.add_child(circleBox);
        mainBox.add_child(iconContainer);

        // Title (Left aligned, wrapping, full text)
        let isRestart = actionType === 'restart';
        let titleText = isRestart
            ? _('Are you sure you want to restart your computer now?')
            : _('Are you sure you want to shut down your computer now?');
        this._titleLabel = new St.Label({
            text: titleText,
            style_class: 'pulsaros-power-title',
            x_align: Clutter.ActorAlign.START
        });
        this._titleLabel.clutter_text.line_wrap = true;
        this._titleLabel.clutter_text.line_wrap_mode = Pango.WrapMode.WORD;
        this._titleLabel.clutter_text.ellipsize = Pango.EllipsizeMode.NONE;
        mainBox.add_child(this._titleLabel);

        // Subtitle / Countdown prompt (Left aligned, wrapping)
        let getDescText = (secs) => isRestart
            ? _('If you do nothing, the computer will restart automatically in %d seconds.').format(secs)
            : _('If you do nothing, the computer will shut down automatically in %d seconds.').format(secs);

        this._descLabel = new St.Label({
            text: getDescText(this._countdown),
            style_class: 'pulsaros-power-subtitle',
            x_align: Clutter.ActorAlign.START
        });
        this._descLabel.clutter_text.line_wrap = true;
        this._descLabel.clutter_text.line_wrap_mode = Pango.WrapMode.WORD;
        this._descLabel.clutter_text.ellipsize = Pango.EllipsizeMode.NONE;
        mainBox.add_child(this._descLabel);

        // Option Container (Reopen windows checkbox, left-aligned)
        this._optionBox = new St.BoxLayout({
            orientation: Clutter.Orientation.VERTICAL,
            style_class: 'pulsaros-power-option-box',
            x_align: Clutter.ActorAlign.START
        });
        mainBox.add_child(this._optionBox);

        // Checkbox Toggle Row
        let checkRow = new St.Button({
            style_class: 'pulsaros-power-checkbox-button',
            reactive: true,
            can_focus: true,
            toggle_mode: true,
            checked: false,
            x_align: Clutter.ActorAlign.START
        });

        let checkLayout = new St.BoxLayout({
            orientation: Clutter.Orientation.HORIZONTAL,
            style_class: 'pulsaros-power-checkbox-layout',
            y_align: Clutter.ActorAlign.CENTER
        });

        let checkIcon = new St.Icon({
            icon_name: 'checkbox-symbolic',
            icon_size: 18,
            style_class: 'pulsaros-power-checkbox-icon'
        });
        checkLayout.add_child(checkIcon);

        let checkLabel = new St.Label({
            text: _('Reopen windows when logging in'),
            style_class: 'pulsaros-power-checkbox-label',
            y_align: Clutter.ActorAlign.CENTER
        });
        checkLayout.add_child(checkLabel);

        checkRow.set_child(checkLayout);

        let syncCheck = (val) => {
            this._restoreSession = val;
            checkRow.checked = val;
            checkIcon.icon_name = val ? 'checkbox-checked-symbolic' : 'checkbox-symbolic';
            if (val) {
                checkIcon.add_style_pseudo_class('checked');
            } else {
                checkIcon.remove_style_pseudo_class('checked');
            }
        };

        checkRow.connect('clicked', () => {
            syncCheck(!this._restoreSession);
        });

        this._optionBox.add_child(checkRow);

        // Cancel Button
        this._cancelBtn = this.addButton({
            label: _('Cancel'),
            action: () => {
                this._cleanup();
                this.close();
            },
            key: Clutter.KEY_Escape
        });
        if (this._cancelBtn && this._cancelBtn.add_style_class_name) {
            this._cancelBtn.add_style_class_name('pulsaros-power-cancel-btn');
        }

        // Action Button (Restart / Shut Down)
        let actionLabel = isRestart ? _('Restart') : _('Shut Down');
        this._actionBtn = this.addButton({
            label: actionLabel,
            action: () => {
                let restore = this._restoreSession;
                if (restore) {
                    this._showProgressState();
                } else {
                    this._cleanup();
                    this.close();
                    if (this._callback) {
                        this._callback(false);
                    }
                }
            },
            default: true
        });
        if (this._actionBtn && this._actionBtn.add_style_class_name) {
            this._actionBtn.add_style_class_name('pulsaros-power-confirm-btn');
        }

        // 60-Second live countdown timer
        this._timerId = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 1, () => {
            this._countdown--;
            if (this._countdown <= 0) {
                this._timerId = 0;
                let restore = this._restoreSession;
                if (restore) {
                    this._showProgressState();
                } else {
                    this._cleanup();
                    this.close();
                    if (this._callback) {
                        this._callback(false);
                    }
                }
                return GLib.SOURCE_REMOVE;
            }
            this._descLabel.text = getDescText(this._countdown);
            return GLib.SOURCE_CONTINUE;
        });
    }

    _cleanup() {
        if (this._timerId > 0) {
            GLib.source_remove(this._timerId);
            this._timerId = 0;
        }
        if (this._progressTimerId > 0) {
            GLib.source_remove(this._progressTimerId);
            this._progressTimerId = 0;
        }
    }

    _showProgressState() {
        this._cleanup();
        // Hide interactive elements
        this._optionBox.hide();
        if (this._cancelBtn) this._cancelBtn.hide();
        if (this._actionBtn) this._actionBtn.hide();

        let isRestart = this._actionType === 'restart';
        this._titleLabel.text = isRestart ? _('Restarting…') : _('Shutting down…');
        this._descLabel.text = _('Saving session state to disk…');

        // Progress Container
        let progressBox = new St.BoxLayout({
            orientation: Clutter.Orientation.VERTICAL,
            style_class: 'pulsaros-power-progress-container',
            x_align: Clutter.ActorAlign.CENTER
        });
        this._mainBox.add_child(progressBox);

        // Progress Bar Background
        let progressBg = new St.BoxLayout({
            style_class: 'pulsaros-power-progress-bg',
            x_align: Clutter.ActorAlign.START
        });

        let progressFill = new St.Widget({
            style_class: 'pulsaros-power-progress-fill',
            width: 20
        });
        progressBg.add_child(progressFill);
        progressBox.add_child(progressBg);

        // Progress Status Text
        let statusLabel = new St.Label({
            text: _('Preparing memory and application snapshot…'),
            style_class: 'pulsaros-power-progress-status',
            x_align: Clutter.ActorAlign.CENTER
        });
        progressBox.add_child(statusLabel);

        let noteLabel = new St.Label({
            text: isRestart
                ? _('The computer will restart automatically. Your session will be restored on next boot.')
                : _('The computer will power off automatically. Your session will be restored on next boot.'),
            style_class: 'pulsaros-power-progress-note',
            x_align: Clutter.ActorAlign.CENTER
        });
        progressBox.add_child(noteLabel);

        // Animate progress bar smoothly
        let startTime = GLib.get_monotonic_time();
        let totalBgWidth = 380;
        let powerTriggered = false;

        this._progressTimerId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 80, () => {
            let elapsedSec = (GLib.get_monotonic_time() - startTime) / 1000000;
            
            // Smooth asymptotic progress animation
            let progress = Math.min(0.95, 1 - Math.exp(-elapsedSec / 2.5));
            let currentWidth = Math.max(20, Math.floor(totalBgWidth * progress));
            progressFill.set_width(currentWidth);

            if (elapsedSec > 0.8 && elapsedSec < 2.0) {
                statusLabel.text = _('Syncing system state and VRAM to disk…');
            } else if (elapsedSec >= 2.0) {
                statusLabel.text = _('Writing memory snapshot to SSD…');
            }

            // Trigger the power action and close modal immediately so snapshot is clean
            if (elapsedSec >= 0.4 && !powerTriggered) {
                powerTriggered = true;
                if (this._callback) {
                    this._callback(true);
                }
                this._cleanup();
                this.close();
            }

            return GLib.SOURCE_CONTINUE;
        });
    }

    destroy() {
        this._cleanup();
        super.destroy();
    }
});

export const ThemeLogoutPromptDialog = GObject.registerClass({
    GTypeName: 'PulsarosThemeLogoutPromptDialog'
}, class ThemeLogoutPromptDialog extends ModalDialog.ModalDialog {
    _init() {
        super._init({ styleClass: 'pulsaros-power-dialog' });

        this._countdown = 6;
        this._timerId = 0;

        let mainBox = new St.BoxLayout({
            orientation: Clutter.Orientation.VERTICAL,
            style_class: 'pulsaros-power-mainbox'
        });
        this.contentLayout.add_child(mainBox);

        // Icon Header
        let iconContainer = new St.BoxLayout({
            style_class: 'pulsaros-power-icon-container',
            x_align: Clutter.ActorAlign.CENTER
        });
        let circleBadge = new St.Bin({
            style_class: 'pulsaros-power-circle-badge',
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.CENTER,
            x_expand: false,
            y_expand: false
        });
        let icon = new St.Icon({
            icon_name: 'preferences-desktop-theme-symbolic',
            icon_size: 32,
            style_class: 'pulsaros-power-circle-icon'
        });
        circleBadge.set_child(icon);
        iconContainer.add_child(circleBadge);
        mainBox.add_child(iconContainer);

        // Title
        let titleLabel = new St.Label({
            text: _('Appearance Changed'),
            style_class: 'pulsaros-theme-prompt-title',
            x_align: Clutter.ActorAlign.CENTER
        });
        mainBox.add_child(titleLabel);

        // Description
        let getDescText = (sec) => {
            let t = _('Logging out in %d seconds to apply the new appearance completely.').format(sec);
            return t || `Se cerrará la sesión en ${sec} segundos para aplicar el nuevo tema por completo.`;
        };

        this._descLabel = new St.Label({
            text: getDescText(this._countdown),
            style_class: 'pulsaros-theme-prompt-subtitle',
            x_align: Clutter.ActorAlign.CENTER
        });
        mainBox.add_child(this._descLabel);

        // Cancel Button
        this._cancelBtn = this.addButton({
            label: _('Cancel'),
            action: () => {
                this._cleanup();
                this.close();
            },
            key: Clutter.KEY_Escape
        });
        if (this._cancelBtn && this._cancelBtn.add_style_class_name) {
            this._cancelBtn.add_style_class_name('pulsaros-power-cancel-btn');
        }

        // Action Button
        this._actionBtn = this.addButton({
            label: _('Log Out Now'),
            action: () => {
                this._cleanup();
                this.close();
                this._executeLogout();
            },
            default: true
        });
        if (this._actionBtn && this._actionBtn.add_style_class_name) {
            this._actionBtn.add_style_class_name('pulsaros-power-confirm-btn');
        }

        this._timerId = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 1, () => {
            this._countdown--;
            if (this._countdown <= 0) {
                this._timerId = 0;
                this._cleanup();
                this.close();
                this._executeLogout();
                return GLib.SOURCE_REMOVE;
            }
            this._descLabel.text = getDescText(this._countdown);
            return GLib.SOURCE_CONTINUE;
        });
    }

    _executeLogout() {
        fadeToBlack(() => {
            try {
                GLib.spawn_command_line_async("gnome-session-quit --logout --no-prompt");
            } catch (e) {
                console.error("[GlobalMenu] Logout error:", e);
            }
        }, true);
    }

    _cleanup() {
        if (this._timerId > 0) {
            GLib.source_remove(this._timerId);
            this._timerId = 0;
        }
    }

    destroy() {
        this._cleanup();
        super.destroy();
    }
});

export const PulsarLogoButton = GObject.registerClass({
    GTypeName: 'PulsarLogoButton',
}, class PulsarLogoButton extends PanelMenu.Button {
    _init(extension) {
        super._init(0.0, 'Pulsar Apple Menu', false);
        this._extension = extension;
        this._pulsarAppleLogo = true;

        let iconFile = Gio.File.new_for_path(extension.dir.get_path() + '/pulsar-white-sf.png');
        let fileIcon = new Gio.FileIcon({ file: iconFile });
        this.icon = new St.Icon({
            gicon: fileIcon,
            style_class: 'global-menu-logo-icon'
        });
        this.add_child(this.icon);

        this._globalMenuButton = true;
        this.menu.actor.add_style_class_name('global-menu-popup');

        this._buildMenu();

        this.menu.connect('open-state-changed', (menu, open) => {
            if (open) {
                Appearance.onMenuOpened(this);
            }
        });
        Appearance.registerButton(this);
    }

    _openUri(uri) {
        try {
            Gio.AppInfo.launch_default_for_uri(uri, null);
        } catch (e) {
            console.error('[GlobalMenu] Failed to open URI ' + uri, e);
        }
    }

    _buildMenu() {
        let aboutItem = new PopupMenu.PopupMenuItem(_('About Pulsar OS'));
        aboutItem.connect('activate', () => {
            let hostName = GLib.get_host_name();
            let memTotal = 'N/A';
            try {
                let [ok, content] = GLib.file_get_contents('/proc/meminfo');
                if (ok) {
                    let contentStr = new TextDecoder().decode(content);
                    let match = contentStr.match(/MemTotal:\s+(\d+)\s+kB/);
                    if (match) {
                        let gb = (parseInt(match[1]) / 1024 / 1024).toFixed(1);
                        memTotal = gb + ' GB';
                    }
                }
            } catch (e) {}

            let cpuModel = 'Unknown CPU';
            try {
                let [ok, content] = GLib.file_get_contents('/proc/cpuinfo');
                if (ok) {
                    let contentStr = new TextDecoder().decode(content);
                    let match = contentStr.match(/model name\s+:\s+(.+)/);
                    if (match) cpuModel = match[1].trim();
                }
            } catch (e) {}

            let gpuModel = 'Unknown GPU';
            try {
                let [success, stdout] = GLib.spawn_command_line_sync('lspci');
                if (success) {
                    let stdoutStr = new TextDecoder().decode(stdout);
                    for (let line of stdoutStr.split('\n')) {
                        if (line.match(/VGA compatible controller|3D controller|Display controller/i)) {
                            let parts = line.split(': ');
                            if (parts.length > 1) gpuModel = parts[1].trim();
                            break;
                        }
                    }
                }
            } catch (e) {}

            let diskInfo = 'N/A';
            try {
                let [success, stdout] = GLib.spawn_command_line_sync('df -h /');
                if (success) {
                    let stdoutStr = new TextDecoder().decode(stdout);
                    let dlines = stdoutStr.split('\n');
                    if (dlines.length > 1) {
                        let parts = dlines[1].split(/\s+/);
                        if (parts.length > 4) diskInfo = parts[1] + ' (' + parts[3] + ' available)';
                    }
                }
            } catch (e) {}

            let osName = 'Pulsar OS Bitten Fruit 2.0-preview';
            let osVersion = '2.0-preview';
            try {
                let [ok, content] = GLib.file_get_contents('/etc/os-release');
                if (ok) {
                    let contentStr = new TextDecoder().decode(content);
                    let prettyNameMatch = contentStr.match(/^PRETTY_NAME="?([^"\n]+)"?/m);
                    let verMatch = contentStr.match(/^VERSION="?([^"\n]+)"?/m);
                    if (prettyNameMatch) osName = prettyNameMatch[1];
                    if (verMatch) osVersion = verMatch[1];
                }
            } catch (e) {}

            let dialog = new AboutDialog(osName, osVersion, hostName, cpuModel, memTotal, gpuModel, diskInfo);
            dialog.open();
        });
        this.menu.addMenuItem(aboutItem);

        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        let settingsItem = new PopupMenu.PopupMenuItem(_('System Settings...'));
        settingsItem.connect('activate', () => {
            try {
                let app = Gio.AppInfo.create_from_commandline('gnome-control-center', 'GNOME Settings', Gio.AppInfoCreateFlags.NONE);
                app.launch([], null);
            } catch (e) {
                console.error('[GlobalMenu] Failed to open GNOME Settings:', e);
            }
        });
        this.menu.addMenuItem(settingsItem);

        let appStoreItem = new PopupMenu.PopupMenuItem(_('App Store...'));
        appStoreItem.connect('activate', () => {
            try {
                let app = Gio.AppInfo.create_from_commandline('es.inled.AppInstall', 'App Store', Gio.AppInfoCreateFlags.NONE);
                app.launch([], null);
            } catch (e) {
                this._openUri('appstream://org.gnome.Software');
            }
        });
        this.menu.addMenuItem(appStoreItem);

        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        let lockItem = new PopupMenu.PopupMenuItem(_('Lock Screen'));
        lockItem.connect('activate', () => {
            if (this._extension._lockScreenOverlay) {
                this._extension._lockScreenOverlay.lock();
            } else {
                try {
                    let sm = new Gio.Settings({ schema_id: 'org.gnome.desktop.lockdown' });
                    Main.screenShield.lock(true);
                } catch (e) {}
            }
        });
        this.menu.addMenuItem(lockItem);

        let logoutItem = new PopupMenu.PopupMenuItem(_('Log Out...'));
        logoutItem.connect('activate', () => {
            this._logoutSession();
        });
        this.menu.addMenuItem(logoutItem);

        let sleepItem = new PopupMenu.PopupMenuItem(_('Sleep'));
        sleepItem.connect('activate', () => {
            this._login1Action('Suspend', 'systemctl suspend');
        });
        this.menu.addMenuItem(sleepItem);

        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        let restartItem = new PopupMenu.PopupMenuItem(_('Restart...'));
        restartItem.connect('activate', () => {
            let dialog = new PowerConfirmDialog('restart', () => {
                this._login1Action('Reboot', 'systemctl reboot');
            });
            this._extension._activePowerDialog = dialog;
            dialog.open();
        });
        this.menu.addMenuItem(restartItem);

        let shutdownItem = new PopupMenu.PopupMenuItem(_('Shut Down...'));
        shutdownItem.connect('activate', () => {
            this.triggerPowerAction('shutdown');
        });
        this.menu.addMenuItem(shutdownItem);

        global._pulsarTriggerPowerAction = (action) => this.triggerPowerAction(action);
    }

    // Call a D-Bus method straight on the bus connection instead of going
    // through a Gio.DBusProxy. A proxy resolves the well-known name
    // asynchronously (init()), but call_sync() was invoked immediately after
    // init(), so the proxy often had no name owner yet and returned
    // "ServiceUnknown: The name org.gnome.SessionManager was not provided by
    // any .service files". org.gnome.SessionManager is owned by the running
    // gnome-session process and has no activatable .service file, so that race
    // made log out fail intermittently (looking like the session needed a
    // reboot). A direct call_sync on the bus routes by well-known name and has
    // no such race.
    _dbusCallSync(bus, busName, objectPath, interfaceName, methodName, parameters = null) {
        // GJS expects reply_type before the flags (9 arguments in total).
        return bus.call_sync(busName, objectPath, interfaceName, methodName,
            parameters, null, Gio.DBusCallFlags.NONE, -1, null);
    }

    _logoutSession() {
        fadeToBlack(() => {
            try {
                // Logout mode 1 = no confirmation dialog (avoid GNOME native dialog behind black overlay)
                this._dbusCallSync(Gio.DBus.session,
                    'org.gnome.SessionManager', '/org/gnome/SessionManager',
                    'org.gnome.SessionManager', 'Logout', GLib.Variant.new('(u)', [1]));
                return;
            } catch (e) {
                console.error('[GlobalMenu] Logout via D-Bus failed, falling back to gnome-session-quit:', e);
            }
            try {
                GLib.spawn_command_line_async('gnome-session-quit --logout --no-prompt');
                return;
            } catch (e) {
                console.error('[GlobalMenu] gnome-session-quit failed:', e);
            }
            try {
                const sid = GLib.getenv('XDG_SESSION_ID');
                if (sid)
                    GLib.spawn_command_line_async(`loginctl terminate-session ${sid}`);
            } catch (e) {
                console.error('[GlobalMenu] loginctl terminate-session failed:', e);
            }
        }, true);
    }

    // login1 (system) actions, with a CLI fallback so a polkit/D-Bus hiccup never
    // leaves the user without a way to suspend/reboot/power off. The screen fades
    // to black first; fadeTransition fades it back in automatically on resume.
    _login1Action(methodName, cliFallback) {
        const keepBlack = methodName !== 'Suspend';
        fadeToBlack(() => {
            try {
                // interactive = false so Polkit never pops up a hidden dialog behind the black overlay
                this._dbusCallSync(Gio.DBus.system,
                    'org.freedesktop.login1', '/org/freedesktop/login1',
                    'org.freedesktop.login1.Manager', methodName, GLib.Variant.new('(b)', [false]));
                return;
            } catch (e) {
                console.error(`[GlobalMenu] ${methodName} via D-Bus failed, falling back to "${cliFallback}":`, e);
            }
            try {
                GLib.spawn_command_line_async(cliFallback);
            } catch (e) {
                console.error(`[GlobalMenu] "${cliFallback}" failed:`, e);
            }
        }, keepBlack);
    }

    triggerPowerAction(action) {
        switch (action) {
            case 'lock-screen':
            case 'lock':
                if (this._extension._lockScreenOverlay) {
                    this._extension._lockScreenOverlay.lock();
                } else {
                    try { Main.screenShield.lock(true); } catch (_) {}
                }
                break;
            case 'logout':
                this._logoutSession();
                break;
            case 'suspend':
            case 'sleep':
                this._login1Action('Suspend', 'systemctl suspend');
                break;
            case 'restart':
            case 'reboot': {
                let dialog = new PowerConfirmDialog('restart', () => {
                    this._login1Action('Reboot', 'systemctl reboot');
                });
                this._extension._activePowerDialog = dialog;
                dialog.open();
                break;
            }
            case 'power-off':
            case 'poweroff':
            case 'shutdown': {
                let dialog = new PowerConfirmDialog('shutdown', () => {
                    this._login1Action('PowerOff', 'systemctl poweroff');
                });
                this._extension._activePowerDialog = dialog;
                dialog.open();
                break;
            }
        }
    }

    destroy() {
        if (global._pulsarTriggerPowerAction) {
            global._pulsarTriggerPowerAction = null;
        }
        super.destroy();
    }
});
