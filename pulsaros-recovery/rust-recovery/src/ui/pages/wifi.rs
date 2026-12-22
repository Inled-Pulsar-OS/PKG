//! Wi-Fi: scan, pick a network, connect (needed before an Internet restore).
use crate::backend::models::WifiNetwork;
use crate::backend::network::{connect_wifi, open_external_network_settings, scan_wifi_networks};
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::task;
use crate::ui::widgets::{button, clear_list, label, list, note_row, page, row, Kind};
use gtk4::prelude::*;
use gtk4::{Align, Box as GtkBox, Orientation, PasswordEntry, SelectionMode};
use std::cell::RefCell;
use std::rc::Rc;

fn is_open(n: &WifiNetwork) -> bool {
    n.security.is_empty() || n.security.to_lowercase().contains("open") || n.security == "--"
}

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Wi-Fi"), &tr("Choose a network to get this computer online."));

    let tools = GtkBox::new(Orientation::Horizontal, 8);
    let scan = button(&tr("Scan again"), Kind::Secondary);
    let advanced = button(&tr("Network settings…"), Kind::Secondary);
    advanced.set_halign(Align::End);
    advanced.set_hexpand(true);
    tools.append(&scan);
    tools.append(&advanced);
    p.body.append(&tools);

    let (sw, lb) = list(SelectionMode::Single);
    p.body.append(&sw);

    // password line, shown once a network is picked
    let join = GtkBox::new(Orientation::Vertical, 6);
    join.set_visible(false);
    let join_title = label("", "row-title");
    let join_row = GtkBox::new(Orientation::Horizontal, 8);
    let pw = PasswordEntry::new();
    pw.set_show_peek_icon(true);
    pw.set_hexpand(true);
    pw.set_placeholder_text(Some(&tr("Password")));
    let connect = button(&tr("Connect"), Kind::Primary);
    join_row.append(&pw);
    join_row.append(&connect);
    let join_status = label("", "hint");
    join.append(&join_title);
    join.append(&join_row);
    join.append(&join_status);
    p.body.append(&join);

    let back = button(&tr("Back"), Kind::Secondary);
    p.footer.append(&back);

    let nets: Rc<RefCell<Vec<WifiNetwork>>> = Rc::new(RefCell::new(Vec::new()));
    let chosen: Rc<RefCell<Option<WifiNetwork>>> = Rc::new(RefCell::new(None));

    let refresh: Rc<dyn Fn()> = {
        let (lb, join, nets, chosen) = (lb.clone(), join.clone(), nets.clone(), chosen.clone());
        Rc::new(move || {
            clear_list(&lb);
            join.set_visible(false);
            *chosen.borrow_mut() = None;
            lb.append(&note_row(&tr("Scanning for networks…")));
            let (lb, nets) = (lb.clone(), nets.clone());
            task::run(scan_wifi_networks, move |found| {
                clear_list(&lb);
                if found.is_empty() {
                    lb.append(&note_row(&tr("No networks found. Scan again or open the network settings.")));
                }
                for (i, n) in found.iter().enumerate() {
                    let icon = gtk4::Image::from_icon_name(match n.signal {
                        75..=100 => "network-wireless-signal-excellent-symbolic",
                        50..=74 => "network-wireless-signal-good-symbolic",
                        25..=49 => "network-wireless-signal-ok-symbolic",
                        _ => "network-wireless-signal-weak-symbolic",
                    });
                    icon.set_pixel_size(20);
                    let security = if is_open(n) { tr("Open") } else { n.security.clone() };
                    let sub = if n.in_use {
                        fill(tr("Connected · {security}"), &[("security", &security)])
                    } else {
                        fill(tr("Signal {signal}% · {security}"), &[("signal", &n.signal.to_string()), ("security", &security)])
                    };
                    lb.append(&row(&i.to_string(), Some(icon), &n.ssid, &sub));
                }
                *nets.borrow_mut() = found;
            });
        })
    };
    {
        let r = refresh.clone();
        ctx.on_enter(Page::Wifi, move || r());
        let r = refresh.clone();
        scan.connect_clicked(move |_| r());
    }
    advanced.connect_clicked(|_| open_external_network_settings());

    {
        let (nets, chosen, join, join_title, pw, join_status) = (nets.clone(), chosen.clone(), join.clone(), join_title.clone(), pw.clone(), join_status.clone());
        lb.connect_row_selected(move |_, r| {
            let net = r.and_then(|r| r.widget_name().parse::<usize>().ok()).and_then(|i| nets.borrow().get(i).cloned());
            join_status.set_text("");
            match net {
                Some(n) if !n.in_use => {
                    let open = is_open(&n);
                    join_title.set_text(&fill(if open { tr("Connect to “{name}”") } else { tr("Password for “{name}”") }, &[("name", &n.ssid)]));
                    pw.set_visible(!open);
                    pw.set_text("");
                    join.set_visible(true);
                    if !open {
                        pw.grab_focus();
                    }
                    *chosen.borrow_mut() = Some(n);
                }
                _ => {
                    join.set_visible(false);
                    *chosen.borrow_mut() = None;
                }
            }
        });
    }

    let go: Rc<dyn Fn()> = {
        let (chosen, pw, connect, status, refresh) = (chosen.clone(), pw.clone(), connect.clone(), join_status.clone(), refresh.clone());
        Rc::new(move || {
            let Some(n) = chosen.borrow().clone() else { return };
            let pass = pw.text().to_string();
            connect.set_sensitive(false);
            status.set_text(&fill(tr("Connecting to “{name}”…"), &[("name", &n.ssid)]));
            let (connect, status, refresh) = (connect.clone(), status.clone(), refresh.clone());
            task::run(
                move || connect_wifi(&n.ssid, if pass.is_empty() { None } else { Some(pass.as_str()) }),
                move |res| {
                    connect.set_sensitive(true);
                    match res {
                        Ok(()) => {
                            status.set_text(&tr("Connected."));
                            glib::timeout_add_local_once(std::time::Duration::from_millis(1200), move || refresh());
                        }
                        Err(e) => status.set_text(&fill(tr("Could not connect: {error}"), &[("error", &e)])),
                    }
                },
            );
        })
    };
    {
        let g = go.clone();
        connect.connect_clicked(move |_| g());
        pw.connect_activate(move |_| go());
    }
    {
        let ctx = ctx.clone();
        back.connect_clicked(move |_| ctx.show(Page::Internet));
    }
    p.root.upcast()
}
