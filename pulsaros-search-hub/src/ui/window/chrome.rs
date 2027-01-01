//! Window constants, zoom CSS, keycap widgets and icon helpers.
use crate::i18n::tr_noop;
use super::*;

pub(super) const DEBOUNCE_MS: u64 = 80;
pub(super) const BASE_W: i32 = 712;
pub(super) const BASE_H: i32 = 580;
/// Idle pill size (before zoom).
pub(super) const PILL_W: i32 = 740;
pub(super) const PILL_H: i32 = 60;
/// Mode button diameter and the gap between bar items (before zoom).
pub(super) const MODE_BTN: f64 = 60.0;
pub(super) const MODE_GAP: f64 = 12.0;
/// Bar buttons: (shortcut number, tooltip). Order matches `shortcuts::mode_id`.
pub(super) const BAR_BUTTONS: [(usize, &str); 4] = [(1, tr_noop("Applications")), (2, tr_noop("Files")), (3, tr_noop("Actions")), (4, tr_noop("Clipboard"))];
pub(super) const ZOOM_MIN: f64 = 0.8;
pub(super) const ZOOM_MAX: f64 = 1.6;

/// The user's own animation switch. GNOME Shell also reports animations off to apps when it
/// renders in software (a VM without 3D), which this setting does not follow.
pub(super) fn user_wants_animations() -> bool {
    const SCHEMA: &str = "org.gnome.desktop.interface";
    gtk4::gio::SettingsSchemaSource::default().is_some_and(|s| s.lookup(SCHEMA, true).is_some())
        && gtk4::gio::Settings::new(SCHEMA).boolean("enable-animations")
}

/// Whether the Shell draws glass behind the window, so the idle bar can drop its own fill.
pub(super) fn pulsar_liquid_glass_enabled() -> bool {
    let has_shell = gtk4::gio::SettingsSchemaSource::default().is_some_and(|s| s.lookup("org.gnome.shell", true).is_some());
    if !has_shell {
        return false;
    }
    let settings = gtk4::gio::Settings::new("org.gnome.shell");
    glass_listed(&settings.strv("enabled-extensions"), &settings.strv("disabled-extensions"))
}

/// Either id the glass extension ships under is enabled and not disabled.
fn glass_listed<S: std::ops::Deref<Target = str>>(enabled: &[S], disabled: &[S]) -> bool {
    const UUIDS: [&str; 2] = ["liquid-glass@thinkingcoding1231.gmail.com", "pulsaros-liquid-glass@inled.es"];
    let has = |list: &[S], uuid| list.iter().any(|u| &**u == uuid);
    UUIDS.into_iter().any(|uuid| has(enabled, uuid) && !has(disabled, uuid))
}

/// Load `data/icons/<name>` from the install dirs, falling back to the source tree.
pub(super) fn icon_file(name: &str) -> Option<PathBuf> {
    [get_local_icon_dir(), get_icon_dir(), PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/data/icons"))]
        .into_iter()
        .map(|d| d.join(name))
        .find(|f| f.exists())
}

pub(super) fn set_mode_icon(img: &gtk4::Image, glyph: &str) {
    match icon_file(&format!("mode-{glyph}-symbolic.svg")) {
        Some(f) => img.set_from_gicon(&gtk4::gio::FileIcon::new(&gtk4::gio::File::for_path(f))),
        None => img.set_icon_name(Some(if glyph == "more" { "view-more-symbolic" } else { "system-search-symbolic" })),
    }
}

pub(super) fn now_secs() -> i64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_secs() as i64)
        .unwrap_or(0)
}

pub(super) fn keycap(text: &str) -> gtk4::Label {
    let l = gtk4::Label::new(Some(text));
    l.add_css_class("keycap");
    l
}

pub(super) fn keycap_row(keys: &[String]) -> gtk4::Box {
    let b = gtk4::Box::new(gtk4::Orientation::Horizontal, 4);
    for k in keys {
        b.append(&keycap(k));
    }
    b
}

pub(super) fn zoom_css(z: f64) -> String {
    let p = |v: f64| (v * z).round();
    format!(
        "window.spotlight-window .spotlight-main {{ font-size: {}px; }}
         window.spotlight-window entry.search-input, window.spotlight-window entry.search-input > text {{ font-size: {}px; }}
         window.spotlight-window .result-row {{ min-height: {}px; }}
         window.spotlight-window .result-title {{ font-size: {}px; }}
         window.spotlight-window .result-subtitle, window.spotlight-window .result-kind {{ font-size: {}px; }}
         window.spotlight-window .result-macos {{ font-size: {}px; }}
         window.spotlight-window .section-header {{ font-size: {}px; }}
         window.spotlight-window .icon-tile {{ min-width: {}px; min-height: {}px; }}
         window.spotlight-window .result-icon {{ -gtk-icon-size: {}px; }}
         window.spotlight-window .search-header {{ min-height: {}px; }}
         window.spotlight-window.idle .search-header {{ min-height: {}px; }}
         window.spotlight-window.idle entry.search-input, window.spotlight-window.idle entry.search-input > text {{ font-size: {}px; }}
         window.spotlight-window button.mode-button {{ -gtk-icon-size: {}px; }}",
        p(13.0),
        p(30.0),
        p(56.0),
        p(17.0),
        p(13.0),
        p(12.0),
        p(12.0),
        p(44.0),
        p(44.0),
        p(40.0),
        p(76.0),
        p(PILL_H as f64),
        p(24.0),
        p(26.0)
    )
}

impl SpotlightWindow {
    pub(super) fn set_zoom(&self, z: f64) {
        let z = ((z * 10.0).round() / 10.0).clamp(ZOOM_MIN, ZOOM_MAX);
        self.zoom_provider.load_from_string(&zoom_css(z));
        self.apply_size(z);
        if self.bar.mode_buttons.get_visible() {
            if let Some(a) = self.bar.reveal_anim.borrow_mut().take() {
                a.pause();
            }
            place_mode_buttons(&self.bar.mode_buttons, REVEAL_MS, z);
        }
        let mut c = self.config.borrow_mut();
        c.zoom = z;
        c.save();
    }
}

#[cfg(test)]
#[path = "../../tests/chrome_tests.rs"]
mod tests;
