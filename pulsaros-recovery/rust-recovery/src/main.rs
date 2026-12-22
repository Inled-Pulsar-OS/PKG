//! Pulsar OS Recovery Assistant.
mod backend;
mod i18n;
mod ui;

use gio::prelude::*;
use gtk4::Application;

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let flag = |name: &str| std::env::var(name).map(|v| v == "1" || v.eq_ignore_ascii_case("true")).unwrap_or(false);
    if args.iter().any(|a| matches!(a.as_str(), "--demo" | "--dry-run" | "-d")) || flag("PULSAR_DEMO") || flag("PULSAR_DRY_RUN") {
        backend::demo::set_demo_mode(true);
        println!("Pulsar OS Recovery running in DEMO / DRY-RUN mode: disks are protected, nothing will be changed.");
    }

    i18n::init();
    let app = Application::builder().application_id("es.inled.pulsaros.recovery-assistant").build();
    app.connect_activate(ui::build_ui);
    app.run_with_args::<&str>(&[]);
}
