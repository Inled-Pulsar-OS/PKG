use super::*;
use crate::core::commands::builtin;
use crate::core::frecency::Frecency;
use crate::core::root_search::{Ctx, RootSearch, RowKind, SearchIndex};
use crate::core::settings::Settings;

const SHIPPED: &str = include_str!("../../data/aliases.d/macos.json");

fn app(file: &str, name: &str) -> AppEntry {
    AppEntry { id: format!("app:{file}"), name: name.into(), comment: String::new(), icon: file.into(), ..Default::default() }
}

/// The apps of a typical Pulsar OS install, with their real names.
fn installed() -> Vec<AppEntry> {
    let mut apps = vec![
        app("pulsar-files.desktop", "Files"),
        app("video-player.desktop", "Player"),
        app("pulsaros-flashback-machine.desktop", "Flashback Machine"),
        app("pulsaros-search-hub.desktop", "Search Hub"),
        app("system-settings.desktop", "System Settings"),
        app("system-monitor.desktop", "System Monitor"),
        app("calculator.desktop", "Calculator"),
        app("es.inled.AppInstall.desktop", "AppInstall"),
        app("seafari.desktop", "Seafari"),
        app("sayri.desktop", "Sayri"),
        app("org.gnome.Terminal.desktop", "Terminal"),
        app("com.mitchellh.ghostty.desktop", "Ghostty"),
        app("org.gnome.Loupe.desktop", "Image Viewer"),
        app("org.gnome.Papers.desktop", "Papers"),
        app("firefox.desktop", "Firefox"),
        app("htop.desktop", "htop"),
        app("gnome-system-monitor.desktop", "System Monitor (GNOME)"),
    ];
    shipped().decorate(&mut apps);
    apps
}

fn shipped() -> AliasDb {
    AliasDb::parse(SHIPPED).expect("macos.json is valid")
}

/// Ids of the first section's rows for a query.
fn find(query: &str) -> Vec<(String, Option<String>)> {
    let apps = installed();
    let cmds = builtin();
    let db = shipped();
    let index = SearchIndex::with_aliases(&apps, &cmds, &db);
    let (states, settings, fre) = (Default::default(), Settings::default(), Frecency::default());
    let ctx = Ctx { apps: &apps, commands: &cmds, states: &states, settings: &settings, frecency: &fre, now: 1000, extra: &[] };
    RootSearch::sections_indexed(query, &ctx, &index)
        .into_iter()
        .find(|s| s.title == "Results")
        .map(|s| s.rows.into_iter().filter(|r| matches!(r.kind, RowKind::App | RowKind::Command)).map(|r| (r.id, r.macos)).collect())
        .unwrap_or_default()
}

fn first(query: &str) -> (String, Option<String>) {
    find(query).into_iter().next().unwrap_or_else(|| panic!("no result for {query:?}"))
}

#[test]
fn finder_finds_files_and_says_so() {
    assert_eq!(first("finder"), ("app:pulsar-files.desktop".into(), Some("Finder".into())));
    assert_eq!(first("Finder").0, "app:pulsar-files.desktop");
    assert_eq!(first("fin").0, "app:pulsar-files.desktop");
}

#[test]
fn quicktime_finds_player() {
    assert_eq!(first("quicktime"), ("app:video-player.desktop".into(), Some("QuickTime Player".into())));
    assert_eq!(first("quick").0, "app:video-player.desktop");
    assert_eq!(first("QT").0, "app:video-player.desktop");
}

#[test]
fn activity_monitor_prefers_the_pulsar_app() {
    assert_eq!(first("activity monitor"), ("app:system-monitor.desktop".into(), Some("Activity Monitor".into())));
    // The GNOME monitor and htop are fallbacks: they only get the name when ours is missing.
    let hits = find("activity monitor");
    assert!(!hits.iter().any(|(id, _)| id == "app:htop.desktop"));
    assert!(!hits.iter().any(|(id, _)| id == "app:gnome-system-monitor.desktop"));
}

#[test]
fn system_preferences_in_every_wording() {
    for q in ["system preferences", "System Settings", "preferencias del sistema", "Preferencias del Sistema", "systemeinstellungen", "ajustes del sistema"] {
        assert_eq!(first(q).0, "app:system-settings.desktop", "query {q:?}");
    }
    // Its macOS name is its own name: nothing to add next to the title.
    assert_eq!(first("preferencias del sistema").1, None);
}

#[test]
fn accents_and_case_are_ignored() {
    assert_eq!(first("monitor de actividad").0, "app:system-monitor.desktop");
    assert_eq!(first("MONITOR DE ACTIVIDAD").0, "app:system-monitor.desktop");
    assert_eq!(first("Réglages Systeme").0, "app:system-settings.desktop");
    assert_eq!(first("Configuracion del sistema").0, "app:system-settings.desktop");
}

#[test]
fn time_machine_and_the_old_keyword() {
    assert_eq!(first("time machine"), ("app:pulsaros-flashback-machine.desktop".into(), Some("Time Machine".into())));
    assert_eq!(first("timemachine").0, "app:pulsaros-flashback-machine.desktop");
}

#[test]
fn spotlight_still_finds_the_search_hub() {
    assert_eq!(first("spotlight"), ("app:pulsaros-search-hub.desktop".into(), Some("Spotlight".into())));
}

#[test]
fn terminal_goes_to_the_first_installed_terminal_only() {
    let hits = find("terminal");
    assert_eq!(hits[0].0, "app:org.gnome.Terminal.desktop");
    // Same name as the app itself: no "On macOS: Terminal" next to "Terminal".
    assert_eq!(hits[0].1, None);
    assert!(!hits.iter().any(|(id, _)| id == "app:com.mitchellh.ghostty.desktop"));
}

#[test]
fn safari_and_siri() {
    assert_eq!(first("safari"), ("app:seafari.desktop".into(), Some("Safari".into())));
    assert_eq!(first("siri"), ("app:sayri.desktop".into(), Some("Siri".into())));
}

#[test]
fn preview_names_every_installed_viewer() {
    let hits = find("preview");
    assert!(hits.iter().any(|(id, m)| id == "app:org.gnome.Loupe.desktop" && m.as_deref() == Some("Preview")));
    assert!(hits.iter().any(|(id, m)| id == "app:org.gnome.Papers.desktop" && m.as_deref() == Some("Preview")));
}

#[test]
fn apps_that_are_not_installed_never_appear() {
    // There is no Notes, Mail, Maps or iMovie app in this install: nothing may be invented.
    for q in ["notes", "mail", "maps", "imovie", "garageband"] {
        let hits = find(q);
        assert!(hits.iter().all(|(id, _)| !id.starts_with("app:")), "query {q:?}: {hits:?}");
    }
    assert!(find("mission control").iter().all(|(id, _)| id.starts_with("gnome:")));
}

#[test]
fn settings_panels_have_their_macos_names() {
    assert_eq!(first("trackpad"), ("gnome:settings.mouse".into(), Some("Trackpad".into())));
    assert_eq!(first("privacy & security").0, "gnome:settings.privacy");
    assert_eq!(first("about this mac").0, "gnome:settings.about");
    assert_eq!(first("mission control"), ("gnome:shell.overview".into(), Some("Mission Control".into())));
    assert_eq!(first("printers & scanners").0, "gnome:settings.printers");
}

#[test]
fn the_pulsar_name_beats_a_macos_name_match() {
    // "files" is Files itself; nothing that is only called "Files" on macOS may outrank it.
    assert_eq!(first("files").0, "app:pulsar-files.desktop");
    assert_eq!(first("player").0, "app:video-player.desktop");
}

#[test]
fn every_shipped_command_id_exists() {
    let ids: std::collections::HashSet<String> = builtin().into_iter().map(|c| c.id).collect();
    for id in shipped().commands().keys() {
        assert!(ids.contains(id), "macos.json names the unknown command {id}");
    }
}

#[test]
fn label_skips_a_name_equal_to_the_title() {
    let mut info = MacosInfo::default();
    info.add("Calculator", &[]);
    assert_eq!(info.label_for("Calculator"), None);
    assert_eq!(info.label_for("calculadora"), Some("Calculator".into()));
    info.add("Preview", &[]);
    info.add("Photos", &[]);
    assert_eq!(info.label_for("Image Viewer"), Some("Calculator, Preview".into()));
}

#[test]
fn a_fallback_is_used_when_the_first_choice_is_missing() {
    let db = AliasDb::parse(r#"{"entries":[{"macos_name":"Finder","apps":["pulsar-files.desktop","org.gnome.Nautilus.desktop"]}]}"#).unwrap();
    let mut apps = vec![app("org.gnome.Nautilus.desktop", "Files")];
    db.decorate(&mut apps);
    assert_eq!(apps[0].macos, vec!["Finder".to_string()]);
    let mut both = vec![app("org.gnome.Nautilus.desktop", "Files"), app("pulsar-files.desktop", "Files")];
    db.decorate(&mut both);
    assert!(both[0].macos.is_empty());
    assert_eq!(both[1].macos, vec!["Finder".to_string()]);
}

#[test]
fn user_files_add_to_the_system_ones() {
    let dir = std::env::temp_dir().join(format!("sh-aliases-{}", std::process::id()));
    let (sys, usr) = (dir.join("sys"), dir.join("usr"));
    std::fs::create_dir_all(&sys).unwrap();
    std::fs::create_dir_all(&usr).unwrap();
    std::fs::write(sys.join("a.json"), r#"{"entries":[{"macos_name":"Finder","apps":["pulsar-files.desktop"]}]}"#).unwrap();
    std::fs::write(usr.join("b.json"), r#"{"entries":[{"macos_name":"Pages","apps":["onlyoffice.desktop"]}]}"#).unwrap();
    std::fs::write(usr.join("broken.json"), "{ nope").unwrap();
    let db = AliasDb::load_dirs(&[sys, usr]);
    let mut apps = vec![app("pulsar-files.desktop", "Files"), app("onlyoffice.desktop", "ONLYOFFICE")];
    db.decorate(&mut apps);
    assert_eq!(apps[0].macos, vec!["Finder".to_string()]);
    assert_eq!(apps[1].macos, vec!["Pages".to_string()]);
    std::fs::remove_dir_all(&dir).ok();
}

#[test]
fn an_empty_or_missing_index_changes_nothing() {
    let mut apps = vec![app("pulsar-files.desktop", "Files")];
    AliasDb::default().decorate(&mut apps);
    assert!(apps[0].macos.is_empty() && apps[0].aliases.is_empty());
    assert!(AliasDb::load_dirs(&[PathBuf::from("/nonexistent/aliases.d")]).app_rules.is_empty());
}

/// Manual check against the apps really installed here: `cargo test host_apps -- --ignored --nocapture`.
#[test]
#[ignore]
fn host_apps_print_results() {
    let mut apps: Vec<AppEntry> = crate::apps::load_apps()
        .iter()
        .map(|a| AppEntry { id: format!("app:{}", a.filename), name: a.name.clone(), comment: a.comment.clone(), icon: a.icon.clone(), keywords: a.keywords.split(';').filter(|k| !k.is_empty()).map(String::from).collect(), ..Default::default() })
        .collect();
    shipped().decorate(&mut apps);
    println!("{} apps, {} with a macOS name", apps.len(), apps.iter().filter(|a| !a.macos.is_empty()).count());
    let cmds = builtin();
    let db = shipped();
    let index = SearchIndex::with_aliases(&apps, &cmds, &db);
    let (states, settings, fre) = (Default::default(), Settings::default(), Frecency::default());
    for q in ["finder", "quicktime", "qt", "time machine", "mission control", "spotlight", "system preferences", "preferencias del sistema", "activity monitor", "terminal", "safari", "siri", "preview", "disk utility", "calculator", "app store", "trackpad", "textedit", "screenshot"] {
        let ctx = Ctx { apps: &apps, commands: &cmds, states: &states, settings: &settings, frecency: &fre, now: 1000, extra: &[] };
        let rows: Vec<String> = RootSearch::sections_indexed(q, &ctx, &index)
            .into_iter()
            .filter(|s| s.title == "Results")
            .flat_map(|s| s.rows)
            .take(4)
            .map(|r| format!("{}{}", r.title, r.macos.map(|m| format!("  [On macOS: {m}]")).unwrap_or_default()))
            .collect();
        println!("{q:28} -> {rows:?}");
    }
}
