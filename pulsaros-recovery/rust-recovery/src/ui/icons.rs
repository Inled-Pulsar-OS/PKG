//! Iconos Ionicons (MIT) en SVG para PulsarOS Recovery (los trazados salen de ionicons_data.rs, generado por
//! tools/gen_icons.py) y el logo de Pulsar en PNG.
use gtk4::Image;
use std::fs;
use std::path::Path;

use super::ionicons_data::GLYPHS;

const PULSAR_WHITE_PNG: &[u8] = include_bytes!("../../assets/pulsar-white.png");
const ICON_DIR: &str = "/tmp/pulsar_recovery_icons";

pub(crate) fn ensure_binary_icon(name: &str, data: &[u8]) -> String {
    let _ = fs::create_dir_all(ICON_DIR);
    let p = format!("{}/{}.png", ICON_DIR, name);
    if !Path::new(&p).exists() {
        let _ = fs::write(&p, data);
    }
    p
}

pub(crate) fn ensure_svg_icon(name: &str, svg_data: &str) -> String {
    let _ = fs::create_dir_all(ICON_DIR);
    let p = format!("{}/{}.svg", ICON_DIR, name);
    if !Path::new(&p).exists() {
        let _ = fs::write(&p, svg_data);
    }
    p
}

/// A filled Ionicons glyph centred in a square canvas of `size` px, painted in `color`.
fn glyph_svg(glyph: &str, size: u32, color: &str) -> Option<String> {
    let (_, w, h, d) = GLYPHS.iter().find(|g| g.0 == glyph)?;
    let m = w.max(*h) * 1.12;
    Some(format!(
        r##"<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" viewBox="{:.3} {:.3} {:.3} {:.3}"><path fill="{color}" fill-rule="evenodd" d="{d}"/></svg>"##,
        (w - m) / 2.0,
        (h - m) / 2.0,
        m,
        m
    ))
}

fn glyph_icon(file: &str, glyph: &str, size: u32, color: &str) -> String {
    match glyph_svg(glyph, size, color) {
        Some(svg) => ensure_svg_icon(file, &svg),
        None => String::new(),
    }
}

/// White icons for the top bar (battery, Wi-Fi, keyboard) and the logo.
pub(crate) fn get_topbar_icon_path(name: &str) -> String {
    match name {
        "pulsar-white" | "pulsar-white-sf" | "pulsar-logo" | "pulsar" => ensure_binary_icon("pulsar-white", PULSAR_WHITE_PNG),
        "wifi" | "wifi-full" | "network-wireless" => glyph_icon("top-wifi", "wifi", 24, "#ffffff"),
        "wifi-off" | "wifi-slash" | "wifi.slash" => glyph_icon("top-wifi-off", "wifi-off", 24, "#ffffff"),
        "battery-100" | "battery" => glyph_icon("top-battery-100", "battery", 24, "#ffffff"),
        "battery-50" => glyph_icon("top-battery-50", "battery-half", 24, "#ffffff"),
        "battery-25" => glyph_icon("top-battery-25", "battery-low", 24, "#ffffff"),
        "battery-charging" | "battery-bolt" => glyph_icon("top-battery-bolt", "battery-charging", 24, "#ffffff"),
        "keyboard" => glyph_icon("top-keyboard", "keyboard", 24, "#ffffff"),
        _ => get_icon_path(name),
    }
}

pub(crate) fn get_icon_path(name: &str) -> String {
    match name {
        "pulsar-logo" | "pulsar" => ensure_svg_icon(
            "pulsar-logo",
            LOGO_SVG,
        ),
        "battery" => glyph_icon("battery", "battery", 22, "#ffffff"),
        "battery-charging" => glyph_icon("battery-charging", "battery-charging", 22, "#34d399"),
        "restore" | "timemachine" | "rotate-ccw" => glyph_icon("restore", "restore", 48, "#38bdf8"),
        "usb" | "flash-drive" => glyph_icon("usb", "usb", 48, "#34d399"),
        "safari" | "globe" | "internet" => glyph_icon("globe", "globe", 48, "#60a5fa"),
        "disk" | "hard-drive" | "drive-harddisk" => glyph_icon("hard-drive", "hard-drive", 48, "#a78bfa"),
        "terminal" => glyph_icon("terminal", "terminal", 48, "#4ade80"),
        "wifi" | "wifi-full" | "network-wireless" => glyph_icon("wifi", "wifi", 24, "#38bdf8"),
        "wifi-low" => glyph_icon("wifi-low", "wifi-low", 24, "#f59e0b"),
        "wifi-off" => glyph_icon("wifi-off", "wifi-off", 24, "#94a3b8"),
        "ethernet" | "network-wired" | "cable" => glyph_icon("ethernet", "ethernet", 24, "#34d399"),
        "lock" => glyph_icon("lock", "lock", 20, "#94a3b8"),
        "keyboard" => glyph_icon("keyboard", "keyboard", 20, "#ffffff"),
        "unlock" => glyph_icon("unlock", "unlock", 20, "#94a3b8"),
        "settings" | "sliders" => glyph_icon("settings", "settings", 20, "#ffffff"),
        "check" => glyph_icon("check", "check", 20, "#22c55e"),
        "arrow-left" => glyph_icon("arrow-left", "arrow-left", 20, "#ffffff"),
        "alert-triangle" => glyph_icon("alert-triangle", "alert-triangle", 20, "#f59e0b"),
        "refresh" | "refresh-cw" => glyph_icon("refresh", "refresh", 20, "#ffffff"),
        "folder" => glyph_icon("folder", "folder", 20, "#60a5fa"),
        "folder-up" => glyph_icon("folder-up", "folder-up", 20, "#f59e0b"),
        "package" | "box" => glyph_icon("package", "package", 20, "#34d399"),
        "complete" | "check-circle" => glyph_icon("complete", "complete", 72, "#22c55e"),
        "error" | "alert-circle" => glyph_icon("error", "error", 56, "#ef4444"),
        "progress" => glyph_icon("progress", "progress", 56, "#38bdf8"),
        "restart" => glyph_icon("restart", "refresh", 20, "#ffffff"),
        "shutdown" | "power" => glyph_icon("power", "power", 20, "#ffffff"),
        _ => glyph_icon("generic", "generic", 48, "#94a3b8"),
    }
}

const LOGO_SVG: &str = r##"<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="#38bdf8" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="3" fill="#38bdf8"/><circle cx="12" cy="12" r="8" stroke-dasharray="2 3"/><path d="M12 2v2"/><path d="M12 20v2"/><path d="M2 12h2"/><path d="M20 12h2"/></svg>"##;

pub(crate) fn create_icon_widget(file_path: &str, fallback_icon_name: &str, size: i32) -> Image {
    if !file_path.is_empty() && Path::new(file_path).exists() {
        let img = Image::from_file(file_path);
        img.set_pixel_size(size);
        img
    } else {
        let icon_p = if fallback_icon_name.starts_with("top-")
            || fallback_icon_name == "pulsar-white-sf"
            || fallback_icon_name == "pulsar-logo"
            || fallback_icon_name == "pulsar"
            || fallback_icon_name == "keyboard"
            || fallback_icon_name.starts_with("battery")
            || fallback_icon_name.starts_with("wifi")
        {
            get_topbar_icon_path(fallback_icon_name)
        } else {
            get_icon_path(fallback_icon_name)
        };
        let img = Image::from_file(&icon_p);
        img.set_pixel_size(size);
        img
    }
}
