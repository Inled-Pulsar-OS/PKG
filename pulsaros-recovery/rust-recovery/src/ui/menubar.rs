//! The macOS-style bar at the top: power menu, battery, network, keyboard, clock.
use super::ctx::Shared;
use super::icons::{create_icon_widget, get_topbar_icon_path};
use super::task;
use super::widgets::{button, Kind};
use crate::backend::host::{get_battery_info, set_keyboard_layout};
use crate::backend::models::{NetConnType, NetworkStatus};
use crate::backend::network::get_network_status;
use crate::i18n::{fill, tr};
use gtk4::prelude::*;
use gtk4::{Align, Box as GtkBox, Button, Label, MenuButton, Orientation, Popover};
use std::cell::RefCell;
use std::process::Command;
use std::rc::Rc;

pub(crate) fn build(ctx: &Shared) -> GtkBox {
    let bar = GtkBox::new(Orientation::Horizontal, 10);
    bar.add_css_class("menu-bar");

    bar.append(&power_menu());

    let spacer = GtkBox::new(Orientation::Horizontal, 0);
    spacer.set_hexpand(true);
    bar.append(&spacer);

    let right = GtkBox::new(Orientation::Horizontal, 10);
    right.set_valign(Align::Center);
    right.append(&battery());
    right.append(&network_menu(ctx));
    let kb_code = Rc::new(RefCell::new("es".to_string()));
    right.append(&keyboard_menu(kb_code.clone()));
    right.append(&clock(kb_code));
    bar.append(&right);

    start_network_polling(ctx);
    bar
}

fn menu_button() -> MenuButton {
    let b = MenuButton::new();
    b.add_css_class("menu-btn");
    b
}

fn popover_box(spacing: i32) -> (Popover, GtkBox) {
    let pop = Popover::new();
    pop.set_has_arrow(false);
    let b = GtkBox::new(Orientation::Vertical, spacing);
    b.set_margin_top(6);
    b.set_margin_bottom(6);
    b.set_margin_start(6);
    b.set_margin_end(6);
    pop.set_child(Some(&b));
    (pop, b)
}

fn power_menu() -> MenuButton {
    let btn = menu_button();
    let h = GtkBox::new(Orientation::Horizontal, 6);
    h.append(&create_icon_widget("", "pulsar-white-sf", 15));
    let t = Label::new(Some("Pulsar OS"));
    t.add_css_class("menu-title");
    h.append(&t);
    btn.set_child(Some(&h));

    let (pop, b) = popover_box(4);
    for (label, action) in [
        (tr("Restart…"), "reboot"),
        (tr("Shut Down…"), "poweroff"),
    ] {
        let item = Button::with_label(&label);
        item.add_css_class("flat");
        let pop = pop.clone();
        item.connect_clicked(move |_| {
            pop.popdown();
            let cmd = format!(
                "sync && (sudo -n systemctl --no-wall -i -f {a} || sudo -n {a} -f || systemctl --no-wall -i -f {a} || {a} -f)",
                a = action
            );
            let _ = Command::new("sh").arg("-c").arg(cmd).spawn();
        });
        b.append(&item);
    }
    btn.set_popover(Some(&pop));
    btn
}

fn battery() -> GtkBox {
    let b = GtkBox::new(Orientation::Horizontal, 4);
    let icon = create_icon_widget("", "battery-100", 16);
    let lbl = Label::new(None);
    lbl.add_css_class("menu-item");
    b.append(&icon);
    b.append(&lbl);

    let refresh = {
        let b = b.clone();
        move || match get_battery_info() {
            Some((cap, charging)) => {
                b.set_visible(true);
                lbl.set_text(&format!("{}%", cap));
                let name = if charging {
                    "battery-charging"
                } else if cap > 60 {
                    "battery-100"
                } else if cap > 25 {
                    "battery-50"
                } else {
                    "battery-25"
                };
                icon.set_from_file(Some(&get_topbar_icon_path(name)));
            }
            None => b.set_visible(false),
        }
    };
    refresh();
    glib::timeout_add_seconds_local(10, move || {
        refresh();
        glib::ControlFlow::Continue
    });
    b
}

fn clock(kb_code: Rc<RefCell<String>>) -> Label {
    let l = Label::new(None);
    l.add_css_class("menu-clock");
    let update = {
        let l = l.clone();
        move || {
            let now = glib::DateTime::now_local().unwrap_or_else(|_| glib::DateTime::from_unix_local(0).unwrap());
            let us = matches!(kb_code.borrow().as_str(), "us" | "gb");
            let fmt = if us { "%a %b %e  %l:%M %p" } else { "%a %e %b  %H:%M" };
            l.set_text(&now.format(fmt).map(|s| s.to_string()).unwrap_or_default());
        }
    };
    update();
    glib::timeout_add_seconds_local(1, move || {
        update();
        glib::ControlFlow::Continue
    });
    l
}

fn keyboard_menu(code: Rc<RefCell<String>>) -> MenuButton {
    let btn = menu_button();
    let h = GtkBox::new(Orientation::Horizontal, 4);
    h.append(&create_icon_widget("", "keyboard", 14));
    let lbl = Label::new(Some("ES"));
    lbl.add_css_class("menu-item");
    h.append(&lbl);
    btn.set_child(Some(&h));

    let (pop, b) = popover_box(2);
    let layouts = [
        ("es", tr("Spanish (ES)")),
        ("us", tr("English (US)")),
        ("latam", tr("Spanish (LatAm)")),
        ("gb", tr("English (UK)")),
        ("fr", tr("French (FR)")),
        ("de", tr("German (DE)")),
        ("it", tr("Italian (IT)")),
        ("pt", tr("Portuguese (PT)")),
    ];
    for (c, name) in layouts {
        let item = Button::with_label(&name);
        item.add_css_class("flat");
        let (lbl, code, pop) = (lbl.clone(), code.clone(), pop.clone());
        item.connect_clicked(move |_| {
            lbl.set_text(&c.to_uppercase());
            *code.borrow_mut() = c.to_string();
            let _ = set_keyboard_layout(c);
            pop.popdown();
        });
        b.append(&item);
    }
    btn.set_popover(Some(&pop));
    btn
}

// ── Network ─────────────────────────────────────────────────────────────────

struct WifiEntry {
    ssid: String,
    secured: bool,
    in_use: bool,
}

struct NetSnapshot {
    wifi_on: bool,
    entries: Vec<WifiEntry>,
}

fn read_wifi() -> NetSnapshot {
    let wifi_on = Command::new("nmcli")
        .args(["radio", "wifi"])
        .output()
        .map(|o| String::from_utf8_lossy(&o.stdout).trim() == "enabled")
        .unwrap_or(false);
    let mut entries = Vec::new();
    if let Ok(out) = Command::new("nmcli").args(["-t", "-f", "IN-USE,SSID,SIGNAL,SECURITY", "dev", "wifi", "list"]).output() {
        let mut seen = std::collections::HashSet::new();
        for line in String::from_utf8_lossy(&out.stdout).lines() {
            let p: Vec<&str> = line.split(':').collect();
            if p.len() < 4 {
                continue;
            }
            let ssid = p[1].trim().to_string();
            if ssid.is_empty() || !seen.insert(ssid.clone()) {
                continue;
            }
            let sec = p[3].trim();
            entries.push(WifiEntry { ssid, secured: !sec.is_empty() && sec != "--", in_use: p[0].trim() == "*" });
        }
    }
    NetSnapshot { wifi_on, entries }
}

fn network_menu(ctx: &Shared) -> MenuButton {
    let btn = menu_button();
    btn.set_tooltip_text(Some(&tr("Network and Wi-Fi")));
    let icon = create_icon_widget("", "wifi-off", 16);
    btn.set_child(Some(&icon));

    let (pop, b) = popover_box(8);
    b.set_size_request(280, -1);

    let eth = Label::new(None);
    eth.set_halign(Align::Start);
    eth.set_visible(false);
    b.append(&eth);

    let head = GtkBox::new(Orientation::Horizontal, 8);
    let hl = Label::new(Some("Wi-Fi"));
    hl.set_hexpand(true);
    hl.set_halign(Align::Start);
    let switch = gtk4::Switch::new();
    head.append(&hl);
    head.append(&switch);
    b.append(&head);

    let list = gtk4::ListBox::new();
    list.set_selection_mode(gtk4::SelectionMode::None);
    let sw = gtk4::ScrolledWindow::builder()
        .hscrollbar_policy(gtk4::PolicyType::Never)
        .max_content_height(220)
        .propagate_natural_height(true)
        .child(&list)
        .build();
    b.append(&sw);

    let hidden = Button::with_label(&tr("Connect to Hidden Network…"));
    hidden.add_css_class("flat");
    b.append(&hidden);
    btn.set_popover(Some(&pop));

    // top-bar icon follows the shared network state
    {
        let icon = icon.clone();
        ctx.watch_network(move |st: &NetworkStatus| {
            if st.is_connected && st.conn_type == NetConnType::Ethernet {
                icon.set_icon_name(Some("network-wired-symbolic"));
            } else if st.is_connected {
                icon.set_from_file(Some(&get_topbar_icon_path("wifi")));
            } else {
                icon.set_from_file(Some(&get_topbar_icon_path("wifi-off")));
            }
        });
    }

    let syncing = Rc::new(RefCell::new(false));
    {
        let syncing = syncing.clone();
        switch.connect_state_set(move |_, on| {
            if !*syncing.borrow() {
                let _ = Command::new("nmcli").args(["radio", "wifi", if on { "on" } else { "off" }]).spawn();
            }
            glib::Propagation::Proceed
        });
    }

    let ask = {
        let (window, pop) = (ctx.window.clone(), pop.clone());
        Rc::new(move |ssid: String, hidden: bool| {
            pop.popdown();
            join_dialog(&window, ssid, hidden);
        })
    };
    {
        let ask = ask.clone();
        hidden.connect_clicked(move |_| ask(String::new(), true));
    }

    let ctx2 = ctx.clone();
    let (list2, eth2, switch2, syncing2, pop2) = (list.clone(), eth.clone(), switch.clone(), syncing.clone(), pop.clone());
    pop.connect_show(move |_| {
        let (list, eth, switch, syncing, pop, ask) = (list2.clone(), eth2.clone(), switch2.clone(), syncing2.clone(), pop2.clone(), ask.clone());
        let net = ctx2.net.borrow().clone();
        task::run(read_wifi, move |snap| {
            super::widgets::clear_list(&list);
            if net.is_connected && net.conn_type == NetConnType::Ethernet {
                eth.set_text(&fill(tr("Ethernet — {name}"), &[("name", &net.conn_name)]));
                eth.set_visible(true);
            } else {
                eth.set_visible(false);
            }
            *syncing.borrow_mut() = true;
            switch.set_active(snap.wifi_on);
            *syncing.borrow_mut() = false;
            for e in snap.entries {
                let row = Button::new();
                row.add_css_class("flat");
                let h = GtkBox::new(Orientation::Horizontal, 8);
                h.append(&gtk4::Image::from_icon_name("network-wireless-signal-excellent-symbolic"));
                let l = Label::new(Some(&e.ssid));
                l.set_hexpand(true);
                l.set_halign(Align::Start);
                h.append(&l);
                if e.secured {
                    h.append(&gtk4::Image::from_icon_name("network-wireless-encrypted-symbolic"));
                }
                if e.in_use {
                    h.append(&gtk4::Image::from_icon_name("object-select-symbolic"));
                }
                row.set_child(Some(&h));
                let (pop, ask) = (pop.clone(), ask.clone());
                row.connect_clicked(move |_| {
                    if e.in_use {
                        pop.popdown();
                    } else if !e.secured {
                        pop.popdown();
                        let s = e.ssid.clone();
                        std::thread::spawn(move || {
                            let _ = Command::new("nmcli").args(["dev", "wifi", "connect", &s]).output();
                        });
                    } else if Command::new("nmcli").args(["con", "up", &e.ssid]).output().map(|o| o.status.success()).unwrap_or(false) {
                        pop.popdown();
                    } else {
                        ask(e.ssid.clone(), false);
                    }
                });
                list.append(&row);
            }
        });
    });
    btn
}

/// Small modal asking for the password (and the name, for hidden networks).
fn join_dialog(parent: &libadwaita::ApplicationWindow, ssid: String, hidden: bool) {
    let title = if hidden { tr("Connect to Hidden Network") } else { fill(tr("Join “{name}”"), &[("name", &ssid)]) };
    let dlg = gtk4::Window::builder().transient_for(parent).modal(true).title(&title).default_width(340).build();
    let v = GtkBox::new(Orientation::Vertical, 10);
    v.set_margin_top(16);
    v.set_margin_bottom(16);
    v.set_margin_start(18);
    v.set_margin_end(18);

    let ssid_entry = gtk4::Entry::new();
    ssid_entry.set_text(&ssid);
    if hidden {
        v.append(&Label::builder().label(tr("Network name")).halign(Align::Start).build());
        v.append(&ssid_entry);
    }
    let pw = gtk4::PasswordEntry::new();
    pw.set_show_peek_icon(true);
    v.append(&Label::builder().label(tr("Password")).halign(Align::Start).build());
    v.append(&pw);

    let row = GtkBox::new(Orientation::Horizontal, 8);
    row.set_halign(Align::End);
    let cancel = button(&tr("Cancel"), Kind::Secondary);
    let join = button(&tr("Connect"), Kind::Primary);
    row.append(&cancel);
    row.append(&join);
    v.append(&row);
    dlg.set_child(Some(&v));

    let d = dlg.clone();
    cancel.connect_clicked(move |_| d.close());
    let go = {
        let dlg = dlg.clone();
        Rc::new(move || {
            let s = ssid_entry.text().trim().to_string();
            let p = pw.text().to_string();
            dlg.close();
            if s.is_empty() {
                return;
            }
            std::thread::spawn(move || {
                let mut c = Command::new("nmcli");
                c.args(["dev", "wifi", "connect", &s]);
                if !p.is_empty() {
                    c.args(["password", &p]);
                }
                if hidden {
                    c.args(["hidden", "yes"]);
                }
                let _ = c.output();
            });
        })
    };
    let g = go.clone();
    join.connect_clicked(move |_| g());
    dlg.present();
}

/// One poll every 3 s, off the main thread; everything that shows the network state listens to it.
fn start_network_polling(ctx: &Shared) {
    fn poll(ctx: Shared) {
        let c = ctx.clone();
        task::run(get_network_status, move |st| c.publish_network(st));
    }
    poll(ctx.clone());
    let ctx = ctx.clone();
    glib::timeout_add_seconds_local(3, move || {
        poll(ctx.clone());
        glib::ControlFlow::Continue
    });
}
