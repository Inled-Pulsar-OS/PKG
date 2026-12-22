//! Internet Recovery: download the official system image, then restore from it.
use crate::backend::demo::is_demo_mode;
use crate::backend::download::{self, TMP_FINAL};
use crate::backend::manifest::{fetch_release_manifest, local_manifest_fallback};
use crate::backend::models::{DownloadMsg, ManifestData, NetConnType, RecoveryMode};
use crate::backend::{detect_system_base, detect_system_bootloader};
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::flows;
use crate::ui::icons::create_icon_widget;
use crate::ui::task;
use crate::ui::widgets::{button, form_row, label, page, progress_bar, Kind};
use gtk4::prelude::*;
use gtk4::{Box as GtkBox, DropDown, Orientation, StringList};
use std::cell::RefCell;
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;

const SYSTEMS: [(&str, &str, &str); 4] = [
    ("Arch Linux (GRUB)", "arch", "grub"),
    ("Arch Linux (rEFInd)", "arch", "refind"),
    ("Debian (GRUB)", "debian", "grub"),
    ("Debian (rEFInd)", "debian", "refind"),
];

/// Mirror names come from the manifest; the automatic one is ours to translate.
fn mirror_labels(m: &ManifestData) -> Vec<String> {
    m.mirrors.iter().map(|x| if x.id == "auto" { tr("Automatic (fastest)") } else { x.name.clone() }).collect()
}

fn strings(items: &[String]) -> StringList {
    StringList::new(&items.iter().map(|s| s.as_str()).collect::<Vec<_>>())
}

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Download from the Internet"), &tr("Download the official system image and reinstall. Only the system (@) is replaced; /home stays."));

    let manifest: Rc<RefCell<ManifestData>> = Rc::new(RefCell::new(local_manifest_fallback()));

    let system = DropDown::new(Some(StringList::new(&SYSTEMS.map(|s| s.0))), gtk4::Expression::NONE);
    let base = (detect_system_base(), detect_system_bootloader());
    system.set_selected(SYSTEMS.iter().position(|s| s.1 == base.0 && s.2 == base.1).unwrap_or(0) as u32);
    let version = DropDown::new(Some(strings(&[manifest.borrow().latest_version()])), gtk4::Expression::NONE);
    let mirror = DropDown::new(Some(strings(&mirror_labels(&manifest.borrow()))), gtk4::Expression::NONE);

    p.body.append(&form_row(&tr("System"), &system));
    let ver_row = form_row(&tr("Version"), &version);
    let reload = gtk4::Button::from_icon_name("view-refresh-symbolic");
    reload.set_tooltip_text(Some(&tr("Reload the list of images")));
    reload.add_css_class("flat");
    ver_row.append(&reload);
    p.body.append(&ver_row);
    p.body.append(&form_row(&tr("Mirror"), &mirror));

    // connection line
    let conn = GtkBox::new(Orientation::Horizontal, 8);
    let conn_icon = create_icon_widget("", "wifi-off", 16);
    let conn_lbl = label(&tr("Checking the connection…"), "warn");
    conn_lbl.set_hexpand(true);
    let wifi_btn = button(&tr("Wi-Fi…"), Kind::Secondary);
    conn.append(&conn_icon);
    conn.append(&conn_lbl);
    conn.append(&wifi_btn);
    p.body.append(&form_row(&tr("Connection"), &conn));

    let bar = progress_bar();
    bar.set_margin_top(10);
    let status = label(&tr("Ready to download (about 3 GB)."), "hint");
    p.body.append(&bar);
    p.body.append(&status);

    let back = button(&tr("Back"), Kind::Secondary);
    let cancel = button(&tr("Cancel download"), Kind::Danger);
    cancel.set_visible(false);
    let go = button(&tr("Download and restore"), Kind::Primary);
    for b in [&back, &cancel, &go] {
        p.footer.append(b);
    }

    // manifest refresh
    let reload_manifest: Rc<dyn Fn()> = {
        let (manifest, version, mirror, status) = (manifest.clone(), version.clone(), mirror.clone(), status.clone());
        Rc::new(move || {
            status.set_text(&tr("Reloading the list of images…"));
            let (manifest, version, mirror, status) = (manifest.clone(), version.clone(), mirror.clone(), status.clone());
            task::run(fetch_release_manifest, move |m| {
                if let Some(m) = m {
                    version.set_model(Some(&strings(&m.available_versions())));
                    version.set_selected(0);
                    mirror.set_model(Some(&strings(&mirror_labels(&m))));
                    *manifest.borrow_mut() = m;
                    status.set_text(&tr("Image list updated."));
                } else {
                    status.set_text(&tr("Could not reload the list; using the built-in one."));
                }
            });
        })
    };
    {
        let r = reload_manifest.clone();
        reload.connect_clicked(move |_| r());
        let r = reload_manifest.clone();
        let done = std::cell::Cell::new(false);
        ctx.on_enter(Page::Internet, move || {
            if !done.replace(true) {
                r();
            }
        });
    }

    // connection state, shared with the menu bar
    {
        let (conn_icon, conn_lbl, go, status) = (conn_icon.clone(), conn_lbl.clone(), go.clone(), status.clone());
        ctx.watch_network(move |st| {
            for c in ["ok", "warn"] {
                conn_lbl.remove_css_class(c);
            }
            if st.is_connected {
                conn_lbl.add_css_class("ok");
                conn_lbl.set_text(&st.conn_name);
                conn_icon.set_from_file(Some(&crate::ui::icons::get_lucide_icon_path(if st.conn_type == NetConnType::Ethernet { "ethernet" } else { "wifi" })));
                go.set_sensitive(true);
            } else {
                conn_lbl.add_css_class("warn");
                conn_lbl.set_text(&tr("Offline"));
                conn_icon.set_from_file(Some(&crate::ui::icons::get_lucide_icon_path("wifi-off")));
                if !is_demo_mode() {
                    go.set_sensitive(false);
                    status.set_text(&tr("No Internet connection. Connect to Wi-Fi or Ethernet first."));
                }
            }
        });
    }
    {
        let c = ctx.clone();
        wifi_btn.connect_clicked(move |_| c.show(Page::Wifi));
        let ctx = ctx.clone();
        back.connect_clicked(move |_| ctx.show(Page::Utilities));
    }

    // download
    let cancel_flag: Rc<RefCell<Option<Arc<AtomicBool>>>> = Rc::new(RefCell::new(None));
    let set_busy = {
        let (go, back, cancel, system, version, mirror) = (go.clone(), back.clone(), cancel.clone(), system.clone(), version.clone(), mirror.clone());
        Rc::new(move |busy: bool| {
            go.set_visible(!busy);
            back.set_visible(!busy);
            cancel.set_visible(busy);
            for d in [&system, &version, &mirror] {
                d.set_sensitive(!busy);
            }
        })
    };
    {
        let (flag, bar, status, set_busy, ctx) = (cancel_flag.clone(), bar.clone(), status.clone(), set_busy.clone(), ctx.clone());
        cancel.connect_clicked(move |_| {
            if let Some(f) = flag.borrow().as_ref() {
                f.store(true, Ordering::SeqCst);
            }
            download::discard();
            bar.set_fraction(0.0);
            status.set_text(&tr("Download cancelled."));
            set_busy(false);
            ctx.show(Page::Utilities);
        });
    }
    {
        let (ctx, manifest, system, version, mirror, bar, status, flag, set_busy) =
            (ctx.clone(), manifest.clone(), system.clone(), version.clone(), mirror.clone(), bar.clone(), status.clone(), cancel_flag.clone(), set_busy.clone());
        go.connect_clicked(move |_| {
            let (_, sel_base, sel_boot) = SYSTEMS.get(system.selected() as usize).copied().unwrap_or(SYSTEMS[0]);
            let m = manifest.borrow().clone();
            let ver = version
                .selected_item()
                .and_then(|i| i.downcast::<gtk4::StringObject>().ok())
                .map(|s| s.string().to_string())
                .unwrap_or_else(|| m.latest_version());
            let mirror_id = m.mirrors.get(mirror.selected() as usize).map(|x| x.id.clone()).unwrap_or_else(|| "auto".into());
            let info = m.image_for(&ver, sel_base, sel_boot);
            let mut url = info.as_ref().map(|t| t.squashfs.clone()).unwrap_or_else(|| {
                format!("https://downloads.sourceforge.net/project/pulsaros-inled/pulsaros-{v}-{b}-{l}-{v}.squashfs", v = ver, b = sel_base, l = sel_boot)
            });
            if mirror_id != "auto" {
                url = format!("{}?use_mirror={}", url, mirror_id);
            }
            let size = info.as_ref().and_then(|t| t.size_bytes).unwrap_or(3_145_728_000);
            let hash = info.as_ref().and_then(|t| t.sha256.clone());

            set_busy(true);
            bar.set_fraction(0.01);
            status.set_text(&tr("Connecting…"));
            let flag_new = Arc::new(AtomicBool::new(false));
            *flag.borrow_mut() = Some(flag_new.clone());

            let (ctx, bar, status, set_busy) = (ctx.clone(), bar.clone(), status.clone(), set_busy.clone());
            task::stream(
                move |tx| download::run(url, size, hash, flag_new, tx),
                move |msg| match msg {
                    DownloadMsg::Progress { downloaded, total, speed_mb_s, fraction, eta_secs } => {
                        bar.set_fraction(fraction);
                        let eta = if eta_secs >= 60 { format!("{} min {} s", eta_secs / 60, eta_secs % 60) } else { format!("{} s", eta_secs) };
                        status.set_text(&fill(
                            tr("{done} of {total} MB · {speed} MB/s · {eta} left"),
                            &[
                                ("done", &format!("{:.0}", downloaded as f64 / 1_048_576.0)),
                                ("total", &format!("{:.0}", total as f64 / 1_048_576.0)),
                                ("speed", &format!("{:.1}", speed_mb_s)),
                                ("eta", &eta),
                            ],
                        ));
                        false
                    }
                    DownloadMsg::Verifying => {
                        bar.set_fraction(0.98);
                        status.set_text(&tr("Verifying the download (SHA-256)…"));
                        false
                    }
                    DownloadMsg::Done => {
                        bar.set_fraction(1.0);
                        status.set_text(&tr("Download complete and verified."));
                        set_busy(false);
                        flows::start_restore(&ctx, RecoveryMode::CustomImage(TMP_FINAL.to_string()), tr("Downloaded image"), Page::Internet);
                        true
                    }
                    DownloadMsg::Cancelled => true,
                    DownloadMsg::Error(e) => {
                        bar.set_fraction(0.0);
                        status.set_text(&fill(tr("Download failed: {error}"), &[("error", &e)]));
                        set_busy(false);
                        true
                    }
                },
            );
        });
    }
    p.root.upcast()
}
