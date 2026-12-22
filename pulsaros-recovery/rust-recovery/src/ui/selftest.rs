//! Developer tool: `PULSAR_RECOVERY_SHOTS=<dir>:<page>,<page>…` renders the given pages
//! of the real window to PNG files and quits. Used to check the layout headlessly.
use super::ctx::{Page, Shared};
use gtk4::prelude::*;
use std::rc::Rc;

fn save(ctx: &Shared, path: &str) {
    let win = &ctx.window;
    let paintable = gtk4::WidgetPaintable::new(Some(win));
    let snap = gtk4::Snapshot::new();
    paintable.snapshot(&snap, win.width() as f64, win.height() as f64);
    let (Some(node), Some(native)) = (snap.to_node(), win.native()) else { return };
    if let Some(renderer) = native.renderer() {
        let _ = renderer.render_texture(&node, None).save_to_png(path);
    }
}

pub(crate) fn maybe_run(ctx: &Shared) {
    let Ok(spec) = std::env::var("PULSAR_RECOVERY_SHOTS") else { return };
    let Some((dir, names)) = spec.split_once(':') else { return };
    let pages: Vec<Page> = names.split(',').filter_map(|n| Page::ALL.into_iter().find(|p| p.name() == n)).collect();
    {
        let mut st = ctx.state.borrow_mut();
        st.source = "Test image".into();
        st.error = "Example error message".into();
        st.apps = ["firefox", "nvidia-utils", "libreoffice-fresh", "steam"]
            .iter()
            .enumerate()
            .map(|(i, n)| crate::backend::models::InstalledApp {
                id: n.to_string(),
                name: n.to_string(),
                version: format!("1.{}", i),
                description: String::new(),
                app_type: if i == 1 { crate::backend::models::AppType::Driver } else { crate::backend::models::AppType::Application },
                selected: true,
            })
            .collect();
        st.disk = Some("/dev/test-disk".into());
        st.share_text = "log line one\nlog line two\n".repeat(40);
    }
    let (ctx, dir) = (ctx.clone(), dir.to_string());
    let queue = Rc::new(std::cell::RefCell::new(pages.into_iter().collect::<std::collections::VecDeque<_>>()));
    glib::timeout_add_local(std::time::Duration::from_millis(2500), move || {
        let next = queue.borrow_mut().pop_front();
        match next {
            Some(page) => {
                ctx.show(page);
                let (ctx, dir) = (ctx.clone(), dir.clone());
                glib::timeout_add_local_once(std::time::Duration::from_millis(1800), move || {
                    save(&ctx, &format!("{}/{}.png", dir, page.name()));
                    println!("SHOT {}", page.name());
                });
                glib::ControlFlow::Continue
            }
            None => {
                if let Some(app) = ctx.window.application() {
                    app.quit();
                }
                glib::ControlFlow::Break
            }
        }
    });
}
