//! macOS name index: "Finder" finds Files, "System Preferences" finds System Settings.
//!
//! The data is declarative JSON that anyone can extend, read from
//! `/usr/share/pulsaros-search-hub/aliases.d/*.json` and then
//! `~/.config/pulsaros-search-hub/aliases.d/*.json` (user files add to the system ones):
//!
//! ```json
//! { "schema": 1, "entries": [
//!   { "macos_name": "Finder",
//!     "aliases": ["Finder", "Buscador"],
//!     "apps": ["pulsar-files.desktop", "org.gnome.Nautilus.desktop"],
//!     "kind": "app" },
//!   { "macos_name": "Trackpad", "commands": ["gnome:settings.mouse"], "kind": "setting" }
//! ] }
//! ```
//!
//! * `apps` lists candidate `.desktop` ids in order of preference: the first one that is installed
//!   gets the macOS name (`"all": true` gives it to every installed candidate). An app that is not
//!   installed never shows up: nothing is invented.
//! * `commands` lists built-in command ids (`gnome:...`), which always exist.
//! * `aliases` are extra words that find the item; the macOS name itself always does.
//!
//! The index is read once, on the first search, and kept in memory: no timers, no polling.
use serde::Deserialize;
use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::OnceLock;

use super::ranker::fold;
use super::root_search::AppEntry;

/// The macOS names one item is known by.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct MacosInfo {
    /// Display names, most relevant first (`Finder`).
    pub names: Vec<String>,
    /// Extra search words.
    pub aliases: Vec<String>,
}

impl MacosInfo {
    fn add(&mut self, name: &str, aliases: &[String]) {
        push_unique(&mut self.names, name);
        for a in aliases {
            push_unique(&mut self.aliases, a);
        }
    }

    /// Every word that finds the item (names first).
    pub fn search_terms(&self) -> Vec<String> {
        let mut v = self.names.clone();
        for a in &self.aliases {
            push_unique(&mut v, a);
        }
        v
    }

    /// What the row shows after the title ("Finder", "Preview, Photos"); `None` when it would only
    /// repeat the title ("Calculator" is "Calculator" on both sides).
    pub fn label_for(&self, title: &str) -> Option<String> {
        let t = fold(title);
        let shown: Vec<&str> = self.names.iter().filter(|n| fold(n) != t).map(String::as_str).take(2).collect();
        (!shown.is_empty()).then(|| shown.join(", "))
    }
}

fn push_unique(v: &mut Vec<String>, s: &str) {
    let s = s.trim();
    if !s.is_empty() && !v.iter().any(|x| fold(x) == fold(s)) {
        v.push(s.to_string());
    }
}

#[derive(Deserialize, Default)]
struct FileFormat {
    #[serde(default)]
    entries: Vec<RawEntry>,
}

#[derive(Deserialize, Clone, Default)]
struct RawEntry {
    macos_name: String,
    #[serde(default)]
    aliases: Vec<String>,
    #[serde(default)]
    apps: Vec<String>,
    #[serde(default)]
    commands: Vec<String>,
    #[serde(default)]
    all: bool,
}

#[derive(Clone, Debug)]
struct AppRule {
    name: String,
    aliases: Vec<String>,
    /// Lowercase desktop ids without the `.desktop` suffix.
    candidates: Vec<String>,
    all: bool,
}

#[derive(Clone, Debug, Default)]
pub struct AliasDb {
    app_rules: Vec<AppRule>,
    commands: HashMap<String, MacosInfo>,
}

fn desktop_stem(id: &str) -> String {
    let id = id.strip_prefix("app:").unwrap_or(id).to_lowercase();
    id.strip_suffix(".desktop").map(String::from).unwrap_or(id)
}

impl AliasDb {
    /// Adds the entries of one JSON file.
    pub fn add_json(&mut self, json: &str) -> Result<(), String> {
        let file: FileFormat = serde_json::from_str(json).map_err(|e| e.to_string())?;
        for e in file.entries {
            if e.macos_name.trim().is_empty() {
                continue;
            }
            for id in &e.commands {
                self.commands.entry(id.clone()).or_default().add(&e.macos_name, &e.aliases);
            }
            if !e.apps.is_empty() {
                self.app_rules.push(AppRule {
                    name: e.macos_name.trim().to_string(),
                    aliases: e.aliases.clone(),
                    candidates: e.apps.iter().map(|a| desktop_stem(a)).collect(),
                    all: e.all,
                });
            }
        }
        Ok(())
    }

    pub fn parse(json: &str) -> Result<AliasDb, String> {
        let mut db = AliasDb::default();
        db.add_json(json)?;
        Ok(db)
    }

    /// Reads every `*.json` of the directories, in order (a broken file is skipped, never fatal).
    pub fn load_dirs(dirs: &[PathBuf]) -> AliasDb {
        let mut db = AliasDb::default();
        for dir in dirs {
            let Ok(rd) = std::fs::read_dir(dir) else { continue };
            let mut files: Vec<PathBuf> =
                rd.filter_map(Result::ok).map(|e| e.path()).filter(|p| p.extension().is_some_and(|x| x == "json")).collect();
            files.sort();
            for f in files {
                match std::fs::read_to_string(&f) {
                    Ok(text) => {
                        if let Err(e) = db.add_json(&text) {
                            eprintln!("search-hub: macOS names file {} ignored: {e}", f.display());
                        }
                    }
                    Err(e) => eprintln!("search-hub: cannot read {}: {e}", f.display()),
                }
            }
        }
        db
    }

    pub fn default_dirs() -> Vec<PathBuf> {
        let mut dirs = vec![PathBuf::from("/usr/share/pulsaros-search-hub/aliases.d")];
        let cfg = std::env::var_os("XDG_CONFIG_HOME")
            .map(PathBuf::from)
            .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".config")));
        if let Some(c) = cfg {
            dirs.push(c.join("pulsaros-search-hub/aliases.d"));
        }
        dirs
    }

    /// Marks every installed app that has a macOS counterpart (`macos` and `aliases` of the entry).
    pub fn decorate(&self, apps: &mut [AppEntry]) {
        if self.app_rules.is_empty() {
            return;
        }
        let stems: Vec<String> = apps.iter().map(|a| desktop_stem(&a.id)).collect();
        let mut infos: Vec<MacosInfo> = vec![MacosInfo::default(); apps.len()];
        for rule in &self.app_rules {
            for cand in &rule.candidates {
                let hits: Vec<usize> = stems.iter().enumerate().filter(|(_, s)| *s == cand).map(|(i, _)| i).collect();
                for i in &hits {
                    infos[*i].add(&rule.name, &rule.aliases);
                }
                if !hits.is_empty() && !rule.all {
                    break;
                }
            }
        }
        for (a, info) in apps.iter_mut().zip(infos) {
            a.macos = info.names.clone();
            a.aliases = info.search_terms();
        }
    }

    /// The macOS names of a built-in command (`gnome:settings.mouse`).
    pub fn command_info(&self, id: &str) -> Option<&MacosInfo> {
        self.commands.get(id)
    }

    pub fn commands(&self) -> &HashMap<String, MacosInfo> {
        &self.commands
    }
}

/// The installed index, loaded on first use. Unit tests start from an empty one.
pub fn installed() -> &'static AliasDb {
    static DB: OnceLock<AliasDb> = OnceLock::new();
    DB.get_or_init(|| if cfg!(test) { AliasDb::default() } else { AliasDb::load_dirs(&AliasDb::default_dirs()) })
}

#[cfg(test)]
#[path = "../tests/aliases_tests.rs"]
mod tests;
