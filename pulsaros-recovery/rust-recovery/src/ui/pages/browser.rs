//! A small file browser (no desktop portal in Recovery) to pick an image anywhere.
use crate::backend::models::RecoveryMode;
use crate::backend::{format_file_size, is_valid_base_squashfs};
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::flows;
use crate::ui::icons::create_icon_widget;
use crate::ui::widgets::{button, clear_list, label, list, page, row, Kind};
use gtk4::prelude::*;
use gtk4::{Box as GtkBox, Orientation, SelectionMode};
use std::fs;
use std::path::{Path, PathBuf};
use std::rc::Rc;

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Choose a system image"), "");

    let bar = GtkBox::new(Orientation::Horizontal, 6);
    let path_lbl = label("", "hint");
    path_lbl.set_hexpand(true);
    path_lbl.set_ellipsize(gtk4::pango::EllipsizeMode::Middle);
    path_lbl.set_wrap(false);
    bar.append(&path_lbl);
    p.body.append(&bar);

    let (sw, lb) = list(SelectionMode::Single);
    p.body.append(&sw);

    let back = button(&tr("Back"), Kind::Secondary);
    let pick = button(&tr("Use this image"), Kind::Primary);
    pick.set_sensitive(false);
    p.footer.append(&back);
    p.footer.append(&pick);

    let open: Rc<dyn Fn(&Path)> = {
        let (lb, path_lbl, pick) = (lb.clone(), path_lbl.clone(), pick.clone());
        Rc::new(move |dir: &Path| {
            clear_list(&lb);
            pick.set_sensitive(false);
            let dir = dir.canonicalize().unwrap_or_else(|_| dir.to_path_buf());
            path_lbl.set_text(&dir.display().to_string());

            if let Some(parent) = dir.parent() {
                lb.append(&row(&format!("DIR:{}", parent.display()), Some(create_icon_widget("", "folder-up", 22)), &tr("Parent folder"), ""));
            }
            let (mut dirs, mut files): (Vec<PathBuf>, Vec<PathBuf>) = (Vec::new(), Vec::new());
            if let Ok(entries) = fs::read_dir(&dir) {
                for e in entries.flatten() {
                    let path = e.path();
                    let name = path.file_name().and_then(|n| n.to_str()).unwrap_or_default().to_string();
                    if name.starts_with('.') {
                        continue;
                    }
                    if path.is_dir() {
                        dirs.push(path);
                    } else if path.is_file() && (name.ends_with(".squashfs") || name.ends_with(".sfs")) {
                        files.push(path);
                    }
                }
            }
            dirs.sort();
            files.sort();
            for d in dirs {
                let name = d.file_name().and_then(|n| n.to_str()).unwrap_or("").to_string();
                lb.append(&row(&format!("DIR:{}", d.display()), Some(create_icon_widget("", "folder", 22)), &format!("{}/", name), ""));
            }
            for f in files {
                let full = f.to_string_lossy().to_string();
                let name = f.file_name().and_then(|n| n.to_str()).unwrap_or("").to_string();
                let size = fs::metadata(&f).map(|m| format_file_size(m.len())).unwrap_or_default();
                let note = if is_valid_base_squashfs(&full) { tr("Pulsar OS system image") } else { tr("Smaller than a full system image") };
                lb.append(&row(&format!("FILE:{}", full), Some(create_icon_widget("", "package", 24)), &format!("{} ({})", name, size), &note));
            }
        })
    };

    // shortcuts
    let chips = GtkBox::new(Orientation::Horizontal, 4);
    for (dir, name) in [("/media", "/media"), ("/run/media", "/run/media"), ("/mnt", "/mnt"), ("/", "/")] {
        let c = gtk4::Button::with_label(name);
        c.add_css_class("chip");
        let open = open.clone();
        c.connect_clicked(move |_| open(Path::new(dir)));
        chips.append(&c);
    }
    bar.append(&chips);

    {
        let (ctx2, open) = (ctx.clone(), open.clone());
        ctx.on_enter(Page::Browser, move || {
            let start = ctx2.state.borrow().browse_from.clone();
            open(Path::new(&start));
        });
    }
    {
        let pick = pick.clone();
        lb.connect_row_selected(move |_, r| pick.set_sensitive(r.map(|r| r.widget_name().starts_with("FILE:")).unwrap_or(false)));
    }
    let choose = {
        let (ctx, lb) = (ctx.clone(), lb.clone());
        move || {
            let Some(r) = lb.selected_row() else { return };
            if let Some(path) = r.widget_name().strip_prefix("FILE:") {
                let file = Path::new(path).file_name().and_then(|n| n.to_str()).unwrap_or(path).to_string();
                flows::start_restore(&ctx, RecoveryMode::CustomImage(path.to_string()), fill(tr("Image ({file})"), &[("file", &file)]), Page::Usb);
            }
        }
    };
    {
        let choose = choose.clone();
        pick.connect_clicked(move |_| choose());
    }
    {
        let (open, choose) = (open.clone(), choose.clone());
        lb.connect_row_activated(move |_, r| {
            let name = r.widget_name().to_string();
            if let Some(d) = name.strip_prefix("DIR:") {
                open(Path::new(d));
            } else if name.starts_with("FILE:") {
                choose();
            }
        });
    }
    {
        let ctx = ctx.clone();
        back.connect_clicked(move |_| ctx.show(Page::Usb));
    }
    p.root.upcast()
}
