//! Root search: turns (query, apps, commands, settings, frecency) into display sections.
use crate::i18n::{fill, tr};
use std::collections::HashMap;

use super::aliases::{self, AliasDb, MacosInfo};
use super::commands::Command;
use super::frecency::Frecency;
use super::ranker::{self, Indexed};
use super::settings::Settings;

pub const SUGGESTION_MIN: f64 = 50.0;
pub const SUGGESTION_MAX: usize = 6;
const LEARNED_STEP: i64 = 3000;
const LEARNED_MAX: i64 = 4;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RowKind {
    App,
    Command,
    File,
    Clipboard,
    Calc,
    Fallback,
}

#[derive(Clone, Debug, PartialEq)]
pub struct ActionDesc {
    /// `open`, `run`, `open_url`, `favorite`, `alias`, `disable`, ...
    pub id: String,
    pub title: String,
    /// `Some` for plain process spawns; `None` when the UI handles the id itself.
    pub argv: Option<Vec<String>>,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Row {
    pub id: String,
    pub title: String,
    pub subtitle: String,
    pub breadcrumb: String,
    pub icon_name: String,
    pub kind: RowKind,
    pub checked: Option<bool>,
    pub alias: Option<String>,
    pub favorite: bool,
    /// Show an alert before running (destructive command).
    pub confirm: bool,
    pub actions: Vec<ActionDesc>,
    /// macOS name(s) of this app or setting ("Finder"), shown dimmed after the title.
    pub macos: Option<String>,
}

impl Row {
    /// Minimal row for UI-provided results (files, clipboard, calculator).
    pub fn simple(kind: RowKind, id: &str, title: &str, subtitle: &str, icon: &str) -> Row {
        Row {
            id: id.into(),
            title: title.into(),
            subtitle: subtitle.into(),
            breadcrumb: String::new(),
            icon_name: icon.into(),
            kind,
            checked: None,
            alias: None,
            favorite: false,
            confirm: false,
            actions: vec![ActionDesc { id: "open".into(), title: tr("Open"), argv: None }],
            macos: None,
        }
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct Section {
    pub title: String,
    pub rows: Vec<Row>,
}

/// Plain app input (convert from `crate::apps::DesktopApp` in the UI layer).
#[derive(Clone, Debug, Default)]
pub struct AppEntry {
    /// Stable id, e.g. `app:firefox.desktop`.
    pub id: String,
    pub name: String,
    pub comment: String,
    pub icon: String,
    pub keywords: Vec<String>,
    /// macOS names of the app (`Finder`), from the alias index (`aliases::AliasDb::decorate`).
    pub macos: Vec<String>,
    /// Words that find the app through its macOS names.
    pub aliases: Vec<String>,
}

pub struct Ctx<'a> {
    pub apps: &'a [AppEntry],
    pub commands: &'a [Command],
    /// Command id -> checked, from `commands::probe_states`.
    pub states: &'a HashMap<String, bool>,
    pub settings: &'a Settings,
    pub frecency: &'a Frecency,
    /// Unix seconds.
    pub now: i64,
    /// UI-provided rows (Calc first, then File/Clipboard) added to Results.
    pub extra: &'a [Row],
}

/// Ranker input for every app and command, built once when either list changes.
pub struct SearchIndex {
    items: Vec<Indexed>,
    /// macOS names of the commands that have one (settings panels), by command id.
    cmd_macos: HashMap<String, MacosInfo>,
}

impl SearchIndex {
    pub fn new(apps: &[AppEntry], commands: &[Command]) -> Self {
        Self::with_aliases(apps, commands, aliases::installed())
    }

    /// Same with an explicit alias index (the installed one in `new`).
    pub fn with_aliases(apps: &[AppEntry], commands: &[Command], db: &AliasDb) -> Self {
        let cmd_macos: HashMap<String, MacosInfo> =
            commands.iter().filter_map(|c| db.command_info(&c.id).map(|i| (c.id.clone(), i.clone()))).collect();
        let items = apps
            .iter()
            .map(|a| Indexed::with_aliases(&a.id, &a.name, &a.keywords, &a.aliases))
            .chain(commands.iter().map(|c| {
                let terms = cmd_macos.get(&c.id).map(MacosInfo::search_terms).unwrap_or_default();
                Indexed::with_aliases(&c.id, &c.title, &c.keywords, &terms)
            }))
            .collect();
        SearchIndex { items, cmd_macos }
    }
}

pub struct RootSearch;

fn actions(settings: &Settings, id: &str, primary: ActionDesc) -> Vec<ActionDesc> {
    let fav = if settings.is_favorite(id) { tr("Remove from Favorites") } else { tr("Add to Favorites") };
    vec![
        primary,
        ActionDesc { id: "favorite".into(), title: fav, argv: None },
        ActionDesc { id: "alias".into(), title: tr("Set Alias"), argv: None },
        ActionDesc { id: "disable".into(), title: tr("Disable"), argv: None },
    ]
}

fn app_row(a: &AppEntry, s: &Settings) -> Row {
    Row {
        id: a.id.clone(),
        title: a.name.clone(),
        subtitle: a.comment.clone(),
        breadcrumb: String::new(),
        icon_name: a.icon.clone(),
        kind: RowKind::App,
        checked: None,
        alias: s.alias(&a.id).map(String::from),
        favorite: s.is_favorite(&a.id),
        confirm: false,
        actions: actions(s, &a.id, ActionDesc { id: "open".into(), title: tr("Open"), argv: None }),
        macos: macos_label(&a.macos, &a.name),
    }
}

/// The macOS names to show next to `title`, without repeating the title itself.
fn macos_label(names: &[String], title: &str) -> Option<String> {
    MacosInfo { names: names.to_vec(), aliases: Vec::new() }.label_for(title)
}

fn cmd_row(c: &Command, ctx: &Ctx) -> Row {
    Row {
        id: c.id.clone(),
        title: c.title.clone(),
        subtitle: c.breadcrumb.clone(),
        breadcrumb: c.breadcrumb.clone(),
        icon_name: c.icon.clone(),
        kind: RowKind::Command,
        checked: ctx.states.get(&c.id).copied(),
        alias: ctx.settings.alias(&c.id).map(String::from),
        favorite: ctx.settings.is_favorite(&c.id),
        confirm: c.confirm,
        actions: actions(
            ctx.settings,
            &c.id,
            ActionDesc { id: "run".into(), title: tr("Run"), argv: Some(c.argv.clone()) },
        ),
        macos: None,
    }
}

impl RootSearch {
    fn row_by_id(id: &str, ctx: &Ctx) -> Option<Row> {
        if ctx.settings.is_disabled(id) {
            return None;
        }
        if let Some(a) = ctx.apps.iter().find(|a| a.id == id) {
            return Some(app_row(a, ctx.settings));
        }
        ctx.commands.iter().find(|c| c.id == id).map(|c| cmd_row(c, ctx))
    }

    /// Builds a throwaway index; callers that search per keystroke use `sections_indexed`.
    #[cfg(test)]
    pub fn sections(query: &str, ctx: &Ctx) -> Vec<Section> {
        Self::sections_indexed(query, ctx, &SearchIndex::new(ctx.apps, ctx.commands))
    }

    /// `index` must be built from the same `ctx.apps` and `ctx.commands`.
    pub fn sections_indexed(query: &str, ctx: &Ctx, index: &SearchIndex) -> Vec<Section> {
        let q = query.trim();
        let mut out = Vec::new();
        if q.is_empty() {
            Self::root(ctx, &mut out);
        } else {
            Self::query(q, ctx, index, &mut out);
        }
        for row in out.iter_mut().flat_map(|s| s.rows.iter_mut()).filter(|r| r.kind == RowKind::Command) {
            if let Some(info) = index.cmd_macos.get(&row.id) {
                row.macos = info.label_for(&row.title);
            }
        }
        out.retain(|s| !s.rows.is_empty());
        out
    }

    fn root(ctx: &Ctx, out: &mut Vec<Section>) {
        let fav_rows: Vec<Row> =
            ctx.settings.favorites().iter().filter_map(|id| Self::row_by_id(id, ctx)).collect();
        let suggestions: Vec<Row> = ctx
            .frecency
            .top(ctx.now, SUGGESTION_MIN, usize::MAX)
            .iter()
            .filter(|id| !ctx.settings.is_favorite(id))
            .filter_map(|id| Self::row_by_id(id, ctx))
            .take(SUGGESTION_MAX)
            .collect();
        out.push(Section { title: tr("Favorites"), rows: fav_rows });
        out.push(Section { title: tr("Suggestions"), rows: suggestions });
        out.push(Section {
            title: tr("Commands"),
            rows: ctx
                .commands
                .iter()
                .filter(|c| !ctx.settings.is_disabled(&c.id))
                .map(|c| cmd_row(c, ctx))
                .collect(),
        });
        let mut apps: Vec<&AppEntry> = ctx.apps.iter().filter(|a| !ctx.settings.is_disabled(&a.id)).collect();
        apps.sort_by_key(|a| (a.name.to_lowercase(), a.id.clone()));
        out.push(Section { title: tr("Applications"), rows: apps.iter().map(|a| app_row(a, ctx.settings)).collect() });
    }

    fn query(q: &str, ctx: &Ctx, index: &SearchIndex, out: &mut Vec<Section>) {
        let rq = ranker::Query::new(q);
        let mut scored: Vec<(&Indexed, i64)> = index
            .items
            .iter()
            .filter(|i| !ctx.settings.is_disabled(&i.id))
            .filter_map(|i| {
                let s = ranker::score_indexed(rq.as_ref()?, i, ctx.settings.alias(&i.id))?;
                let learned = (ctx.frecency.learned(q, &i.id) as i64).min(LEARNED_MAX) * LEARNED_STEP;
                let fre = (ctx.frecency.score(&i.id, ctx.now).min(300.0) * 3.0) as i64;
                Some((i, s + learned + fre))
            })
            .collect();
        scored.sort_by(|a, b| b.1.cmp(&a.1).then_with(|| a.0.title_lc.cmp(&b.0.title_lc)).then_with(|| a.0.id.cmp(&b.0.id)));

        let mut rows: Vec<Row> = ctx.extra.iter().filter(|r| r.kind == RowKind::Calc).cloned().collect();
        rows.extend(scored.iter().filter_map(|(i, _)| Self::row_by_id(&i.id, ctx)));
        rows.extend(ctx.extra.iter().filter(|r| r.kind != RowKind::Calc).cloned());
        out.push(Section { title: tr("Results"), rows });

        let enc = urlencoding::encode(q);
        out.push(Section {
            title: tr("Search the web"),
            rows: ctx
                .settings
                .fallbacks()
                .iter()
                .map(|f| {
                    let url = f.url.replace("{q}", &enc);
                    let mut r = Row::simple(RowKind::Fallback, &format!("fallback:{}", f.name.to_lowercase()), &fill(tr("Use \"{query}\" with {engine}"), &[("query", q), ("engine", &f.name)]), &url, "web-browser-symbolic");
                    r.actions = vec![ActionDesc { id: "open_url".into(), title: fill(tr("Search {engine}"), &[("engine", &f.name)]), argv: Some(vec!["xdg-open".into(), url]) }];
                    r
                })
                .collect(),
        });
    }
}

#[cfg(test)]
#[path = "../tests/root_search_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "../tests/search_snapshot_tests.rs"]
mod snapshot_tests;
