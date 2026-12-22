//! Choose which installed system to restore (unencrypted, or an encrypted disk to unlock first).
use crate::backend::models::{BtrfsTarget, EncryptedTarget, InstalledApp, UnlockCaller};
use crate::backend::demo::is_demo_mode;
use crate::backend::{exec_cmd, find_btrfs_targets, find_encrypted_targets, scan_installed_applications};
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::flows;
use crate::ui::icons::create_icon_widget;
use crate::ui::task;
use crate::ui::widgets::{button, clear_list, label, list, note_row, page, row, Kind};
use gtk4::prelude::*;
use gtk4::SelectionMode;
use std::cell::RefCell;
use std::fs;
use std::rc::Rc;

enum Entry {
    Open(BtrfsTarget),
    Locked(EncryptedTarget),
}

fn discover() -> Vec<Entry> {
    let mut targets = find_btrfs_targets();
    let mut enc = find_encrypted_targets();
    if targets.is_empty() && enc.is_empty() && is_demo_mode() {
        targets.push(BtrfsTarget {
            _disk_path: "/dev/demo-nvme0n1".into(),
            part_path: "/dev/demo-nvme0n1p2 (demo)".into(),
            label: "Pulsar OS Demo".into(),
            uuid: "demo-btrfs-uuid-0000".into(),
            size: "500.0G".into(),
        });
        enc.push(EncryptedTarget {
            disk_path: "/dev/demo-nvme0n1".into(),
            part_path: "/dev/demo-nvme0n1p3 (demo, encrypted)".into(),
            label: "Pulsar OS Demo Encrypted".into(),
            uuid: "demo-luks-uuid-1111".into(),
            size: "250.0G".into(),
            is_unlocked: false,
            mapper_name: "pulsar_cryptroot".into(),
        });
    }
    let mut out: Vec<Entry> = targets.into_iter().map(Entry::Open).collect();
    out.extend(enc.into_iter().filter(|e| !e.is_unlocked).map(Entry::Locked));
    out
}

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(
        &tr("Choose the system to restore"),
        &tr("The system (@) is replaced with a clean copy. Your accounts and the files in /home are kept."),
    );
    let source = label("", "hint");
    p.body.append(&source);
    let (sw, lb) = list(SelectionMode::Single);
    p.body.append(&sw);

    let back = button(&tr("Back"), Kind::Secondary);
    let restore = button(&tr("Restore System"), Kind::Primary);
    restore.set_sensitive(false);
    p.footer.append(&back);
    p.footer.append(&restore);

    let entries: Rc<RefCell<Vec<Entry>>> = Rc::new(RefCell::new(Vec::new()));

    {
        let (ctx2, source, lb, restore, entries) = (ctx.clone(), source.clone(), lb.clone(), restore.clone(), entries.clone());
        ctx.on_enter(Page::Target, move || {
            let desc = ctx2.state.borrow().source.clone();
            source.set_text(&fill(tr("Source: {source}"), &[("source", &desc)]));
            ctx2.state.borrow_mut().target = None;
            restore.set_sensitive(false);
            clear_list(&lb);
            lb.append(&note_row(&tr("Looking for Pulsar OS installations…")));
            let (lb, entries) = (lb.clone(), entries.clone());
            task::run(discover, move |found| {
                clear_list(&lb);
                if found.is_empty() {
                    lb.append(&note_row(&tr("No Pulsar OS installation was found (Btrfs or encrypted). Use Disk Utility to inspect your drives.")));
                }
                for (i, e) in found.iter().enumerate() {
                    let r = match e {
                        Entry::Open(t) => row(&i.to_string(), Some(create_icon_widget("", "hard-drive", 34)), &format!("{} ({})", t.label, t.size), &t.part_path),
                        Entry::Locked(t) => row(
                            &i.to_string(),
                            Some(create_icon_widget("", "lock", 34)),
                            &fill(tr("Encrypted disk ({size})"), &[("size", &t.size)]),
                            &fill(tr("{part} · locked, click to unlock"), &[("part", &t.part_path)]),
                        ),
                    };
                    lb.append(&r);
                }
                *entries.borrow_mut() = found;
            });
        });
    }

    {
        let (ctx, entries, restore) = (ctx.clone(), entries.clone(), restore.clone());
        lb.connect_row_selected(move |_, r| {
            let idx = r.and_then(|r| r.widget_name().parse::<usize>().ok());
            let target = idx.and_then(|i| match entries.borrow().get(i) {
                Some(Entry::Open(t)) => Some(t.clone()),
                _ => None,
            });
            restore.set_sensitive(target.is_some());
            ctx.state.borrow_mut().target = target;
        });
    }
    {
        let (ctx, entries) = (ctx.clone(), entries.clone());
        lb.connect_row_activated(move |_, r| {
            let Some(i) = r.widget_name().parse::<usize>().ok() else { return };
            let locked = match entries.borrow().get(i) {
                Some(Entry::Locked(t)) => Some(t.clone()),
                _ => None,
            };
            if let Some(enc) = locked {
                flows::ask_unlock(&ctx, enc, UnlockCaller::Target);
            }
        });
    }
    {
        let ctx = ctx.clone();
        back.connect_clicked(move |_| {
            let origin = ctx.state.borrow().origin;
            ctx.show(origin);
        });
    }
    {
        let ctx = ctx.clone();
        restore.connect_clicked(move |b| {
            let Some(target) = ctx.state.borrow().target.clone() else { return };
            b.set_sensitive(false);
            let (ctx, b) = (ctx.clone(), b.clone());
            // Apps and drivers of the old system, so they can be reinstalled afterwards.
            task::run(
                move || scan_apps(&target),
                move |apps| {
                    b.set_sensitive(true);
                    if apps.is_empty() {
                        ctx.run_restore(Vec::new());
                    } else {
                        ctx.state.borrow_mut().apps = apps;
                        ctx.show(Page::Apps);
                    }
                },
            );
        });
    }
    p.root.upcast()
}

fn scan_apps(target: &BtrfsTarget) -> Vec<InstalledApp> {
    let mnt = "/tmp/pulsar_audit_root";
    let _ = fs::create_dir_all(mnt);
    let _ = exec_cmd(&format!("umount -l {} 2>/dev/null || true", mnt));
    let _ = exec_cmd(&format!("mount -t btrfs -o ro,subvol=@ {} {}", target.part_path, mnt));
    let apps = scan_installed_applications(mnt);
    let _ = exec_cmd(&format!("umount -l {} 2>/dev/null || true", mnt));
    apps
}
