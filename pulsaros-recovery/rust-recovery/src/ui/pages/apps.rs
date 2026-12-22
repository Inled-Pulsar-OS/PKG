//! Review which applications and drivers to put back after the restore.
use crate::backend::models::{AppType, InstalledApp};
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::widgets::{button, clear_list, label, list, page, Kind};
use gtk4::prelude::*;
use gtk4::{Box as GtkBox, CheckButton, ListBoxRow, Orientation, SelectionMode};
use std::cell::RefCell;
use std::rc::Rc;

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Applications and drivers"), &tr("These will be reinstalled after the restore. Untick what you don't want."));

    let tools = GtkBox::new(Orientation::Horizontal, 8);
    let all = button(&tr("Select all"), Kind::Secondary);
    let none = button(&tr("Select none"), Kind::Secondary);
    let count = label("", "hint");
    count.set_hexpand(true);
    count.set_halign(gtk4::Align::End);
    count.set_wrap(false);
    tools.append(&all);
    tools.append(&none);
    tools.append(&count);
    p.body.append(&tools);

    let (sw, lb) = list(SelectionMode::None);
    p.body.append(&sw);

    let back = button(&tr("Back"), Kind::Secondary);
    let go = button(&tr("Restore System"), Kind::Primary);
    p.footer.append(&back);
    p.footer.append(&go);

    let checks: Rc<RefCell<Vec<CheckButton>>> = Rc::new(RefCell::new(Vec::new()));

    {
        let (ctx2, lb, count, checks) = (ctx.clone(), lb.clone(), count.clone(), checks.clone());
        ctx.on_enter(Page::Apps, move || {
            clear_list(&lb);
            checks.borrow_mut().clear();
            let apps = ctx2.state.borrow().apps.clone();
            count.set_text(&fill(tr("{n} found"), &[("n", &apps.len().to_string())]));
            for app in &apps {
                let row = ListBoxRow::new();
                let h = GtkBox::new(Orientation::Horizontal, 12);
                h.add_css_class("row-box");
                let chk = CheckButton::with_label(&app.name);
                chk.set_active(true);
                chk.set_hexpand(true);
                h.append(&chk);
                let kind = match app.app_type {
                    AppType::Driver => tr("Driver"),
                    AppType::Application => tr("App"),
                    AppType::Flatpak => "Flatpak".to_string(),
                };
                let badge = label(&kind, "badge");
                badge.set_valign(gtk4::Align::Center);
                h.append(&badge);
                h.append(&label(&app.version, "row-sub"));
                row.set_child(Some(&h));
                lb.append(&row);
                checks.borrow_mut().push(chk);
            }
        });
    }
    {
        let c1 = checks.clone();
        all.connect_clicked(move |_| c1.borrow().iter().for_each(|c| c.set_active(true)));
        let checks = checks.clone();
        none.connect_clicked(move |_| checks.borrow().iter().for_each(|c| c.set_active(false)));
    }
    {
        let ctx = ctx.clone();
        back.connect_clicked(move |_| ctx.show(Page::Target));
    }
    {
        let (ctx, checks) = (ctx.clone(), checks.clone());
        go.connect_clicked(move |_| {
            let kept: Vec<InstalledApp> = ctx
                .state
                .borrow()
                .apps
                .iter()
                .zip(checks.borrow().iter())
                .filter(|(_, c)| c.is_active())
                .map(|(a, _)| a.clone())
                .collect();
            ctx.run_restore(kept);
        });
    }
    p.root.upcast()
}
