//! The window: wallpaper, menu bar, and a card that shows one page at a time.
mod ctx;
mod flows;
mod icons;
mod ionicons_data;
mod menubar;
mod pages;
mod selftest;
mod style;
mod task;
mod widgets;

use crate::backend::demo::is_demo_mode;
use crate::i18n::tr;
use ctx::{Ctx, Page};
use gtk4::prelude::*;
use gtk4::{Align, Application, Box as GtkBox, CssProvider, Label, Orientation, Overlay, Picture, Stack, StackTransitionType};
use libadwaita::prelude::*;
use libadwaita::ApplicationWindow;

const WALLPAPERS: [&str; 3] = [
    "/usr/share/backgrounds/pulsar-os-tahoe-blurred.png",
    "/usr/share/backgrounds/pulsar-os-tahoe.png",
    "/usr/share/pulsaros-recovery/wallpaper.png",
];

pub(crate) fn build_ui(app: &Application) {
    let title = if is_demo_mode() { tr("Pulsar OS Recovery (demo, nothing is changed)") } else { tr("Pulsar OS Recovery") };
    let window = ApplicationWindow::builder().application(app).title(&title).default_width(1024).default_height(720).build();
    window.maximize();

    libadwaita::StyleManager::default().set_color_scheme(libadwaita::ColorScheme::ForceLight);
    let provider = CssProvider::new();
    provider.load_from_string(style::CSS);
    if let Some(display) = gtk4::gdk::Display::default() {
        gtk4::style_context_add_provider_for_display(&display, &provider, gtk4::STYLE_PROVIDER_PRIORITY_USER + 500);
    }

    let stack = Stack::new();
    stack.set_transition_type(StackTransitionType::Crossfade);
    stack.set_transition_duration(200);
    let notice = Label::new(None);
    notice.add_css_class("menu-item");
    notice.set_visible(false);
    let ctx = Ctx::new(window.clone(), stack.clone(), notice.clone());

    let pages: [(Page, gtk4::Widget); 16] = [
        (Page::Utilities, pages::utilities::build(&ctx)),
        (Page::Snapshots, pages::snapshots::build(&ctx)),
        (Page::Internet, pages::internet::build(&ctx)),
        (Page::Wifi, pages::wifi::build(&ctx)),
        (Page::Usb, pages::usb::build(&ctx)),
        (Page::Browser, pages::browser::build(&ctx)),
        (Page::NoImage, pages::no_image::build(&ctx)),
        (Page::Target, pages::target::build(&ctx)),
        (Page::Unlock, pages::unlock::build(&ctx)),
        (Page::Apps, pages::apps::build(&ctx)),
        (Page::Progress, pages::progress::build_progress(&ctx)),
        (Page::Done, pages::progress::build_done(&ctx)),
        (Page::Failed, pages::progress::build_failed(&ctx)),
        (Page::Rescue, pages::rescue::build(&ctx)),
        (Page::Logs, pages::logs::build(&ctx)),
        (Page::Share, pages::share::build(&ctx)),
    ];
    for (page, widget) in pages {
        stack.add_named(&widget, Some(page.name()));
    }

    let card = GtkBox::new(Orientation::Vertical, 0);
    card.add_css_class("card");
    card.set_size_request(760, 600);
    card.set_halign(Align::Center);
    card.set_valign(Align::Center);
    // The card keeps its size whatever the length of a translation: the clamp caps the pages' natural width.
    let clamp = libadwaita::Clamp::builder().maximum_size(760).tightening_threshold(760).child(&stack).build();
    card.append(&clamp);

    let center = GtkBox::new(Orientation::Vertical, 10);
    center.set_vexpand(true);
    center.set_valign(Align::Center);
    center.append(&card);
    notice.set_halign(Align::Center);
    center.append(&notice);

    let root = GtkBox::new(Orientation::Vertical, 0);
    root.add_css_class("root-container");
    root.append(&menubar::build(&ctx));
    root.append(&center);

    let overlay = Overlay::new();
    if let Some(path) = WALLPAPERS.iter().find(|p| std::path::Path::new(p).exists()) {
        let pic = Picture::for_filename(path);
        pic.set_content_fit(gtk4::ContentFit::Cover);
        pic.set_can_target(false);
        overlay.set_child(Some(&pic));
    }
    overlay.add_overlay(&root);
    window.set_content(Some(&overlay));

    ctx.show(Page::Utilities);
    window.present();
    selftest::maybe_run(&ctx);
}
