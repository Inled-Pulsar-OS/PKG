//! Shared application context: the page stack, navigation and the state that
//! survives from one page to the next. Pages never reference each other; they
//! go through `Ctx::show` and the helpers in `flows`.
use crate::backend::models::{BtrfsTarget, EncryptedTarget, InstalledApp, NetworkStatus, NetConnType, RecoveryMode, UnlockCaller};
use gtk4::prelude::*;
use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(crate) enum Page {
    Utilities,
    Snapshots,
    Internet,
    Wifi,
    Usb,
    Browser,
    NoImage,
    Target,
    Unlock,
    Apps,
    Progress,
    Done,
    Failed,
    Rescue,
    Logs,
    Share,
}

impl Page {
    pub(crate) const ALL: [Page; 16] = [
        Page::Utilities,
        Page::Snapshots,
        Page::Internet,
        Page::Wifi,
        Page::Usb,
        Page::Browser,
        Page::NoImage,
        Page::Target,
        Page::Unlock,
        Page::Apps,
        Page::Progress,
        Page::Done,
        Page::Failed,
        Page::Rescue,
        Page::Logs,
        Page::Share,
    ];

    pub(crate) fn name(self) -> &'static str {
        match self {
            Page::Utilities => "utilities",
            Page::Snapshots => "snapshots",
            Page::Internet => "internet",
            Page::Wifi => "wifi",
            Page::Usb => "usb",
            Page::Browser => "browser",
            Page::NoImage => "no-image",
            Page::Target => "target",
            Page::Unlock => "unlock",
            Page::Apps => "apps",
            Page::Progress => "progress",
            Page::Done => "done",
            Page::Failed => "failed",
            Page::Rescue => "rescue",
            Page::Logs => "logs",
            Page::Share => "share",
        }
    }
}

pub(crate) struct State {
    pub mode: RecoveryMode,
    /// Human description of where the image comes from, shown on the target page.
    pub source: String,
    /// Page that "Back" returns to from the target page.
    pub origin: Page,
    pub target: Option<BtrfsTarget>,
    /// Folder the file browser opens in.
    pub browse_from: String,
    pub apps: Vec<InstalledApp>,
    pub unlock: Option<(EncryptedTarget, UnlockCaller)>,
    /// Partition of the installed system the current tool works on (None = none found).
    pub disk: Option<String>,
    /// Text handed to the share page, and the page it returns to.
    pub share_text: String,
    pub share_back: Page,
    /// Error text for the failed page.
    pub error: String,
}

pub(crate) struct Ctx {
    pub window: libadwaita::ApplicationWindow,
    pub stack: gtk4::Stack,
    pub state: RefCell<State>,
    pub net: RefCell<NetworkStatus>,
    /// One-line message under the card ("no system found", ...).
    pub notice: gtk4::Label,
    runner: RefCell<Option<Rc<dyn Fn(Vec<InstalledApp>)>>>,
    enter: RefCell<HashMap<Page, Rc<dyn Fn()>>>,
    net_listeners: RefCell<Vec<Rc<dyn Fn(&NetworkStatus)>>>,
}

pub(crate) type Shared = Rc<Ctx>;

impl Ctx {
    pub(crate) fn new(window: libadwaita::ApplicationWindow, stack: gtk4::Stack, notice: gtk4::Label) -> Shared {
        Rc::new(Ctx {
            window,
            stack,
            notice,
            runner: RefCell::new(None),
            state: RefCell::new(State {
                mode: RecoveryMode::Local,
                source: String::new(),
                origin: Page::Utilities,
                target: None,
                browse_from: "/".to_string(),
                apps: Vec::new(),
                unlock: None,
                disk: None,
                share_text: String::new(),
                share_back: Page::Logs,
                error: String::new(),
            }),
            net: RefCell::new(NetworkStatus { is_connected: false, conn_type: NetConnType::None, conn_name: String::new() }),
            enter: RefCell::new(HashMap::new()),
            net_listeners: RefCell::new(Vec::new()),
        })
    }

    /// Registers the code that prepares `page` every time it is about to be shown.
    pub(crate) fn on_enter(&self, page: Page, f: impl Fn() + 'static) {
        self.enter.borrow_mut().insert(page, Rc::new(f));
    }

    pub(crate) fn show(&self, page: Page) {
        let hook = self.enter.borrow().get(&page).cloned();
        if let Some(h) = hook {
            h();
        }
        self.stack.set_visible_child_name(page.name());
    }

    /// Shows a short message under the card for a few seconds.
    pub(crate) fn notify(&self, text: &str) {
        self.notice.set_text(text);
        self.notice.set_visible(true);
        let n = self.notice.clone();
        let shown = text.to_string();
        glib::timeout_add_local_once(std::time::Duration::from_secs(8), move || {
            if n.text() == shown {
                n.set_visible(false);
            }
        });
    }

    /// The progress page registers how to start the restore; any page can then launch it.
    pub(crate) fn set_restore_runner(&self, f: impl Fn(Vec<InstalledApp>) + 'static) {
        *self.runner.borrow_mut() = Some(Rc::new(f));
    }

    pub(crate) fn run_restore(&self, apps: Vec<InstalledApp>) {
        let r = self.runner.borrow().clone();
        if let Some(r) = r {
            r(apps);
        }
    }

    pub(crate) fn current(&self) -> Option<String> {
        self.stack.visible_child_name().map(|n| n.to_string())
    }

    /// Calls `f` now and every time the network state is refreshed.
    pub(crate) fn watch_network(&self, f: impl Fn(&NetworkStatus) + 'static) {
        let f: Rc<dyn Fn(&NetworkStatus)> = Rc::new(f);
        f(&self.net.borrow());
        self.net_listeners.borrow_mut().push(f);
    }

    pub(crate) fn publish_network(&self, st: NetworkStatus) {
        *self.net.borrow_mut() = st.clone();
        let listeners: Vec<_> = self.net_listeners.borrow().clone();
        for l in listeners {
            l(&st);
        }
    }
}
