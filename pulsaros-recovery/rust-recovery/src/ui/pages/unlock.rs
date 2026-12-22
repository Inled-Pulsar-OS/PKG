//! Passphrase prompt for an encrypted (LUKS) system disk.
use crate::backend::models::UnlockCaller;
use crate::backend::{log_msg, unlock_luks_partition};
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::flows;
use crate::ui::task;
use crate::ui::widgets::{button, label, page, Kind};
use gtk4::prelude::*;
use gtk4::{Align, PasswordEntry, Spinner};
use std::rc::Rc;

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Unlock the encrypted disk"), "");
    let subtitle = label("", "page-subtitle");
    p.root.insert_child_after(&subtitle, p.root.first_child().as_ref());
    let device = label("", "hint");
    p.body.append(&device);

    let entry = PasswordEntry::new();
    entry.set_show_peek_icon(true);
    entry.set_placeholder_text(Some(&tr("Disk passphrase")));
    p.body.append(&entry);

    let spinner = Spinner::new();
    spinner.set_halign(Align::Start);
    spinner.set_visible(false);
    p.body.append(&spinner);
    let error = label("", "err");
    error.set_visible(false);
    p.body.append(&error);

    let back = button(&tr("Back"), Kind::Secondary);
    let unlock = button(&tr("Unlock"), Kind::Primary);
    p.footer.append(&back);
    p.footer.append(&unlock);

    {
        let (ctx, entry, error, spinner, unlock, device, subtitle) =
            (ctx.clone(), entry.clone(), error.clone(), spinner.clone(), unlock.clone(), device.clone(), subtitle.clone());
        ctx.clone().on_enter(Page::Unlock, move || {
            let st = ctx.state.borrow();
            if let Some((enc, caller)) = &st.unlock {
                device.set_text(&fill(tr("Partition {part} · {size}"), &[("part", &enc.part_path), ("size", &enc.size)]));
                subtitle.set_text(&match caller {
                    UnlockCaller::Chroot => tr("Enter the passphrase to open the system terminal."),
                    UnlockCaller::Rescue => tr("Enter the passphrase to rescue files from your home folder."),
                    UnlockCaller::Logs => tr("Enter the passphrase to read the system logs."),
                    UnlockCaller::Snapshots => tr("Enter the passphrase to see the system snapshots."),
                    UnlockCaller::Target => tr("Enter the passphrase to use this disk for the restore."),
                });
            }
            entry.set_text("");
            error.set_visible(false);
            spinner.set_visible(false);
            spinner.set_spinning(false);
            unlock.set_sensitive(true);
            entry.grab_focus();
        });
    }

    {
        let ctx = ctx.clone();
        back.connect_clicked(move |_| {
            let to_target = matches!(ctx.state.borrow().unlock, Some((_, UnlockCaller::Target)));
            ctx.show(if to_target { Page::Target } else { Page::Utilities });
        });
    }

    let go = {
        let (ctx, entry, error, spinner, unlock) = (ctx.clone(), entry.clone(), error.clone(), spinner.clone(), unlock.clone());
        Rc::new(move || {
            let Some((enc, caller)) = ctx.state.borrow().unlock.clone() else { return };
            let pw = entry.text().to_string();
            if pw.is_empty() {
                error.set_text(&tr("Enter the disk passphrase."));
                error.set_visible(true);
                return;
            }
            error.set_visible(false);
            spinner.set_visible(true);
            spinner.set_spinning(true);
            unlock.set_sensitive(false);
            let (ctx, entry, error, spinner, unlock) = (ctx.clone(), entry.clone(), error.clone(), spinner.clone(), unlock.clone());
            task::run(
                move || unlock_luks_partition(&enc.part_path, &pw, &enc.mapper_name),
                move |res| {
                    spinner.set_spinning(false);
                    spinner.set_visible(false);
                    unlock.set_sensitive(true);
                    match res {
                        Ok(dev) => {
                            log_msg(&format!("Unlocked {}", dev));
                            flows::after_unlock(&ctx, caller, dev);
                        }
                        Err(e) => {
                            error.set_text(&e);
                            error.set_visible(true);
                            entry.grab_focus();
                        }
                    }
                },
            );
        })
    };
    {
        let g = go.clone();
        unlock.connect_clicked(move |_| g());
        entry.connect_activate(move |_| go());
    }
    p.root.upcast()
}
