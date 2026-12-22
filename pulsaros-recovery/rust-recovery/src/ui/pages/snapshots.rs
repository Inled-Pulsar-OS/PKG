//! System snapshots of the installed system: start one or restore one.
use crate::backend::snapshots::{self, Snapshot};
use crate::backend::{exec_cmd, log_msg};
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::icons::create_icon_widget;
use crate::ui::task;
use crate::ui::widgets::{button, clear_list, list, note_row, page, row, Kind};
use gtk4::prelude::*;
use gtk4::{Align, Box as GtkBox, Label, ListBox, Orientation, SelectionMode};
use std::cell::Cell;
use std::rc::Rc;

fn reason_text(r: &str) -> String {
    if let Some(rest) = r.strip_prefix("before-restore-of-") {
        return fill(tr("State before restoring {name}"), &[("name", rest)]);
    }
    match r {
        "pacman" | "apt" | "update" => tr("Before a system update"),
        "manual" => tr("Taken manually"),
        "baseline" => tr("Initial state"),
        other => other.to_string(),
    }
}

/// 2026-12-18T20:34:03+01:00 -> 2026-12-18  20:34
fn date_text(d: &str) -> String {
    d.replace('T', "  ").chars().take(17).collect()
}

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(
        &tr("System Snapshots"),
        &tr("Pulsar OS takes a snapshot before each update. Restoring one brings the system back to that moment; your files in /home are not touched, and the current state is kept as a snapshot too."),
    );
    let (sw, lb) = list(SelectionMode::None);
    p.body.append(&sw);

    let status = Label::new(None);
    status.add_css_class("hint");
    status.set_halign(Align::Start);
    status.set_wrap(true);
    status.set_xalign(0.0);
    p.body.append(&status);

    let back = button(&tr("Back"), Kind::Secondary);
    {
        let ctx = ctx.clone();
        back.connect_clicked(move |_| ctx.show(Page::Utilities));
    }
    p.footer.append(&back);

    let ctx2 = ctx.clone();
    ctx.on_enter(Page::Snapshots, move || load(&ctx2, &lb, &status));
    p.root.upcast()
}

fn load(ctx: &Shared, lb: &ListBox, status: &Label) {
    clear_list(lb);
    status.set_text("");
    let Some(disk) = ctx.state.borrow().disk.clone() else {
        lb.append(&note_row(&tr("No Pulsar OS system was found on this computer.")));
        return;
    };
    lb.append(&note_row(&tr("Reading snapshots…")));

    let (lb, status) = (lb.clone(), status.clone());
    let dev = disk.clone();
    task::run(
        move || {
            if !snapshots::tool_available() {
                return Err(tr("The snapshot tool (pulsaros-snapshot) is not installed in this Recovery system."));
            }
            snapshots::list(&dev)
        },
        move |res| {
            clear_list(&lb);
            match res {
                Err(e) => {
                    log_msg(&format!("Snapshots: {}", e));
                    lb.append(&note_row(&fill(tr("Could not read the snapshots: {error}"), &[("error", &e)])));
                }
                Ok(list) if list.is_empty() => lb.append(&note_row(&tr("There are no snapshots yet. The next update will create one."))),
                Ok(list) => {
                    for s in list {
                        lb.append(&snapshot_row(&disk, s, &status));
                    }
                }
            }
        },
    );
}

fn snapshot_row(disk: &str, s: Snapshot, status: &Label) -> gtk4::ListBoxRow {
    let mut sub = reason_text(&s.reason);
    if s.pinned {
        sub.push_str(&format!("  ·  {}", tr("kept")));
    }
    let r = row(&s.id, Some(create_icon_widget("/usr/share/pulsaros-recovery/timemachine.png", "restart", 34)), &date_text(&s.date), &sub);

    let actions = GtkBox::new(Orientation::Horizontal, 8);
    actions.set_valign(Align::Center);
    let start = button(&tr("Start"), Kind::Secondary);
    start.set_tooltip_text(Some(&tr("Boot into this snapshot without changing anything")));
    let restore = button(&tr("Restore"), Kind::Primary);
    actions.append(&start);
    actions.append(&restore);
    if let Some(h) = r.child().and_then(|c| c.downcast::<GtkBox>().ok()) {
        h.append(&actions);
    }

    // Restoring changes the system: the button needs a second click.
    let armed = Rc::new(Cell::new(false));
    {
        let (disk, id, status, armed) = (disk.to_string(), s.id.clone(), status.clone(), armed.clone());
        restore.connect_clicked(move |b| {
            if !armed.get() {
                armed.set(true);
                b.set_label(&tr("Confirm restore"));
                let (b, armed) = (b.clone(), armed.clone());
                glib::timeout_add_local_once(std::time::Duration::from_secs(6), move || {
                    if armed.get() {
                        armed.set(false);
                        b.set_label(&tr("Restore"));
                    }
                });
                return;
            }
            b.set_sensitive(false);
            status.set_text(&tr("Restoring…"));
            let (b, status, armed, disk, id) = (b.clone(), status.clone(), armed.clone(), disk.clone(), id.clone());
            task::run(
                move || snapshots::promote(&disk, &id),
                move |res| match res {
                    Ok(_) => {
                        status.set_text(&tr("Restored. Restarting…"));
                        std::thread::spawn(|| {
                            let _ = exec_cmd("sync; systemctl reboot || reboot");
                        });
                    }
                    Err(e) => {
                        status.set_text(&fill(tr("The restore failed and nothing was changed: {error}"), &[("error", &e)]));
                        b.set_sensitive(true);
                        b.set_label(&tr("Restore"));
                        armed.set(false);
                    }
                },
            );
        });
    }
    {
        let (disk, id, status) = (disk.to_string(), s.id.clone(), status.clone());
        start.connect_clicked(move |b| {
            b.set_sensitive(false);
            status.set_text(&tr("Starting the snapshot…"));
            let (b, status, disk, id) = (b.clone(), status.clone(), disk.clone(), id.clone());
            task::run(
                move || snapshots::boot(&disk, &id),
                move |res| {
                    b.set_sensitive(true);
                    if let Err(e) = res {
                        status.set_text(&fill(
                            tr("Could not start it from here ({error}). Choose it in the boot menu (rEFInd or GRUB) instead."),
                            &[("error", &e)],
                        ));
                    }
                },
            );
        });
    }
    r
}
