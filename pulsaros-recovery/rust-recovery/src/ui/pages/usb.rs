//! Pick a system image (.squashfs) from a connected USB drive.
use crate::backend::models::RecoveryMode;
use crate::backend::scan_usb_devices;
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::flows;
use crate::ui::icons::create_icon_widget;
use crate::ui::task;
use crate::ui::widgets::{button, clear_list, list, note_row, page, row, Kind};
use gtk4::prelude::*;
use gtk4::SelectionMode;
use std::path::Path;
use std::rc::Rc;

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Restore from a USB drive"), &tr("Plug in the drive with the system image (.squashfs) and choose it."));

    let tools = gtk4::Box::new(gtk4::Orientation::Horizontal, 8);
    let scan = button(&tr("Scan again"), Kind::Secondary);
    let browse = button(&tr("Browse files…"), Kind::Secondary);
    tools.append(&scan);
    tools.append(&browse);
    p.body.append(&tools);

    let (sw, lb) = list(SelectionMode::Single);
    p.body.append(&sw);

    let back = button(&tr("Back"), Kind::Secondary);
    let go = button(&tr("Continue"), Kind::Primary);
    go.set_sensitive(false);
    p.footer.append(&back);
    p.footer.append(&go);

    let refresh: Rc<dyn Fn()> = {
        let (lb, go) = (lb.clone(), go.clone());
        Rc::new(move || {
            clear_list(&lb);
            go.set_sensitive(false);
            lb.append(&note_row(&tr("Looking for images…")));
            let lb = lb.clone();
            task::run(scan_usb_devices, move |images| {
                clear_list(&lb);
                if images.is_empty() {
                    lb.append(&note_row(&tr("No .squashfs images found on the connected drives. Plug one in and scan again, or browse the files.")));
                }
                for img in images {
                    let title = format!("{} ({})", img.filename, img.size_str);
                    let sub = fill(tr("On {device} · {path}"), &[("device", &img.device_label), ("path", &img.file_path)]);
                    lb.append(&row(&img.file_path, Some(create_icon_widget("", "usb", 30)), &title, &sub));
                }
            });
        })
    };
    {
        let r = refresh.clone();
        ctx.on_enter(Page::Usb, move || r());
        scan.connect_clicked(move |_| refresh());
    }
    {
        let ctx = ctx.clone();
        browse.connect_clicked(move |_| {
            let start = ["/media", "/run/media"].into_iter().find(|d| Path::new(d).exists()).unwrap_or("/");
            ctx.state.borrow_mut().browse_from = start.to_string();
            ctx.show(Page::Browser);
        });
    }
    {
        let go = go.clone();
        lb.connect_row_selected(move |_, r| go.set_sensitive(r.map(|r| !r.widget_name().is_empty()).unwrap_or(false)));
    }
    let proceed: Rc<dyn Fn()> = {
        let (ctx, lb) = (ctx.clone(), lb.clone());
        Rc::new(move || {
            let Some(r) = lb.selected_row() else { return };
            let path = r.widget_name().to_string();
            if path.is_empty() {
                return;
            }
            let file = Path::new(&path).file_name().and_then(|n| n.to_str()).unwrap_or(&path).to_string();
            flows::start_restore(&ctx, RecoveryMode::CustomImage(path), fill(tr("USB image ({file})"), &[("file", &file)]), Page::Usb);
        })
    };
    {
        let pr = proceed.clone();
        go.connect_clicked(move |_| pr());
        lb.connect_row_activated(move |_, _| proceed());
    }
    {
        let ctx = ctx.clone();
        back.connect_clicked(move |_| ctx.show(Page::Utilities));
    }
    p.root.upcast()
}
