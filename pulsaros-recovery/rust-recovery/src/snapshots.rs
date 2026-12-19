//! System snapshots screen: list the snapshots of the installed system and
//! restore one (or start it) with a click. The work is done by
//! `pulsaros-snapshot --device <partition>`.
use gtk4::prelude::*;
use gtk4::{Box as GtkBox, Button, HeaderBar, Label, ListBox, Orientation, ScrolledWindow, SelectionMode};

use crate::system::exec_cmd;

#[derive(Clone, Debug)]
struct Snap {
    id: String,
    date: String,
    reason: String,
    pinned: bool,
}

fn shell_quote(s: &str) -> String {
    format!("'{}'", s.replace('\'', "'\\''"))
}

fn load(dev: &str) -> Result<Vec<Snap>, String> {
    let out = exec_cmd(&format!("pulsaros-snapshot --device {} list --json", shell_quote(dev)))?;
    let v: serde_json::Value = serde_json::from_str(out.trim()).map_err(|e| format!("unreadable snapshot list: {}", e))?;
    Ok(v.as_array()
        .map(|a| {
            a.iter()
                .map(|s| Snap {
                    id: s["id"].as_str().unwrap_or("").to_string(),
                    date: s["date"].as_str().unwrap_or("").to_string(),
                    reason: s["reason"].as_str().unwrap_or("").to_string(),
                    pinned: s["pinned"].as_bool().unwrap_or(false),
                })
                .filter(|s| !s.id.is_empty())
                .collect()
        })
        .unwrap_or_default())
}

fn pretty_reason(r: &str) -> String {
    if let Some(rest) = r.strip_prefix("before-restore-of-") {
        return format!("State before restoring {}", rest);
    }
    match r {
        "pacman" | "apt" | "update" => "Before a system update".to_string(),
        "manual" => "Taken manually".to_string(),
        "baseline" => "Baseline".to_string(),
        other => other.to_string(),
    }
}

fn pretty_date(d: &str) -> String {
    // 2026-12-18T20:34:03+01:00 -> 2026-12-18  20:34
    let d = d.replace('T', "  ");
    d.chars().take(17).collect()
}

pub(crate) fn show_snapshots_dialog(parent: &impl IsA<gtk4::Window>, part_path: Option<&str>) {
    let win = gtk4::Window::builder()
        .title("Pulsar OS — System Snapshots")
        .default_width(720)
        .default_height(520)
        .modal(true)
        .transient_for(parent)
        .build();
    let header = HeaderBar::new();
    header.set_show_title_buttons(true);
    win.set_titlebar(Some(&header));

    let root = GtkBox::new(Orientation::Vertical, 10);
    root.set_margin_start(16);
    root.set_margin_end(16);
    root.set_margin_top(16);
    root.set_margin_bottom(16);

    let title = Label::new(Some("System Snapshots"));
    title.add_css_class("title-2");
    title.set_halign(gtk4::Align::Start);
    root.append(&title);
    let info = Label::new(Some(
        "Pulsar OS takes a snapshot before each update. Restoring one brings the system back to that moment; \
         your files in /home are not touched, and the current state is kept as a snapshot too.",
    ));
    info.set_wrap(true);
    info.set_halign(gtk4::Align::Start);
    info.set_xalign(0.0);
    root.append(&info);

    let status = Label::new(None);
    status.set_halign(gtk4::Align::Start);
    status.set_xalign(0.0);
    status.set_wrap(true);

    let list = ListBox::new();
    list.set_selection_mode(SelectionMode::None);
    list.add_css_class("boxed-list");
    let scroll = ScrolledWindow::builder().vexpand(true).child(&list).build();
    root.append(&scroll);
    root.append(&status);
    win.set_child(Some(&root));

    let Some(dev) = part_path.map(|s| s.to_string()) else {
        status.set_text("No Pulsar OS system was found on this computer.");
        win.present();
        return;
    };

    match load(&dev) {
        Err(e) => status.set_text(&format!("Could not read the snapshots: {}", e)),
        Ok(snaps) if snaps.is_empty() => status.set_text("There are no snapshots yet. The next update will create one."),
        Ok(snaps) => {
            for s in snaps {
                let row = GtkBox::new(Orientation::Horizontal, 12);
                row.set_margin_start(12);
                row.set_margin_end(12);
                row.set_margin_top(10);
                row.set_margin_bottom(10);

                let tm_icon = gtk4::Image::from_file("/usr/share/pulsaros-recovery/timemachine.png");
                tm_icon.set_pixel_size(40);
                row.append(&tm_icon);

                let texts = GtkBox::new(Orientation::Vertical, 2);
                texts.set_hexpand(true);
                let l1 = Label::new(Some(&pretty_date(&s.date)));
                l1.set_halign(gtk4::Align::Start);
                l1.add_css_class("heading");
                let mut sub = pretty_reason(&s.reason);
                if s.pinned {
                    sub.push_str("  ·  kept");
                }
                let l2 = Label::new(Some(&sub));
                l2.set_halign(gtk4::Align::Start);
                l2.add_css_class("dim-label");
                texts.append(&l1);
                texts.append(&l2);
                row.append(&texts);

                let btn_start = Button::with_label("Start");
                btn_start.set_tooltip_text(Some("Boot into this snapshot without changing anything"));
                let btn_restore = Button::with_label("Restore and restart");
                btn_restore.add_css_class("suggested-action");
                row.append(&btn_start);
                row.append(&btn_restore);
                list.append(&row);

                {
                    let dev = dev.clone();
                    let id = s.id.clone();
                    let status = status.clone();
                    let armed = std::rc::Rc::new(std::cell::Cell::new(false));
                    btn_restore.connect_clicked(move |b| {
                        if !armed.get() {
                            // one more click to be sure: restoring changes the system
                            armed.set(true);
                            b.set_label("Confirm restore");
                            return;
                        }
                        b.set_sensitive(false);
                        status.set_text("Restoring…");
                        let cmd = format!("pulsaros-snapshot --device {} promote {}", shell_quote(&dev), shell_quote(&id));
                        match exec_cmd(&cmd) {
                            Ok(_) => {
                                status.set_text("Restored. Restarting…");
                                let _ = exec_cmd("sync; systemctl reboot || reboot");
                            }
                            Err(e) => {
                                status.set_text(&format!("The restore failed and nothing was changed: {}", e));
                                b.set_sensitive(true);
                                b.set_label("Restore and restart");
                                armed.set(false);
                            }
                        }
                    });
                }
                {
                    let dev = dev.clone();
                    let id = s.id.clone();
                    let status = status.clone();
                    btn_start.connect_clicked(move |_| {
                        status.set_text("Starting the snapshot…");
                        let cmd = format!("pulsaros-snapshot --device {} boot {}", shell_quote(&dev), shell_quote(&id));
                        if let Err(e) = exec_cmd(&cmd) {
                            status.set_text(&format!(
                                "Could not start it from here ({}). Choose it in the boot menu (rEFInd or GRUB) instead.",
                                e
                            ));
                        }
                    });
                }
            }
        }
    }
    win.present();
}
