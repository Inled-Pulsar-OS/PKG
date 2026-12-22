//! Home page: what can be done from Recovery.
use crate::backend::models::{RecoveryMode, UnlockCaller};
use crate::backend::{detect_local_image, is_root, launch_terminal_with_command, log_msg};
use crate::i18n::tr;
use crate::ui::ctx::{Page, Shared};
use crate::ui::flows;
use crate::ui::icons::create_icon_widget;
use crate::ui::task;
use crate::ui::widgets::{label, list, page, row};
use gtk4::prelude::*;
use gtk4::SelectionMode;
use std::process::Command;

struct Item {
    id: &'static str,
    icon_file: &'static str,
    icon: &'static str,
    title: String,
    sub: String,
    /// Binary that must exist for the item to be offered.
    needs: Option<&'static str>,
}

fn has(bin: &str) -> bool {
    Command::new("sh").arg("-c").arg(format!("command -v {}", bin)).output().map(|o| o.status.success()).unwrap_or(false)
}

fn items() -> (Vec<Item>, Vec<Item>) {
    let restore = vec![
        Item {
            id: "snapshots",
            icon_file: "/usr/share/pulsaros-recovery/timemachine.png",
            icon: "restart",
            title: tr("System Snapshots"),
            sub: tr("Go back to how the system was before an update."),
            needs: None,
        },
        Item {
            id: "reinstall",
            icon_file: "/usr/share/pulsaros-recovery/reinstall.png",
            icon: "restore",
            title: tr("Reinstall Pulsar OS"),
            sub: tr("Use the system image stored on this computer. Your accounts and /home are kept."),
            needs: None,
        },
        Item { id: "usb", icon_file: "", icon: "usb", title: tr("Restore from a USB drive"), sub: tr("Use a system image (.squashfs) from a USB drive."), needs: None },
        Item {
            id: "internet",
            icon_file: "/usr/share/pulsaros-recovery/internet.png",
            icon: "globe",
            title: tr("Download from the Internet"),
            sub: tr("Download the official system image and reinstall."),
            needs: None,
        },
    ];
    let tools = vec![
        Item { id: "disk", icon_file: "/usr/share/pulsaros-recovery/diskutility.png", icon: "hard-drive", title: tr("Disk Utility"), sub: tr("Inspect, repair, format or resize partitions."), needs: Some("gparted") },
        Item { id: "rescue", icon_file: "", icon: "folder", title: tr("Rescue Files"), sub: tr("Copy your folders to a USB drive."), needs: None },
        Item { id: "chroot", icon_file: "/usr/share/pulsaros-recovery/terminal.png", icon: "terminal", title: tr("System Terminal"), sub: tr("A root terminal inside your installed system."), needs: None },
        Item { id: "terminal", icon_file: "/usr/share/pulsaros-recovery/terminal.png", icon: "terminal", title: tr("Terminal"), sub: tr("A root terminal for this recovery system."), needs: None },
        Item { id: "logs", icon_file: "", icon: "file-text", title: tr("Logs"), sub: tr("Installer and system logs, to read or share."), needs: None },
        Item { id: "browser", icon_file: "/usr/share/pulsaros-recovery/safari.png", icon: "globe", title: tr("Seafari"), sub: tr("Browse the web to look for help."), needs: Some("seafari") },
    ];
    (restore, tools)
}

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Pulsar OS Recovery"), &tr("Choose what you want to do."));

    let (sw, lb) = list(SelectionMode::None);
    // one list, two headed groups: a header row per group
    let (restore, tools) = items();
    let add_group = |title: String, items: Vec<Item>| {
        let hdr = gtk4::ListBoxRow::new();
        hdr.set_selectable(false);
        hdr.set_activatable(false);
        hdr.add_css_class("group-header");
        let l = label(&title, "group-title");
        l.set_margin_start(12);
        l.set_margin_top(8);
        l.set_margin_bottom(2);
        hdr.set_child(Some(&l));
        lb.append(&hdr);
        for it in items {
            if let Some(bin) = it.needs {
                if !has(bin) {
                    continue;
                }
            }
            lb.append(&row(it.id, Some(create_icon_widget(it.icon_file, it.icon, 30)), &it.title, &it.sub));
        }
    };
    add_group(tr("Restore"), restore);
    add_group(tr("Tools"), tools);
    p.body.append(&sw);

    let busy = label(&tr("Looking for the system image…"), "hint");
    busy.set_visible(false);
    p.footer.set_halign(gtk4::Align::Start);
    p.footer.append(&busy);

    {
        let ctx = ctx.clone();
        let busy = busy.clone();
        lb.connect_row_activated(move |l, r| {
            let id = r.widget_name().to_string();
            activate(&ctx, &id, l, &busy);
        });
    }
    p.root.upcast()
}

fn activate(ctx: &Shared, id: &str, lb: &gtk4::ListBox, busy: &gtk4::Label) {
    match id {
        "snapshots" => {
            let c = ctx.clone();
            flows::with_system_disk(ctx, UnlockCaller::Snapshots, move |disk| {
                c.state.borrow_mut().disk = disk;
                c.show(Page::Snapshots);
            });
        }
        "reinstall" => {
            lb.set_sensitive(false);
            busy.set_visible(true);
            let (c, lb, busy) = (ctx.clone(), lb.clone(), busy.clone());
            task::run(
                || detect_local_image(&|m: &str| log_msg(m)),
                move |found| {
                    lb.set_sensitive(true);
                    busy.set_visible(false);
                    match found {
                        Some(_) => flows::start_restore(&c, RecoveryMode::Local, tr("System image on this computer"), Page::Utilities),
                        None => c.show(Page::NoImage),
                    }
                },
            );
        }
        "usb" => ctx.show(Page::Usb),
        "internet" => ctx.show(Page::Internet),
        "rescue" => {
            let c = ctx.clone();
            flows::with_system_disk(ctx, UnlockCaller::Rescue, move |disk| {
                c.state.borrow_mut().disk = disk;
                c.show(Page::Rescue);
            });
        }
        "chroot" => {
            let c = ctx.clone();
            flows::with_system_disk(ctx, UnlockCaller::Chroot, move |disk| match disk {
                Some(d) => flows::open_chroot(&c, d),
                None => c.notify(&tr("No Pulsar OS system was found on this computer.")),
            });
        }
        "logs" => {
            let c = ctx.clone();
            flows::with_system_disk(ctx, UnlockCaller::Logs, move |disk| flows::open_logs(&c, disk));
        }
        "disk" => spawn_gui("export PATH=/usr/sbin:/usr/bin:/sbin:/bin; (sudo -E gparted || gparted || gnome-disks) >/tmp/gparted.log 2>&1 &"),
        "browser" => spawn_gui("MOZ_DISABLE_CONTENT_SANDBOX=1 seafari >/tmp/seafari-recovery.log 2>&1 &"),
        "terminal" => {
            let cmd = if is_root() { "bash" } else { "sudo bash" };
            if let Err(e) = launch_terminal_with_command("Pulsar OS Recovery Terminal", cmd) {
                log_msg(&format!("Failed to open terminal: {}", e));
                ctx.notify(&tr("Could not open a terminal."));
            }
        }
        _ => {}
    }
}

/// Starts a graphical tool as the recovery user, allowing root-owned programs to reach the display.
fn spawn_gui(cmd: &str) {
    log_msg(&format!("Launching: {}", cmd));
    let full = format!("export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin; xhost +SI:localuser:root >/dev/null 2>&1 || xhost +local: >/dev/null 2>&1 || true; {}", cmd);
    let _ = Command::new("sh").arg("-c").arg(full).spawn();
}
