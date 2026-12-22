//! Share the logs: an animated (fountain-code) QR to scan from another device, or FlyDrop on the local network.
use crate::backend::qr_fountain::FountainEncoder;
use crate::backend::send_logs_via_flydrop;
use crate::i18n::{fill, tr};
use crate::ui::ctx::{Page, Shared};
use crate::ui::widgets::{button, label, page, Kind};
use gtk4::prelude::*;
use gtk4::{Align, Box as GtkBox, DrawingArea, Orientation};
use qrcode::QrCode;
use std::cell::RefCell;
use std::rc::Rc;

struct Stream {
    encoder: FountainEncoder,
    qr: Option<QrCode>,
    frames: usize,
    interval_ms: u64,
    generation: u32,
}

fn fps(ms: u64) -> u32 {
    (1000 / ms.max(1)) as u32
}

pub(crate) fn build(ctx: &Shared) -> gtk4::Widget {
    let p = page(&tr("Share the logs"), &tr("Open qrs.inled.es on another device and point its camera at this code."));

    let frame = GtkBox::new(Orientation::Vertical, 0);
    frame.add_css_class("qr-box");
    frame.set_halign(Align::Center);
    let canvas = DrawingArea::new();
    canvas.set_content_width(280);
    canvas.set_content_height(280);
    frame.append(&canvas);
    p.body.append(&frame);

    let info = label("", "hint");
    info.set_halign(Align::Center);
    p.body.append(&info);

    let speeds = GtkBox::new(Orientation::Horizontal, 8);
    speeds.set_halign(Align::Center);
    let slow = gtk4::Button::with_label(&fill(tr("Slow ({n} fps)"), &[("n", "4")]));
    let normal = gtk4::Button::with_label(&fill(tr("Normal ({n} fps)"), &[("n", "8")]));
    let fast = gtk4::Button::with_label(&fill(tr("Fast ({n} fps)"), &[("n", "12")]));
    for b in [&slow, &normal, &fast] {
        b.add_css_class("pill");
        speeds.append(b);
    }
    p.body.append(&speeds);

    let fly = button(&tr("Send with FlyDrop"), Kind::Secondary);
    let fly_status = label("", "ok");
    fly_status.set_halign(Align::Center);
    let back = button(&tr("Back"), Kind::Secondary);
    p.footer.append(&fly);
    p.footer.append(&back);
    p.body.append(&fly_status);

    let stream: Rc<RefCell<Option<Stream>>> = Rc::new(RefCell::new(None));

    // draw the current frame
    {
        let stream = stream.clone();
        canvas.set_draw_func(move |_, cr, w, h| {
            cr.set_source_rgb(0.094, 0.094, 0.106);
            let _ = cr.paint();
            let s = stream.borrow();
            let Some(qr) = s.as_ref().and_then(|s| s.qr.as_ref()) else { return };
            let modules = qr.width() as i32;
            let size = w.min(h);
            let px = ((size - 24) / modules).max(1);
            let side = px * modules;
            let (ox, oy) = ((w - side) as f64 / 2.0, (h - side) as f64 / 2.0);
            cr.set_source_rgb(1.0, 1.0, 1.0);
            cr.rectangle(ox - 10.0, oy - 10.0, side as f64 + 20.0, side as f64 + 20.0);
            let _ = cr.fill();
            cr.set_source_rgb(0.0, 0.0, 0.0);
            for y in 0..qr.width() {
                for x in 0..qr.width() {
                    if qr[(x, y)] == qrcode::Color::Dark {
                        cr.rectangle(ox + (x as i32 * px) as f64, oy + (y as i32 * px) as f64, px as f64, px as f64);
                    }
                }
            }
            let _ = cr.fill();
        });
    }

    // (re)start the stream with a given speed; the generation number retires the previous timer
    let restart: Rc<dyn Fn(&str, u64)> = {
        let (ctx, stream, canvas, info, speeds_w) = (ctx.clone(), stream.clone(), canvas.clone(), info.clone(), [slow.clone(), normal.clone(), fast.clone()]);
        Rc::new(move |speed: &str, ms: u64| {
            let text = ctx.state.borrow().share_text.clone();
            let generation = stream.borrow().as_ref().map(|s| s.generation + 1).unwrap_or(0);
            let mut enc = FountainEncoder::new(text.as_bytes(), "pulsaros-recovery.log", speed);
            let qr = enc.next_qr().ok();
            *stream.borrow_mut() = Some(Stream { encoder: enc, qr, frames: 1, interval_ms: ms, generation });
            for b in &speeds_w {
                b.remove_css_class("active");
            }
            speeds_w[match ms { 250 => 0, 83 => 2, _ => 1 }].add_css_class("active");
            canvas.queue_draw();

            let (ctx, stream, canvas, info) = (ctx.clone(), stream.clone(), canvas.clone(), info.clone());
            glib::timeout_add_local(std::time::Duration::from_millis(ms), move || {
                let on_page = ctx.current().as_deref() == Some(Page::Share.name());
                let mut s = stream.borrow_mut();
                let Some(s) = s.as_mut() else { return glib::ControlFlow::Break };
                if s.generation != generation || !on_page {
                    return glib::ControlFlow::Break;
                }
                if let Ok(qr) = s.encoder.next_qr() {
                    s.qr = Some(qr);
                    s.frames += 1;
                    info.set_text(&fill(
                        tr("Frame {frame} · {blocks} blocks · {fps} fps"),
                        &[("frame", &s.frames.to_string()), ("blocks", &s.encoder.k.to_string()), ("fps", &fps(s.interval_ms).to_string())],
                    ));
                    canvas.queue_draw();
                }
                glib::ControlFlow::Continue
            });
        })
    };
    {
        let r = restart.clone();
        ctx.on_enter(Page::Share, move || r("medium", 125));
        let r = restart.clone();
        slow.connect_clicked(move |_| r("low", 250));
        let r = restart.clone();
        normal.connect_clicked(move |_| r("medium", 125));
        let r = restart.clone();
        fast.connect_clicked(move |_| r("fast", 83));
    }
    {
        let ctx = ctx.clone();
        back.connect_clicked(move |_| {
            let to = ctx.state.borrow().share_back;
            ctx.show(to);
        });
    }
    {
        let (ctx, status) = (ctx.clone(), fly_status.clone());
        fly.connect_clicked(move |_| {
            let text = ctx.state.borrow().share_text.clone();
            match send_logs_via_flydrop(&text) {
                Ok(_) => {
                    status.remove_css_class("err");
                    status.add_css_class("ok");
                    status.set_text(&tr("FlyDrop is opening so you can pick a device."));
                }
                Err(e) => {
                    status.remove_css_class("ok");
                    status.add_css_class("err");
                    status.set_text(&e);
                }
            }
        });
    }
    p.root.upcast()
}
