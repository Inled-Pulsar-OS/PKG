//! Installer and system logs, to read, copy or share.
use crate::backend::collect_installation_logs;
use crate::i18n::tr;
use crate::ui::ctx::{Page, Shared};
use crate::ui::task;
use crate::ui::widgets::{button, page, Kind};
use gtk4::prelude::*;
use gtk4::{ScrolledWindow, TextView, WrapMode};

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Logs"), &tr("Installer, partitioning and system events."));

    let view = TextView::new();
    view.set_editable(false);
    view.set_monospace(true);
    view.set_wrap_mode(WrapMode::WordChar);
    view.add_css_class("log-view");
    view.set_left_margin(10);
    view.set_right_margin(10);
    view.set_top_margin(8);
    view.set_bottom_margin(8);
    let scroll = ScrolledWindow::builder().vexpand(true).child(&view).build();
    scroll.add_css_class("log-view");
    p.body.append(&scroll);

    let back = button(&tr("Back"), Kind::Secondary);
    let copy = button(&tr("Copy"), Kind::Secondary);
    let share = button(&tr("Share…"), Kind::Primary);
    for b in [&back, &copy, &share] {
        p.footer.append(b);
    }

    {
        let (ctx2, view, scroll) = (ctx.clone(), view.clone(), scroll.clone());
        ctx.on_enter(Page::Logs, move || {
            view.buffer().set_text(&tr("Reading logs…"));
            let part = ctx2.state.borrow().disk.clone();
            let (ctx, view, scroll) = (ctx2.clone(), view.clone(), scroll.clone());
            task::run(
                move || collect_installation_logs(part.as_deref()),
                move |text| {
                    view.buffer().set_text(&text);
                    ctx.state.borrow_mut().share_text = text;
                    glib::idle_add_local_once(move || {
                        let adj = scroll.vadjustment();
                        adj.set_value(adj.upper());
                    });
                },
            );
        });
    }
    {
        let c = ctx.clone();
        back.connect_clicked(move |_| c.show(Page::Utilities));
        let c = ctx.clone();
        share.connect_clicked(move |_| {
            c.state.borrow_mut().share_back = Page::Logs;
            c.show(Page::Share);
        });
        let ctx = ctx.clone();
        copy.connect_clicked(move |b| {
            if let Some(d) = gtk4::gdk::Display::default() {
                d.clipboard().set_text(&ctx.state.borrow().share_text);
                b.set_label(&tr("Copied"));
                let b = b.clone();
                glib::timeout_add_local_once(std::time::Duration::from_millis(1500), move || b.set_label(&tr("Copy")));
            }
        });
    }
    p.root.upcast()
}
