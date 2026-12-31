mod apps;
mod calculator;
mod category;
mod clipboard;
mod config;
mod control_service;
mod core;
#[allow(dead_code)]
mod i18n;
mod search;
mod search_providers;
mod ui;
mod utils;
mod windows_client;

use crate::clipboard::ClipboardManager;
use crate::config::SpotlightConfig;
use crate::search::SearchBackend;
use crate::ui::window::SpotlightWindow;
use crate::utils::get_local_icon_dir;
use gtk4::gdk;
use gtk4::gio;
use gtk4::glib;
use gtk4::prelude::*;
use std::cell::RefCell;
use std::path::PathBuf;
use std::rc::Rc;
use std::sync::mpsc;
use std::time::Duration;

const APP_ID: &str = "es.inled.pulsaros-search-hub";

fn load_css() {
    let css_paths = &[
        PathBuf::from("/usr/share/pulsaros-search-hub/index.css"),
        get_local_icon_dir().parent().unwrap().join("index.css"),
        // development builds: run straight from the source tree
        PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/data/index.css")),
    ];

    let mut css_file = None;
    for path in css_paths {
        if path.exists() {
            css_file = Some(path.clone());
            break;
        }
    }

    let css_file = match css_file {
        Some(f) => f,
        None => {
            eprintln!("Warning: spotlight index.css not found — results area may be invisible");
            return;
        }
    };

    let provider = gtk4::CssProvider::new();
    provider.load_from_path(css_file);

    if let Some(display) = gdk::Display::default() {
        gtk4::style_context_add_provider_for_display(
            &display,
            &provider,
            1000,
        );
    }
}

thread_local! {
    /// The window the click-outside D-Bus call should hide; set on the GTK main thread.
    static HIDE_WIN: RefCell<Option<Rc<SpotlightWindow>>> = const { RefCell::new(None) };
}

/// The app used to be called Spotlight: its settings, history, scripts and caches move to the new
/// folders the first time it runs. Nothing is copied or deleted when the new folder already exists.
fn migrate_legacy_dirs() {
    let old = concat!("pulsaros-", "spot", "light");
    for base in [dirs::config_dir(), dirs::data_dir(), dirs::cache_dir()].into_iter().flatten() {
        let (from, to) = (base.join(old), base.join("pulsaros-search-hub"));
        if from.is_dir() && !to.exists() {
            let _ = std::fs::rename(&from, &to);
        }
    }
}

fn main() -> gtk4::glib::ExitCode {
    migrate_legacy_dirs();
    let argv: Vec<String> = std::env::args().collect();
    if argv.iter().any(|arg| arg == "--apps" || arg == "-a") {
        // Trigger full applications overview via GNOME Shell extension or native shell
        let _ = std::process::Command::new("gdbus")
            .args(&[
                "call",
                "--session",
                "--dest",
                "org.gnome.Shell.Extensions.PulsarSpotlight",
                "--object-path",
                "/org/gnome/Shell/Extensions/PulsarSpotlight",
                "--method",
                "org.gnome.Shell.Extensions.PulsarSpotlight.ToggleApplications",
            ])
            .status();
        return gtk4::glib::ExitCode::SUCCESS;
    }

    // dmenu mode never touches the normal single-instance app. The GTK window is wired separately.
    if core::dmenu::Args::wants_dmenu(&argv) {
        match core::dmenu::Args::parse(&argv) {
            Ok(args) => ui::dmenu::run(args, load_css),
            Err(e) => {
                eprintln!("pulsaros-search-hub: {e}");
                std::process::exit(2);
            }
        }
    }

    // Initialize libadwaita
    adw::init().expect("Failed to initialize Libadwaita");

    let app = gtk4::Application::builder()
        .application_id(APP_ID)
        .flags(gio::ApplicationFlags::FLAGS_NONE)
        .build();

    let window_cell: Rc<RefCell<Option<Rc<SpotlightWindow>>>> = Rc::new(RefCell::new(None));
    let hold_guard_cell: Rc<RefCell<Option<gio::ApplicationHoldGuard>>> = Rc::new(RefCell::new(None));

    let window_cell_c = window_cell.clone();
    let hold_guard_cell_c = hold_guard_cell.clone();
    app.connect_activate(move |app| {
        let is_hidden = std::env::args().any(|arg| arg == "--hidden");
        let first_activation = window_cell_c.borrow().is_none();

        let mut win_borrow = window_cell_c.borrow_mut();
        if win_borrow.is_none() {
            // Apply CSS
            load_css();

            // Pre-warm icon cache in background so first search is fast
            std::thread::spawn(|| {
                crate::ui::results::warm_icon_cache();
            });

            let config = SpotlightConfig::load();
            let clipboard_mgr = ClipboardManager::new(config.clone());
            let backend = SearchBackend::new(Some(clipboard_mgr.clone()));

            clipboard_mgr.watch_wayland();

            // A pending debounced history write must not be lost on a normal quit.
            let flush_mgr = clipboard_mgr.clone();
            app.connect_shutdown(move |_| flush_mgr.flush());

            // Clipboard change listener
            let cb_c = clipboard_mgr.clone();
            if let Some(display) = gdk::Display::default() {
                let clipboard = display.clipboard();
                clipboard.connect_changed(move |cb| {
                    let cb_c2 = cb_c.clone();
                    let mimes: Vec<String> = cb.formats().mime_types().iter().map(|m| m.to_string()).collect();
                    cb.read_text_async(None::<&gio::Cancellable>, move |result| {
                        if let Ok(Some(text)) = result {
                            cb_c2.record_clip_with_formats(&text, &mimes);
                        }
                    });
                });
            }

            let spotlight_win = SpotlightWindow::new(
                app,
                config,
                backend,
                Some(clipboard_mgr.clone()),
            );

            // The Shell extension can see pointer clicks outside our window (desktop,
            // other apps) that we can't; it reports them over D-Bus so we can route
            // them through the same hide path as focus-loss. See control_service.rs.
            HIDE_WIN.with(|h| *h.borrow_mut() = Some(spotlight_win.clone()));
            let copy_mgr = clipboard_mgr.clone();
            crate::control_service::spawn(move |text| copy_mgr.record_clip(text), || {
                // Runs on the control thread: only wake the main loop, which then touches the widget.
                glib::MainContext::default().invoke(|| {
                    if let Some(win) = HIDE_WIN.with(|h| h.borrow().clone()) {
                        win.handle_outside_click();
                    }
                });
            }, |x, y| {
                glib::MainContext::default().invoke(move || {
                    if let Some(win) = HIDE_WIN.with(|h| h.borrow().clone()) {
                        win.handle_global_pointer(x, y);
                    }
                });
            }, || {
                // The shell extension asks for the pill/button rectangles so it can put a
                // separate backdrop blur behind each rounded shape without blurring the gap.
                let (tx, rx) = mpsc::channel();
                glib::MainContext::default().invoke(move || {
                    let shapes = HIDE_WIN
                        .with(|h| h.borrow().as_ref().map(|win| win.shapes()))
                        .unwrap_or_default();
                    let _ = tx.send(shapes);
                });
                rx.recv_timeout(Duration::from_millis(250)).unwrap_or_default()
            });

            *win_borrow = Some(spotlight_win);
        }

        if first_activation && is_hidden {
            // Keep the hidden instance alive. Later activations must still present the
            // window: the primary process keeps its original --hidden argv, so re-reading
            // args here would leave every future activation invisible.
            let guard = app.hold();
            *hold_guard_cell_c.borrow_mut() = Some(guard);
        } else if let Some(win) = win_borrow.as_ref() {
            win.present_with_focus();
        }
    });

    let clean_args: Vec<String> = std::env::args()
        .filter(|arg| arg != "--hidden" && arg != "--keep-open")
        .collect();

    app.run_with_args(&clean_args)
}
