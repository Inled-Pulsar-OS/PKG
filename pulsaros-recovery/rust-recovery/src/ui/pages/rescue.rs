//! Copy a user folder from the installed system to an external drive.
use crate::backend::{copy_folder_with_progress, exec_cmd, find_btrfs_targets, log_msg, scan_external_drives};
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::task;
use crate::ui::widgets::{button, form_row, label, page, progress_bar, Kind};
use gtk4::prelude::*;
use gtk4::{DropDown, StringList};
use std::cell::RefCell;
use std::fs;
use std::path::Path;
use std::rc::Rc;

struct Options {
    src_names: Vec<String>,
    src_paths: Vec<String>,
    dst_names: Vec<String>,
    dst_paths: Vec<String>,
}

fn scan() -> Options {
    let (mut src_names, mut src_paths) = (Vec::new(), Vec::new());
    if let Some(t) = find_btrfs_targets().first() {
        let mnt = "/tmp/pulsar_rescue_pool";
        let _ = fs::create_dir_all(mnt);
        let _ = exec_cmd(&format!("mountpoint -q {m} || mount -t btrfs -o ro,subvol=@home {p} {m}", m = mnt, p = t.part_path));
        if let Ok(entries) = fs::read_dir(mnt) {
            for e in entries.flatten() {
                let user = e.file_name().to_string_lossy().to_string();
                if user == "lost+found" || user.starts_with('.') {
                    continue;
                }
                let root = format!("{}/{}", mnt, user);
                src_names.push(fill(tr("Everything in /home/{user}"), &[("user", &user)]));
                src_paths.push(root.clone());
                for sub in ["Documents", "Desktop", "Downloads", "Pictures", "Projects", "Videos", "Music"] {
                    let p = format!("{}/{}", root, sub);
                    if Path::new(&p).exists() {
                        src_names.push(format!("/home/{}/{}", user, sub));
                        src_paths.push(p);
                    }
                }
            }
        }
    }
    let (mut dst_names, mut dst_paths) = (Vec::new(), Vec::new());
    for d in scan_external_drives() {
        dst_names.push(format!("{} ({} · {})", d.label, d.size, d.mount_point));
        dst_paths.push(d.mount_point);
    }
    Options { src_names, src_paths, dst_names, dst_paths }
}

fn model(names: &[String], empty: String) -> StringList {
    if names.is_empty() {
        StringList::new(&[empty.as_str()])
    } else {
        StringList::new(&names.iter().map(|s| s.as_str()).collect::<Vec<_>>())
    }
}

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Rescue Files"), &tr("Copy a folder from your installed system to a USB drive."));

    let src = DropDown::new(None::<StringList>, gtk4::Expression::NONE);
    let dst = DropDown::new(None::<StringList>, gtk4::Expression::NONE);
    p.body.append(&form_row(&tr("Copy from"), &src));
    p.body.append(&form_row(&tr("Copy to"), &dst));
    let refresh = button(&tr("Refresh drives"), Kind::Secondary);
    refresh.set_halign(gtk4::Align::Start);
    p.body.append(&refresh);

    let bar = progress_bar();
    bar.set_margin_top(8);
    bar.set_visible(false);
    let status = label("", "hint");
    p.body.append(&bar);
    p.body.append(&status);

    let back = button(&tr("Back"), Kind::Secondary);
    let start = button(&tr("Copy"), Kind::Primary);
    p.footer.append(&back);
    p.footer.append(&start);

    let opts: Rc<RefCell<Options>> = Rc::new(RefCell::new(Options { src_names: vec![], src_paths: vec![], dst_names: vec![], dst_paths: vec![] }));

    let load = {
        let (src, dst, status, opts, start) = (src.clone(), dst.clone(), status.clone(), opts.clone(), start.clone());
        Rc::new(move || {
            status.set_text(&tr("Looking for folders and drives…"));
            start.set_sensitive(false);
            let (src, dst, status, opts, start) = (src.clone(), dst.clone(), status.clone(), opts.clone(), start.clone());
            task::run(scan, move |o| {
                src.set_model(Some(&model(&o.src_names, tr("No user folders found"))));
                dst.set_model(Some(&model(&o.dst_names, tr("No USB drive found"))));
                start.set_sensitive(!o.src_paths.is_empty() && !o.dst_paths.is_empty());
                status.set_text(&if o.dst_paths.is_empty() { tr("Plug in a USB drive and choose Refresh drives.") } else { String::new() });
                *opts.borrow_mut() = o;
            });
        })
    };
    {
        let l = load.clone();
        ctx.on_enter(Page::Rescue, move || l());
        refresh.connect_clicked(move |_| load());
    }
    {
        let ctx = ctx.clone();
        back.connect_clicked(move |_| ctx.show(Page::Utilities));
    }
    {
        let (src, dst, bar, status, opts, back2) = (src.clone(), dst.clone(), bar.clone(), status.clone(), opts.clone(), back.clone());
        start.connect_clicked(move |b| {
            let (from, to) = {
                let o = opts.borrow();
                match (o.src_paths.get(src.selected() as usize), o.dst_paths.get(dst.selected() as usize)) {
                    (Some(f), Some(t)) => (f.clone(), t.clone()),
                    _ => return,
                }
            };
            b.set_sensitive(false);
            back2.set_sensitive(false);
            bar.set_visible(true);
            bar.set_fraction(0.05);
            status.set_text(&tr("Copying…"));
            let (b, back, bar, status) = (b.clone(), back2.clone(), bar.clone(), status.clone());
            task::stream(
                move |tx| {
                    let t1 = tx.clone();
                    let res = copy_folder_with_progress(
                        &from,
                        &to,
                        move |f: f64, m: &str| {
                            let _ = t1.send((f, m.to_string(), false));
                        },
                        |m: &str| log_msg(m),
                    );
                    let _ = match res {
                        Ok(_) => tx.send((1.0, tr("The copy finished."), true)),
                        Err(e) => tx.send((0.0, fill(tr("The copy failed: {error}"), &[("error", &e.to_string())]), true)),
                    };
                },
                move |(f, text, done): (f64, String, bool)| {
                    bar.set_fraction(f);
                    status.set_text(&text);
                    if done {
                        b.set_sensitive(true);
                        back.set_sensitive(true);
                    }
                    done
                },
            );
        });
    }
    p.root.upcast()
}
