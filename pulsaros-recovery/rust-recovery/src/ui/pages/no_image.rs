//! Shown when the computer has no system image to reinstall from.
use crate::i18n::tr;
use crate::ui::ctx::{Page, Shared};
use crate::ui::widgets::{button, message_page, Kind};
use gtk4::prelude::*;

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = message_page(
        "alert-triangle",
        48,
        &tr("No system image on this computer"),
        &tr("This computer did not keep a copy of the system to reinstall from. Restore from a USB drive that has one, or download it from the Internet (about 3 GB). Your accounts and /home are kept either way."),
    );
    let back = button(&tr("Back"), Kind::Secondary);
    let usb = button(&tr("Use a USB drive"), Kind::Secondary);
    let net = button(&tr("Download from the Internet"), Kind::Primary);
    {
        let c = ctx.clone();
        back.connect_clicked(move |_| c.show(Page::Utilities));
        let c = ctx.clone();
        usb.connect_clicked(move |_| c.show(Page::Usb));
        let c = ctx.clone();
        net.connect_clicked(move |_| c.show(Page::Internet));
    }
    p.footer.append(&back);
    p.footer.append(&usb);
    p.footer.append(&net);
    p.root.upcast()
}
