//! GNOME system-commands provider. Commands run as argv (never a shell string).
use crate::i18n::{tr, tr_noop};
use std::collections::HashMap;
use std::process::Command as Proc;

/// Checked when the probe's stdout contains `contains` (trimmed, case-insensitive).
#[derive(Clone, Debug, PartialEq)]
pub struct StateProbe {
    pub argv: Vec<String>,
    pub contains: String,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Command {
    pub id: String,
    pub title: String,
    pub breadcrumb: String,
    pub keywords: Vec<String>,
    pub icon: String,
    pub argv: Vec<String>,
    pub confirm: bool,
    pub state: Option<StateProbe>,
}

/// Runs argv, returns stdout on success. Injectable for tests.
pub type Runner = dyn Fn(&[String]) -> Option<String>;

pub fn system_runner(argv: &[String]) -> Option<String> {
    let (cmd, args) = argv.split_first()?;
    let out = Proc::new(cmd).args(args).output().ok()?;
    out.status.success().then(|| String::from_utf8_lossy(&out.stdout).into_owned())
}

pub fn probe(cmd: &Command, runner: &Runner) -> Option<bool> {
    let p = cmd.state.as_ref()?;
    let out = runner(&p.argv)?;
    Some(out.trim().to_lowercase().contains(&p.contains.to_lowercase()))
}

/// `id -> checked` for every command that has a probe and whose probe ran.
pub fn probe_states(cmds: &[Command], runner: &Runner) -> HashMap<String, bool> {
    cmds.iter().filter_map(|c| probe(c, runner).map(|b| (c.id.clone(), b))).collect()
}

fn v(a: &[&str]) -> Vec<String> {
    a.iter().map(|s| s.to_string()).collect()
}

struct B(Vec<Command>);

impl B {
    fn add(&mut self, id: &str, title: &str, crumb: &str, kw: &str, icon: &str, argv: &[&str]) -> usize {
        self.0.push(Command {
            id: format!("gnome:{id}"),
            title: title.into(),
            breadcrumb: crumb.into(),
            keywords: kw.split_whitespace().map(String::from).collect(),
            icon: icon.into(),
            argv: v(argv),
            confirm: false,
            state: None,
        });
        self.0.len() - 1
    }
    fn panel(&mut self, id: &str, title: &str, panel: &str, kw: &str, icon: &str) {
        self.add(&format!("settings.{id}"), title, &format!("{} > {title}", tr("Settings")), kw, icon, &["gnome-control-center", panel]);
    }
    #[allow(clippy::too_many_arguments)]
    fn gset(&mut self, id: &str, title: &str, crumb: &str, kw: &str, icon: &str, schema: &str, key: &str, val: &str) {
        let i = self.add(id, title, crumb, kw, icon, &["gsettings", "set", schema, key, val]);
        self.0[i].state = Some(StateProbe { argv: v(&["gsettings", "get", schema, key]), contains: val.into() });
    }
    fn confirm(&mut self, i: usize) {
        self.0[i].confirm = true;
    }
}

/// Pieces of the breadcrumbs ("Network > Wi-Fi > On"), listed so they are extracted for translation.
#[allow(dead_code)]
const CRUMB_PARTS: &[&str] = &[
    tr_noop("Accessibility"),
    tr_noop("Airplane Mode"),
    tr_noop("Animations"),
    tr_noop("Appearance"),
    tr_noop("Area"),
    tr_noop("Auto-hide"),
    tr_noop("Battery Percentage"),
    tr_noop("Bluetooth"),
    tr_noop("Clock"),
    tr_noop("Dark Style"),
    tr_noop("Date & Time"),
    tr_noop("Disks"),
    tr_noop("Displays"),
    tr_noop("Do Not Disturb"),
    tr_noop("Dock"),
    tr_noop("Downloads"),
    tr_noop("Empty"),
    tr_noop("Extensions"),
    tr_noop("Files"),
    tr_noop("Hibernate"),
    tr_noop("Home"),
    tr_noop("Hot Corner"),
    tr_noop("Input"),
    tr_noop("Interactive"),
    tr_noop("Light Style"),
    tr_noop("Lock Screen"),
    tr_noop("Log Out"),
    tr_noop("Logs"),
    tr_noop("Mouse & Touchpad"),
    tr_noop("Multitasking"),
    tr_noop("Mute"),
    tr_noop("Natural Scrolling"),
    tr_noop("Network"),
    tr_noop("Night Light"),
    tr_noop("Notifications"),
    tr_noop("Off"),
    tr_noop("On"),
    tr_noop("Output"),
    tr_noop("Overview"),
    tr_noop("Power"),
    tr_noop("Restart"),
    tr_noop("Restart Files"),
    tr_noop("Screen"),
    tr_noop("Screenshot"),
    tr_noop("Seconds"),
    tr_noop("Settings"),
    tr_noop("Shell"),
    tr_noop("Shut Down"),
    tr_noop("Sleep"),
    tr_noop("Software"),
    tr_noop("Sound"),
    tr_noop("Switch User"),
    tr_noop("System"),
    tr_noop("System Monitor"),
    tr_noop("Tap to Click"),
    tr_noop("Terminal"),
    tr_noop("Tools"),
    tr_noop("Trash"),
    tr_noop("Tweaks"),
    tr_noop("Unmute"),
    tr_noop("Volume Down"),
    tr_noop("Volume Up"),
    tr_noop("Weekday"),
    tr_noop("Wi-Fi"),
    tr_noop("Window"),
];

/// Translates each piece of a breadcrumb written in English.
fn crumb(text: &str) -> String {
    text.split(" > ").map(|p| tr(p)).collect::<Vec<_>>().join(" > ")
}

const IFACE: &str = "org.gnome.desktop.interface";
const COLOR: &str = "org.gnome.settings-daemon.plugins.color";

fn user_dir(dir: Option<std::path::PathBuf>) -> String {
    dir.map_or_else(|| "/".into(), |d| d.to_string_lossy().into_owned())
}

/// All built-in commands (60+).
pub fn builtin() -> Vec<Command> {
    let mut b = B(Vec::new());

    // Settings panels
    for (id, title, panel, kw, icon) in [
        ("wifi", tr_noop("Wi-Fi"), "wifi", "wireless network internet", "network-wireless-symbolic"),
        ("network", tr_noop("Network"), "network", "ethernet vpn proxy internet", "network-workgroup-symbolic"),
        ("bluetooth", tr_noop("Bluetooth"), "bluetooth", "devices pair wireless", "bluetooth-symbolic"),
        ("display", tr_noop("Displays"), "display", "monitor resolution scale refresh night", "video-display-symbolic"),
        ("sound", tr_noop("Sound"), "sound", "audio volume output input speaker microphone", "audio-volume-high-symbolic"),
        ("power", tr_noop("Power"), "power", "battery energy saver suspend", "battery-symbolic"),
        ("appearance", tr_noop("Appearance"), "background", "theme dark light accent wallpaper background", "preferences-desktop-appearance-symbolic"),
        ("notifications", tr_noop("Notifications"), "notifications", "alerts banners do not disturb", "preferences-system-notifications-symbolic"),
        ("search", tr_noop("Search"), "search", "search locations indexing", "preferences-system-search-symbolic"),
        ("multitasking", tr_noop("Multitasking"), "multitasking", "hot corner workspaces windows", "view-grid-symbolic"),
        ("applications", tr_noop("Applications"), "applications", "default apps permissions", "view-app-grid-symbolic"),
        ("privacy", tr_noop("Privacy"), "privacy", "location camera microphone screen lock history", "preferences-system-privacy-symbolic"),
        ("online-accounts", tr_noop("Online Accounts"), "online-accounts", "google nextcloud cloud login", "goa-panel-symbolic"),
        ("sharing", tr_noop("Sharing"), "sharing", "remote desktop file sharing media hostname", "emblem-shared-symbolic"),
        ("mouse", tr_noop("Mouse & Touchpad"), "mouse", "pointer scroll tap click speed", "input-mouse-symbolic"),
        ("keyboard", tr_noop("Keyboard"), "keyboard", "shortcuts layout input sources typing", "input-keyboard-symbolic"),
        ("printers", tr_noop("Printers"), "printers", "print scanner", "printer-symbolic"),
        ("removable-media", tr_noop("Removable Media"), "removable-media", "usb autorun cd dvd", "media-removable-symbolic"),
        ("color", tr_noop("Color"), "color", "icc profile calibration", "preferences-color-symbolic"),
        ("region", tr_noop("Region & Language"), "region", "locale formats language", "preferences-desktop-locale-symbolic"),
        ("accessibility", tr_noop("Accessibility"), "universal-access", "a11y zoom screen reader text size contrast", "preferences-desktop-accessibility-symbolic"),
        ("users", tr_noop("Users"), "system", "accounts password login", "system-users-symbolic"),
        ("datetime", tr_noop("Date & Time"), "datetime", "clock timezone", "preferences-system-time-symbolic"),
        ("about", tr_noop("About"), "about", "system info version hostname device", "help-about-symbolic"),
        ("wacom", tr_noop("Wacom Tablet"), "wacom", "pen stylus graphics", "input-tablet-symbolic"),
    ] {
        b.panel(id, &tr(title), panel, kw, icon);
    }

    // Appearance toggles with live state
    b.gset("appearance.dark", &tr("Dark Style"), &crumb("Appearance > Dark Style"), "dark theme night mode color scheme", "weather-clear-night-symbolic", IFACE, "color-scheme", "'prefer-dark'");
    b.gset("appearance.light", &tr("Light Style"), &crumb("Appearance > Light Style"), "light theme day mode color scheme default", "weather-clear-symbolic", IFACE, "color-scheme", "'default'");
    b.gset("night-light.on", &tr("Turn On Night Light"), &crumb("Displays > Night Light > On"), "night light warm blue filter eye", "night-light-symbolic", COLOR, "night-light-enabled", "true");
    b.gset("night-light.off", &tr("Turn Off Night Light"), &crumb("Displays > Night Light > Off"), "night light warm blue filter eye", "night-light-symbolic", COLOR, "night-light-enabled", "false");
    b.gset("dnd.on", &tr("Turn On Do Not Disturb"), &crumb("Notifications > Do Not Disturb > On"), "dnd focus silence mute banners", "notifications-disabled-symbolic", "org.gnome.desktop.notifications", "show-banners", "false");
    b.gset("dnd.off", &tr("Turn Off Do Not Disturb"), &crumb("Notifications > Do Not Disturb > Off"), "dnd focus silence banners", "preferences-system-notifications-symbolic", "org.gnome.desktop.notifications", "show-banners", "true");
    b.gset("animations.on", &tr("Enable Animations"), &crumb("Accessibility > Animations > On"), "motion effects", "preferences-desktop-accessibility-symbolic", IFACE, "enable-animations", "true");
    b.gset("animations.off", &tr("Disable Animations"), &crumb("Accessibility > Animations > Off"), "motion effects reduce", "preferences-desktop-accessibility-symbolic", IFACE, "enable-animations", "false");
    b.gset("clock.seconds", &tr("Show Clock Seconds"), &crumb("Date & Time > Clock > Seconds"), "clock time", "preferences-system-time-symbolic", IFACE, "clock-show-seconds", "true");
    b.gset("clock.weekday", &tr("Show Clock Weekday"), &crumb("Date & Time > Clock > Weekday"), "clock day", "preferences-system-time-symbolic", IFACE, "clock-show-weekday", "true");
    b.gset("battery.percentage", &tr("Show Battery Percentage"), &crumb("Power > Battery Percentage"), "battery status bar", "battery-symbolic", IFACE, "show-battery-percentage", "true");
    b.gset("hotcorner.on", &tr("Enable Hot Corner"), &crumb("Multitasking > Hot Corner > On"), "overview activities corner", "view-grid-symbolic", IFACE, "enable-hot-corners", "true");
    b.gset("hotcorner.off", &tr("Disable Hot Corner"), &crumb("Multitasking > Hot Corner > Off"), "overview activities corner", "view-grid-symbolic", IFACE, "enable-hot-corners", "false");
    b.gset("touchpad.tap.on", &tr("Enable Tap to Click"), &crumb("Mouse & Touchpad > Tap to Click > On"), "touchpad tap", "input-touchpad-symbolic", "org.gnome.desktop.peripherals.touchpad", "tap-to-click", "true");
    b.gset("touchpad.tap.off", &tr("Disable Tap to Click"), &crumb("Mouse & Touchpad > Tap to Click > Off"), "touchpad tap", "input-touchpad-symbolic", "org.gnome.desktop.peripherals.touchpad", "tap-to-click", "false");
    b.gset("touchpad.natural.on", &tr("Enable Natural Scrolling"), &crumb("Mouse & Touchpad > Natural Scrolling > On"), "touchpad scroll reverse", "input-touchpad-symbolic", "org.gnome.desktop.peripherals.touchpad", "natural-scroll", "true");
    b.gset("touchpad.natural.off", &tr("Disable Natural Scrolling"), &crumb("Mouse & Touchpad > Natural Scrolling > Off"), "touchpad scroll reverse", "input-touchpad-symbolic", "org.gnome.desktop.peripherals.touchpad", "natural-scroll", "false");
    b.gset("dock.autohide.on", &tr("Enable Dock Auto-hide"), &crumb("Dock > Auto-hide > On"), "dash dock hide panel", "view-app-grid-symbolic", "org.gnome.shell.extensions.dash-to-dock", "autohide", "true");
    b.gset("dock.autohide.off", &tr("Disable Dock Auto-hide"), &crumb("Dock > Auto-hide > Off"), "dash dock hide panel", "view-app-grid-symbolic", "org.gnome.shell.extensions.dash-to-dock", "autohide", "false");

    // Radios (nmcli / bluetoothctl)
    let i = b.add("wifi.on", &tr("Turn On Wi-Fi"), &crumb("Network > Wi-Fi > On"), "wifi wireless radio enable", "network-wireless-symbolic", &["nmcli", "radio", "wifi", "on"]);
    b.0[i].state = Some(StateProbe { argv: v(&["nmcli", "radio", "wifi"]), contains: "enabled".into() });
    let i = b.add("wifi.off", &tr("Turn Off Wi-Fi"), &crumb("Network > Wi-Fi > Off"), "wifi wireless radio disable airplane", "network-wireless-disabled-symbolic", &["nmcli", "radio", "wifi", "off"]);
    b.0[i].state = Some(StateProbe { argv: v(&["nmcli", "radio", "wifi"]), contains: "disabled".into() });
    let i = b.add("bluetooth.on", &tr("Turn On Bluetooth"), &crumb("Bluetooth > On"), "bluetooth radio enable", "bluetooth-active-symbolic", &["bluetoothctl", "power", "on"]);
    b.0[i].state = Some(StateProbe { argv: v(&["bluetoothctl", "show"]), contains: "Powered: yes".into() });
    let i = b.add("bluetooth.off", &tr("Turn Off Bluetooth"), &crumb("Bluetooth > Off"), "bluetooth radio disable airplane", "bluetooth-disabled-symbolic", &["bluetoothctl", "power", "off"]);
    b.0[i].state = Some(StateProbe { argv: v(&["bluetoothctl", "show"]), contains: "Powered: no".into() });
    b.add("network.airplane.on", &tr("Turn On Airplane Mode"), &crumb("Network > Airplane Mode > On"), "flight radio wifi bluetooth off", "airplane-mode-symbolic", &["nmcli", "radio", "all", "off"]);
    b.add("network.airplane.off", &tr("Turn Off Airplane Mode"), &crumb("Network > Airplane Mode > Off"), "flight radio wifi bluetooth on", "airplane-mode-symbolic", &["nmcli", "radio", "all", "on"]);

    // Audio
    b.add("sound.mute", &tr("Mute Volume"), &crumb("Sound > Output > Mute"), "audio silence speaker", "audio-volume-muted-symbolic", &["wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "1"]);
    b.add("sound.unmute", &tr("Unmute Volume"), &crumb("Sound > Output > Unmute"), "audio speaker", "audio-volume-high-symbolic", &["wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "0"]);
    b.add("sound.mic.mute", &tr("Mute Microphone"), &crumb("Sound > Input > Mute"), "audio mic silence", "microphone-disabled-symbolic", &["wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "1"]);
    b.add("sound.mic.unmute", &tr("Unmute Microphone"), &crumb("Sound > Input > Unmute"), "audio mic", "audio-input-microphone-symbolic", &["wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "0"]);
    b.add("sound.volume.up", &tr("Volume Up"), &crumb("Sound > Output > Volume Up"), "audio louder", "audio-volume-high-symbolic", &["wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", "10%+"]);
    b.add("sound.volume.down", &tr("Volume Down"), &crumb("Sound > Output > Volume Down"), "audio quieter", "audio-volume-low-symbolic", &["wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", "10%-"]);

    // Power / session
    b.add("session.lock", &tr("Lock Screen"), &crumb("System > Lock Screen"), "lock secure away", "system-lock-screen-symbolic", &["loginctl", "lock-session"]);
    b.add("session.suspend", &tr("Sleep"), &crumb("System > Sleep"), "suspend standby", "weather-clear-night-symbolic", &["systemctl", "suspend"]);
    let i = b.add("session.hibernate", &tr("Hibernate"), &crumb("System > Hibernate"), "suspend disk", "system-suspend-hibernate-symbolic", &["systemctl", "hibernate"]);
    b.confirm(i);
    let i = b.add("session.restart", &tr("Restart"), &crumb("System > Restart"), "reboot", "system-reboot-symbolic", &["systemctl", "reboot"]);
    b.confirm(i);
    let i = b.add("session.shutdown", &tr("Shut Down"), &crumb("System > Shut Down"), "poweroff power off turn off", "system-shutdown-symbolic", &["systemctl", "poweroff"]);
    b.confirm(i);
    let i = b.add("session.logout", &tr("Log Out"), &crumb("System > Log Out"), "sign out logoff session", "system-log-out-symbolic", &["gnome-session-quit", "--logout", "--no-prompt"]);
    b.confirm(i);
    b.add("session.switch-user", &tr("Switch User"), &crumb("System > Switch User"), "login account", "system-users-symbolic", &["gdmflexiserver"]);

    // Files / trash / screenshots
    let i = b.add("trash.empty", &tr("Empty Trash"), &crumb("Files > Trash > Empty"), "delete bin rubbish clean", "user-trash-full-symbolic", &["gio", "trash", "--empty"]);
    b.confirm(i);
    b.add("trash.open", &tr("Open Trash"), &crumb("Files > Trash"), "bin deleted", "user-trash-symbolic", &["gio", "open", "trash:///"]);
    b.add("files.home", &tr("Open Home Folder"), &crumb("Files > Home"), "finder nautilus files folder", "user-home-symbolic", &["gio", "open", &user_dir(dirs::home_dir())]);
    b.add("files.downloads", &tr("Open Downloads"), &crumb("Files > Downloads"), "nautilus folder", "folder-download-symbolic", &["xdg-open", &user_dir(dirs::download_dir().or_else(|| dirs::home_dir().map(|h| h.join("Downloads"))))]);
    b.add("screenshot.ui", &tr("Take Screenshot"), &crumb("Screenshot > Interactive"), "capture screen snip", "applets-screenshooter-symbolic", &["gnome-screenshot", "--interactive"]);
    b.add("screenshot.screen", &tr("Screenshot Entire Screen"), &crumb("Screenshot > Screen"), "capture screen full", "applets-screenshooter-symbolic", &["gnome-screenshot"]);
    b.add("screenshot.window", &tr("Screenshot Window"), &crumb("Screenshot > Window"), "capture window", "applets-screenshooter-symbolic", &["gnome-screenshot", "--window"]);
    b.add("screenshot.area", &tr("Screenshot Area"), &crumb("Screenshot > Area"), "capture selection region", "applets-screenshooter-symbolic", &["gnome-screenshot", "--area"]);

    // Apps / tools
    b.add("tool.system-monitor", &tr("System Monitor"), &crumb("Tools > System Monitor"), "processes cpu memory task manager", "utilities-system-monitor-symbolic", &["gnome-system-monitor"]);
    b.add("tool.extensions", &tr("Extensions"), &crumb("Tools > Extensions"), "gnome shell add-ons", "application-x-addon-symbolic", &["gnome-extensions-app"]);
    b.add("tool.tweaks", &tr("Tweaks"), &crumb("Tools > Tweaks"), "gnome customize", "preferences-other-symbolic", &["gnome-tweaks"]);
    b.add("tool.terminal", &tr("Open Terminal"), &crumb("Tools > Terminal"), "console shell command line", "utilities-terminal-symbolic", &["gnome-terminal"]);
    b.add("tool.software", &tr("Software"), &crumb("Tools > Software"), "app store install packages", "system-software-install-symbolic", &["gnome-software"]);
    b.add("tool.disks", &tr("Disks"), &crumb("Tools > Disks"), "partition format drive usb", "drive-harddisk-symbolic", &["gnome-disks"]);
    b.add("tool.logs", &tr("Logs"), &crumb("Tools > Logs"), "journal system messages", "text-x-generic-symbolic", &["gnome-logs"]);
    b.add("shell.restart-nautilus", &tr("Restart Files"), &crumb("Tools > Restart Files"), "nautilus reload quit", "system-file-manager-symbolic", &["nautilus", "-q"]);
    b.add("shell.overview", &tr("Show Overview"), &crumb("Shell > Overview"), "activities windows workspaces", "view-grid-symbolic", &["busctl", "--user", "set-property", "org.gnome.Shell", "/org/gnome/Shell", "org.gnome.Shell", "OverviewActive", "b", "true"]);

    b.0
}

#[cfg(test)]
#[path = "../tests/commands_tests.rs"]
mod tests;
