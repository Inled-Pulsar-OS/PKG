//! Search categories (the mode tabs). One place for ids, labels and per-category behavior.

use crate::i18n::tr;
use std::path::PathBuf;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Category {
    All,
    Applications,
    Files,
    Documents,
    Images,
    Audio,
    Video,
    Clipboard,
    Actions,
    Windows,
    Snippets,
    Calc,
    Web,
}

impl Category {
    /// Tab order.
    pub const ALL: [Category; 13] = [
        Category::All,
        Category::Applications,
        Category::Files,
        Category::Documents,
        Category::Images,
        Category::Audio,
        Category::Video,
        Category::Clipboard,
        Category::Actions,
        Category::Windows,
        Category::Snippets,
        Category::Calc,
        Category::Web,
    ];

    pub fn id(self) -> &'static str {
        match self {
            Category::All => "all",
            Category::Applications => "applications",
            Category::Files => "files",
            Category::Documents => "documents",
            Category::Images => "images",
            Category::Audio => "audio",
            Category::Video => "video",
            Category::Clipboard => "clipboard",
            Category::Actions => "actions",
            Category::Windows => "windows",
            Category::Snippets => "snippets",
            Category::Calc => "calc",
            Category::Web => "web",
        }
    }

    pub fn from_id(id: &str) -> Option<Category> {
        if id == "apps" {
            return Some(Category::Applications);
        }
        Category::ALL.into_iter().find(|c| c.id() == id)
    }

    /// Short tab label.
    pub fn label(self) -> String {
        match self {
            Category::All => tr("All"),
            Category::Applications => tr("Apps"),
            Category::Files => tr("Files"),
            Category::Documents => tr("Docs"),
            Category::Images => tr("Images"),
            Category::Audio => tr("Music"),
            Category::Video => tr("Videos"),
            Category::Clipboard => tr("Clip"),
            Category::Actions => tr("Actions"),
            Category::Windows => tr("Windows"),
            Category::Snippets => tr("Snippets"),
            Category::Calc => tr("Calc"),
            Category::Web => tr("Web"),
        }
    }

    pub fn glyph(self) -> &'static str {
        match self {
            Category::All | Category::Calc | Category::Web => "spotlight",
            Category::Applications => "applications",
            Category::Files | Category::Documents | Category::Images | Category::Audio | Category::Video => "files",
            Category::Clipboard => "clipboard",
            Category::Actions | Category::Windows | Category::Snippets => "actions",
        }
    }

    pub fn placeholder(self) -> String {
        match self {
            Category::All => tr("Spotlight Search..."),
            Category::Applications => tr("Search Applications..."),
            Category::Files => tr("Search Files..."),
            Category::Documents => tr("Search Documents..."),
            Category::Images => tr("Search Images..."),
            Category::Audio => tr("Search Music..."),
            Category::Video => tr("Search Videos..."),
            Category::Clipboard => tr("Search Clipboard..."),
            Category::Actions => tr("Search Commands & Settings..."),
            Category::Windows => tr("Filter Open Windows..."),
            Category::Snippets => tr("Search Snippets..."),
            Category::Calc => tr("Calculate (e.g. 24*15, $50 in EUR)..."),
            Category::Web => tr("Search the Web..."),
        }
    }

    /// Title of the file-search results section.
    pub fn section_title(self) -> String {
        match self {
            Category::Documents => tr("Documents"),
            Category::Images => tr("Images"),
            Category::Audio => tr("Music"),
            Category::Video => tr("Videos"),
            Category::All => tr("Results"),
            _ => tr("Files"),
        }
    }

    /// A file-type tab: browses a folder when the query is empty.
    pub fn is_file_tab(self) -> bool {
        matches!(
            self,
            Category::Files | Category::Documents | Category::Images | Category::Audio | Category::Video
        )
    }

    /// Whether Nautilus file search applies to this category.
    pub fn needs_file_search(self) -> bool {
        !matches!(
            self,
            Category::Applications
                | Category::Actions
                | Category::Clipboard
                | Category::Web
                | Category::Calc
                | Category::Windows
                | Category::Snippets
        )
    }

    /// Folder shown for an empty query. `None` for non-file tabs; `Files` and any missing
    /// XDG folder fall back to home.
    pub fn browse_dir(self) -> Option<PathBuf> {
        if !self.is_file_tab() {
            return None;
        }
        match self {
            Category::Documents => dirs::document_dir(),
            Category::Images => dirs::picture_dir(),
            Category::Audio => dirs::audio_dir(),
            Category::Video => dirs::video_dir(),
            _ => None,
        }
        .or_else(dirs::home_dir)
    }
}

#[cfg(test)]
#[path = "tests/category_tests.rs"]
mod tests;
