//! UI tests. `harness = false`: libuikit allows one App and one event loop per process, so this binary builds every
//! scenario in one App, runs the loop once, checks from inside it, and reports. It needs a display: run it through
//! `tests/isolated-session.sh` (a private Xvfb with its own D-Bus and HOME), as `ctest` does.
#![allow(dead_code)]

#[path = "../examples/counter.rs"]
mod counter;
#[path = "../examples/form.rs"]
mod form;
#[path = "../examples/hello.rs"]
mod hello;

use std::cell::{Cell, RefCell};
use std::rc::Rc;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Arc;

use pulsar_uikit::*;

thread_local! {
    static FAILURES: RefCell<Vec<String>> = RefCell::new(Vec::new());
    static CHECKS: Cell<usize> = Cell::new(0);
}

macro_rules! check {
    ($cond:expr) => {
        check!($cond, stringify!($cond))
    };
    ($cond:expr, $($msg:tt)+) => {{
        CHECKS.with(|c| c.set(c.get() + 1));
        if !$cond {
            let m = format!("{}:{}: {}", file!(), line!(), format!($($msg)+));
            eprintln!("FAIL {m}");
            FAILURES.with(|f| f.borrow_mut().push(m));
        }
    }};
}

/// Counts drops: proves closures are released with the app.
struct DropFlag(Rc<Cell<u32>>);
impl Drop for DropFlag {
    fn drop(&mut self) {
        self.0.set(self.0.get() + 1);
    }
}

fn main() {
    let code = run();
    std::process::exit(code);
}

fn run() -> i32 {
    let dropped = Rc::new(Cell::new(0));
    let posted_ok = Arc::new(AtomicUsize::new(0));
    {
        let app = App::new("rust-ui-test", Some("org.pulsar.RustUiTest")).expect("App::new (is there a display?)");
        let hello = hello::build(&app).unwrap();
        let counter = counter::build(&app).unwrap();
        let settings = form::build(&app).unwrap();

        // A callback that panics, one that is dropped with the app, a menu, a popover, a sidebar.
        let flag = DropFlag(dropped.clone());
        let boom = Button::new("boom").unwrap().on_click(|| panic!("expected panic in a callback"));
        let held = Button::new("held").unwrap().on_click(move || {
            let _keep = &flag;
        });
        let seen = Rc::new(RefCell::new(Vec::<String>::new()));
        let menu = Menu::new().unwrap();
        let hits = Rc::new(Cell::new(0));
        let copy = menu.item_with_icon("Copy", Icon::DocOnDoc, { let h = hits.clone(); move || h.set(h.get() + 1) }).unwrap();
        menu.separator().unwrap();
        menu.set_shortcut(copy, "Ctrl+C").unwrap();
        menu.set_checked(copy, true).unwrap();
        let sub = Menu::new().unwrap();
        sub.item("Inner", || {}).unwrap();
        menu.submenu("More", &sub).unwrap();
        let menu_button = MenuButton::new("Actions", &menu).unwrap().icon(Icon::Ellipsis);
        let pop_label = Label::new("Popover").unwrap();
        let popover = Popover::new(&pop_label).unwrap();
        let sidebar = Sidebar::new(&[SidebarItem::header("Fruit"), SidebarItem::item("apple", "Apple", Icon::Star), SidebarItem::item("pear", "Pear", Icon::Star)])
            .unwrap()
            .on_select({ let s = seen.clone(); move |id| s.borrow_mut().push(id.to_owned()) })
            .selected_item("apple");
        let slider = Slider::new(0.5, 0.0, 1.0).unwrap();
        let slider_seen = Rc::new(Cell::new(-1.0));
        let slider = slider.on_change({ let s = slider_seen.clone(); move |v| s.set(v) });
        let field = TextField::new("f").unwrap();
        let submitted = Rc::new(RefCell::new(String::new()));
        let typed = Rc::new(RefCell::new(String::new()));
        let field = field
            .on_change({ let t = typed.clone(); move |s| *t.borrow_mut() = s.to_owned() })
            .on_submit({ let s = submitted.clone(); move |t| *s.borrow_mut() = t.to_owned() });
        let progress = ProgressBar::spinner().unwrap();
        let ui = VStack::new()
            .unwrap()
            .padding(8.0)
            .child(&boom)
            .child(&held)
            .child(&menu_button)
            .child(&slider)
            .child(&field)
            .child(&progress)
            .child(IconView::new(Icon::Gear, 24.0).unwrap().foreground(Color::from_hex("#0A84FF").unwrap()))
            .child(&pop_label);
        let split = SplitView::new(&sidebar, ui).unwrap().sidebar_width(180.0);
        let misc = app.window("Misc").size(480, 360).content(split).build().unwrap();

        let quit = app.handle();
        let thread_posted = posted_ok.clone();
        let main_thread = std::thread::current().id();
        let t = std::thread::spawn(move || {
            // post() is the only thread-safe entry point
            post(move || {
                if std::thread::current().id() == main_thread {
                    thread_posted.fetch_add(1, Ordering::SeqCst);
                }
            })
            .unwrap();
        });
        t.join().unwrap();

        app.after(0.5, move || {
            // hello: the title, the quit button closes the loop later
            check!(hello.title.text().unwrap() == "Hello, Pulsar");
            check!(hello.window.is_open());
            hello.title.set_text("Changed").unwrap();
            check!(hello.title.text().unwrap() == "Changed");

            // counter
            check!(counter.label.text().unwrap() == "0");
            for _ in 0..3 {
                counter.plus.click().unwrap();
            }
            check!(counter.label.text().unwrap() == "3");
            counter.minus.click().unwrap();
            check!(counter.label.text().unwrap() == "2");
            counter.reset.click().unwrap();
            check!(counter.label.text().unwrap() == "0");

            // form: a user action writes into State, State writes into widgets, observers refresh the summary
            check!(settings.toggle.is_on().unwrap());
            settings.toggle.send_key(Key::Space).unwrap();
            check!(!settings.wifi.get().unwrap());
            check!(settings.summary.text().unwrap().contains("Wi-Fi off"));
            settings.wifi.set(true).unwrap();
            check!(settings.toggle.is_on().unwrap());
            settings.volume.set(0.9).unwrap();
            check!((settings.slider.value().unwrap() - 0.9).abs() < 1e-6);
            check!(settings.summary.text().unwrap().contains("90%"));
            settings.field.set_text("Studio").unwrap();
            settings.field.send_text("!").unwrap();
            check!(settings.name.get().unwrap() == "Studio!");
            settings.theme.set(2).unwrap();
            check!(settings.picker.selected().unwrap() == 2);
            check!(theme::appearance().unwrap() == Appearance::Dark);

            // callbacks: panics are contained, user input reaches closures, programmatic setters stay silent
            boom.click().unwrap();
            check!(true, "survived a panicking callback");
            slider.set_value(0.25).unwrap();
            check!(slider_seen.get() == -1.0, "set_value must not run on_change");
            slider.send_key(Key::Right).unwrap();
            check!(slider_seen.get() > 0.25, "got {}", slider_seen.get());
            field.send_text("hi").unwrap();
            check!(*typed.borrow() == "hi");
            field.send_key(Key::Enter).unwrap();
            check!(*submitted.borrow() == "hi");
            sidebar.select("pear").unwrap();
            check!(sidebar.selection().unwrap() == "pear");
            sidebar.set_items(&[SidebarItem::item("fig", "Fig", Icon::Star)]).unwrap();
            check!(menu.set_enabled(copy, false).is_ok());
            check!(popover.is_shown().unwrap() == false);
            progress.set_value(0.5).unwrap();
            check!(progress.value().unwrap() == Some(0.5));
            progress.set_indeterminate().unwrap();
            check!(progress.value().unwrap().is_none());

            // settings, jelly, i18n
            settings::set_i32("rust.number", 7).unwrap();
            settings::set_string("rust.text", "ñ").unwrap();
            check!(settings::get_i32("rust.number", 0).unwrap() == 7);
            check!(settings::get_string("rust.text", "").unwrap() == "ñ");
            check!(settings::contains("rust.number").unwrap());
            settings::remove("rust.number").unwrap();
            check!(!settings::contains("rust.number").unwrap());
            jelly::set_intensity(1.25).unwrap();
            check!((jelly::intensity() - 1.25).abs() < 1e-6);
            check!(jelly::set_intensity(9.0).unwrap_err().kind() == ErrorKind::InvalidArgument);
            check!(i18n::tr("Open") == "Open");
            check!(theme::accent_choices().len() == 8);

            check!(is_ui_thread());

            // layout containers refuse nonsense instead of crashing
            let row = VStack::new().unwrap();
            check!(row.add(&row).is_err(), "a container must not contain itself");

            misc.close().unwrap();
            hello.window.close().unwrap();
            let _ = quit.quit(if FAILURES.with(|f| f.borrow().is_empty()) { 0 } else { 1 });
            let _keep_alive = (hello, counter, settings, menu_button, popover, misc);
        })
        .unwrap();

        let exit = app.run();
        check!(exit == 0, "exit code {exit}");
        check!(hits.get() == 0);
        // `held` (and its DropFlag) is still alive here: the widget handle and the window tree own it
        let _ = held;
    } // App dropped: every callback must be released

    check!(dropped.get() == 1, "closure with DropFlag was dropped {} times", dropped.get());
    check!(posted_ok.load(Ordering::SeqCst) == 1, "post() from another thread ran on the UI thread");

    let failures = FAILURES.with(|f| f.borrow().len());
    let checks = CHECKS.with(|c| c.get());
    if failures == 0 {
        println!("rust ui test: {checks} checks passed");
        0
    } else {
        println!("rust ui test: {failures} of {checks} checks FAILED");
        1
    }
}
