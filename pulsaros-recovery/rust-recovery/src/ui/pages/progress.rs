//! The restore in progress, and its two outcomes.
use crate::backend::models::{InstalledApp, RecoveryUpdate};
use crate::backend::restore::{run_restoration, NO_LOCAL_IMAGE};
use crate::backend::{collect_installation_logs, log_msg};
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::flows;
use crate::ui::task;
use crate::ui::widgets::{button, label, message_page, page, progress_bar, Kind};
use gtk4::prelude::*;
use gtk4::{Expander, ScrolledWindow, TextView, WrapMode};
use std::process::Command;

pub(crate) fn build_progress(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Restoring Pulsar OS…"), &tr("Do not turn off the computer."));
    let step = label(&tr("Starting…"), "row-title");
    let bar = progress_bar();
    p.body.append(&step);
    p.body.append(&bar);

    let view = TextView::new();
    view.set_editable(false);
    view.set_monospace(true);
    view.set_wrap_mode(WrapMode::WordChar);
    view.add_css_class("log-view");
    let scroll = ScrolledWindow::builder().min_content_height(170).vexpand(true).child(&view).build();
    scroll.add_css_class("log-view");
    let details = Expander::new(Some(&tr("Details")));
    details.set_child(Some(&scroll));
    p.body.append(&details);

    let ctx2 = ctx.clone();
    ctx.set_restore_runner(move |apps: Vec<InstalledApp>| {
        let ctx = ctx2.clone();
        let (target, mode) = {
            let st = ctx.state.borrow();
            (st.target.clone(), st.mode.clone())
        };
        let Some(target) = target else { return };
        bar.set_fraction(0.0);
        step.set_text(&tr("Starting…"));
        view.buffer().set_text("");
        ctx.show(Page::Progress);

        let (bar, step, view, scroll) = (bar.clone(), step.clone(), view.clone(), scroll.clone());
        task::stream(
            move |tx| {
                let t1 = tx.clone();
                let t2 = tx.clone();
                let progress = move |f: f64, m: &str| {
                    let _ = t1.send(RecoveryUpdate::Progress(f, m.to_string()));
                };
                let log = move |line: &str| {
                    log_msg(line);
                    let _ = t2.send(RecoveryUpdate::Log(line.to_string()));
                };
                progress(0.05, "Scanning target partition...");
                log(&format!("Target partition: {}", target.part_path));
                let res = run_restoration(&target, mode, apps, progress, log);
                let _ = tx.send(RecoveryUpdate::Finished(res));
            },
            move |msg| match msg {
                RecoveryUpdate::Progress(f, text) => {
                    bar.set_fraction(f);
                    step.set_text(&text);
                    false
                }
                RecoveryUpdate::Log(line) => {
                    let buf = view.buffer();
                    buf.insert(&mut buf.end_iter(), &format!("{}\n", line));
                    let adj = scroll.vadjustment();
                    adj.set_value(adj.upper());
                    false
                }
                RecoveryUpdate::Finished(res) => {
                    match res {
                        Ok(_) => ctx.show(Page::Done),
                        Err(e) if e == NO_LOCAL_IMAGE => ctx.show(Page::NoImage),
                        Err(e) => {
                            log_msg(&format!("Restoration error: {}", e));
                            ctx.state.borrow_mut().error = e;
                            ctx.show(Page::Failed);
                        }
                    }
                    true
                }
            },
        );
    });
    p.root.upcast()
}

pub(crate) fn build_done(_ctx: &Shared) -> gtk4::Widget {
    let p = message_page(
        "complete",
        64,
        &tr("Restoration complete"),
        &tr("Pulsar OS was restored. Your files, settings and apps in /home are intact. Restart to start the restored system."),
    );
    let restart = button(&tr("Restart"), Kind::Primary);
    restart.connect_clicked(|_| {
        let _ = Command::new("sh").arg("-c").arg("sync; sudo -n systemctl reboot -i -f || sudo -n reboot -f").spawn();
    });
    p.footer.append(&restart);
    p.root.upcast()
}

pub(crate) fn build_failed(ctx: &Shared) -> gtk4::Widget {
    let p = message_page("error", 56, &tr("The restore failed"), "");
    let msg = label("", "err");
    msg.set_halign(gtk4::Align::Center);
    msg.set_max_width_chars(60);
    msg.set_selectable(true);
    p.body.append(&msg);

    let back = button(&tr("Back"), Kind::Secondary);
    let logs = button(&tr("View logs"), Kind::Secondary);
    let share = button(&tr("Share logs"), Kind::Secondary);
    let other = button(&tr("Try another image"), Kind::Primary);
    for b in [&back, &logs, &share, &other] {
        p.footer.append(b);
    }
    {
        let ctx2 = ctx.clone();
        ctx.on_enter(Page::Failed, move || {
            let e = ctx2.state.borrow().error.clone();
            msg.set_text(&fill(tr("{error}\nSee the logs for details."), &[("error", &e)]));
        });
    }
    {
        let c = ctx.clone();
        back.connect_clicked(move |_| c.show(Page::Utilities));
        let c = ctx.clone();
        logs.connect_clicked(move |_| flows::open_logs(&c, None));
        let c = ctx.clone();
        share.connect_clicked(move |_| {
            {
                let mut st = c.state.borrow_mut();
                st.share_text = collect_installation_logs(None);
                st.share_back = Page::Failed;
            }
            c.show(Page::Share);
        });
        let c = ctx.clone();
        other.connect_clicked(move |_| c.show(Page::Usb));
    }
    p.root.upcast()
}
