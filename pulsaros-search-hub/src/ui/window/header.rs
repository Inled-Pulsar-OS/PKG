//! Builders for the fixed widgets of the main window: search header, bar buttons,
//! category tabs and the toast pill. Each returns the widgets; wiring stays in `new`.
use crate::i18n::tr;
use super::*;

/// The header row: mode glyph, search entry, argument box and the `...` disc.
pub(super) struct SearchHeader {
    pub(super) container: gtk4::Box,
    pub(super) mode_icon: gtk4::Image,
    pub(super) entry: gtk4::Entry,
    pub(super) view_toggle: gtk4::Button,
    pub(super) more_button: gtk4::Button,
}

impl SearchHeader {
    pub(super) fn build(x: &Extras) -> SearchHeader {
        let search_container = gtk4::Box::new(gtk4::Orientation::Horizontal, 12);
        search_container.add_css_class("search-header");

        let mode_icon = gtk4::Image::new();
        mode_icon.set_pixel_size(28);
        mode_icon.add_css_class("search-icon");
        set_mode_icon(&mode_icon, "spotlight");

        let search_entry = gtk4::Entry::builder()
            .placeholder_text(Category::All.label())
            .hexpand(true)
            .has_frame(false)
            .valign(gtk4::Align::Center)
            .build();
        search_entry.add_css_class("search-input");

        let view_toggle = gtk4::Button::from_icon_name("view-grid-symbolic");
        view_toggle.add_css_class("disc-button");
        view_toggle.set_valign(gtk4::Align::Center);
        view_toggle.set_focusable(false);
        view_toggle.set_tooltip_text(Some(&tr("Toggle Grid / List View")));
        view_toggle.set_visible(false);

        let more_button = gtk4::Button::new();
        let more_img = gtk4::Image::new();
        more_img.set_pixel_size(22);
        set_mode_icon(&more_img, "more");
        more_button.set_child(Some(&more_img));
        more_button.add_css_class("disc-button");
        more_button.set_valign(gtk4::Align::Center);
        more_button.set_focusable(false);
        more_button.set_tooltip_text(Some(&tr("Actions (Ctrl+K)")));

        search_container.append(&mode_icon);
        search_container.append(&search_entry);
        search_container.append(&x.arg_box);
        search_container.append(&view_toggle);
        search_container.append(&more_button);
        SearchHeader { container: search_container, mode_icon, entry: search_entry, view_toggle, more_button }
    }
}

const BUTTON_SIZE: f64 = MODE_BTN;
/// A button leaves the pill this small and grows as it travels.
const BUTTON_START: f64 = 28.0;
const EMERGE_MS: f64 = 380.0;
const STAGGER_MS: f64 = 45.0;
/// Space between the pill and the first button. It opens with that button, so the pill
/// shrinks smoothly; a margin would open all at once.
const PILL_GAP: f64 = 2.0 * MODE_GAP;
pub(super) const REVEAL_MS: f64 = EMERGE_MS + STAGGER_MS * (BAR_BUTTONS.len() - 1) as f64;

/// Where button `index` is `ms` into the reveal, as (x, diameter, opacity); `None` before
/// its turn. They all start in the first slot and spring out to their own.
fn emerge(ms: f64, index: usize) -> Option<(f64, f64, f64)> {
    let t = ((ms - STAGGER_MS * index as f64) / EMERGE_MS).min(1.0);
    if t <= 0.0 {
        return None;
    }
    // Ease out with a slight overshoot.
    let u = t - 1.0;
    let spring = 1.0 + 2.2 * u * u * u + 1.2 * u * u;
    let size = (BUTTON_START + (BUTTON_SIZE - BUTTON_START) * spring).min(BUTTON_SIZE).round();
    let centre = BUTTON_SIZE / 2.0 + (BUTTON_SIZE + MODE_GAP) * index as f64 * spring;
    let lead = PILL_GAP * (ms / EMERGE_MS).min(1.0);
    Some((lead + centre - size / 2.0, size, (t * 2.5).min(1.0)))
}

/// Draw the buttons as they are `ms` into the reveal, at the window's `zoom`.
pub(super) fn place_mode_buttons(buttons: &gtk4::Fixed, ms: f64, zoom: f64) {
    buttons.set_size_request(-1, (BUTTON_SIZE * zoom).round() as i32);
    let mut child = buttons.first_child();
    let mut index = 0;
    while let Some(widget) = child {
        let at = emerge(ms, index);
        widget.set_visible(at.is_some());
        if let Some((x, size, opacity)) = at {
            let side = (size * zoom).round() as i32;
            widget.set_size_request(side, side);
            widget.set_opacity(opacity);
            buttons.move_(&widget, x * zoom, (BUTTON_SIZE - size) * zoom / 2.0);
        }
        child = widget.next_sibling();
        index += 1;
    }
}

/// The four round mode buttons and the revealer that shows them beside the pill.
pub(super) fn build_mode_buttons() -> (gtk4::Fixed, gtk4::Revealer) {
    let mode_buttons = gtk4::Fixed::new();
    // No width request: the buttons' positions set it, so the pill gives way as they leave.
    mode_buttons.add_css_class("mode-buttons");
    let buttons_revealer = gtk4::Revealer::builder()
        // `place_mode_buttons` animates; the revealer only shows and hides.
        .transition_type(gtk4::RevealerTransitionType::None)
        .reveal_child(false)
        .child(&mode_buttons)
        .build();
    for (n, tip) in BAR_BUTTONS {
        let img = gtk4::Image::new();
        img.set_pixel_size(26);
        let glyph = shortcuts::mode_id(n).and_then(Category::from_id).map_or("spotlight", Category::glyph);
        set_mode_icon(&img, glyph);
        let b = gtk4::Button::new();
        b.set_child(Some(&img));
        b.add_css_class("mode-button");
        b.set_focusable(false);
        b.set_valign(gtk4::Align::Center);
        b.set_tooltip_text(Some(&tr(tip)));
        mode_buttons.put(&b, 0.0, 0.0);
    }
    (mode_buttons, buttons_revealer)
}

/// The category tabs inside a horizontal scroller, and each tab's toggle button.
pub(super) fn build_category_bar() -> (gtk4::ScrolledWindow, HashMap<Category, gtk4::ToggleButton>) {
    let category_bar = gtk4::Box::new(gtk4::Orientation::Horizontal, 5);
    category_bar.add_css_class("category-bar");
    let mut cat_buttons = HashMap::new();

    for cat in Category::ALL {
        let btn = gtk4::ToggleButton::builder()
            .label(cat.label())
            .active(cat == Category::All)
            .focusable(false)
            .build();
        btn.add_css_class("category-btn");
        category_bar.append(&btn);
        cat_buttons.insert(cat, btn);
    }

    let category_scroll = gtk4::ScrolledWindow::builder()
        .hscrollbar_policy(gtk4::PolicyType::External)
        .vscrollbar_policy(gtk4::PolicyType::Never)
        .propagate_natural_width(false)
        .propagate_natural_height(false)
        .hexpand(true)
        .build();
    category_scroll.add_css_class("category-scroll");
    category_scroll.set_child(Some(&category_bar));
    (category_scroll, cat_buttons)
}

/// The floating toast pill: status label plus the Undo button.
pub(super) fn build_toast() -> (gtk4::Box, gtk4::Label, gtk4::Button) {
    let toast_pill = gtk4::Box::new(gtk4::Orientation::Horizontal, 8);
    toast_pill.add_css_class("toast-pill");
    toast_pill.set_halign(gtk4::Align::Center);
    toast_pill.set_valign(gtk4::Align::End);
    toast_pill.set_margin_bottom(18);
    toast_pill.set_visible(false);
    let footer_status = gtk4::Label::builder().xalign(0.0).build();
    footer_status.set_ellipsize(gtk4::pango::EllipsizeMode::End);
    footer_status.set_max_width_chars(48);
    let toast_undo = gtk4::Button::with_label(&tr("Undo"));
    toast_undo.add_css_class("toast-undo");
    toast_undo.set_visible(false);
    toast_undo.set_focusable(false);
    toast_pill.append(&footer_status);
    toast_pill.append(&toast_undo);
    (toast_pill, footer_status, toast_undo)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn buttons_emerge_in_turn_and_settle_in_their_slots() {
        assert!(emerge(0.0, 0).is_none() && emerge(STAGGER_MS, 1).is_none());
        for i in 0..BAR_BUTTONS.len() {
            let slot = PILL_GAP + (BUTTON_SIZE + MODE_GAP) * i as f64;
            assert_eq!(emerge(REVEAL_MS, i), Some((slot, BUTTON_SIZE, 1.0)));
            for ms in 0..=REVEAL_MS as u32 {
                if let Some((x, size, _)) = emerge(ms as f64, i) {
                    // The spring may pass the slot a little, never by a whole gap and a half.
                    assert!(x >= 0.0 && size <= BUTTON_SIZE && x <= slot + 1.5 * MODE_GAP);
                }
            }
        }
    }
}
