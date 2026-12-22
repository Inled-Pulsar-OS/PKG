//! Small building blocks shared by every page so they all look the same.
use super::icons::create_icon_widget;
use gtk4::prelude::*;
use gtk4::{Align, Box as GtkBox, Button, Label, ListBox, ListBoxRow, Orientation, ScrolledWindow, SelectionMode};

#[derive(Clone, Copy, PartialEq)]
pub(crate) enum Kind {
    Primary,
    Secondary,
    Danger,
}

pub(crate) fn button(label: &str, kind: Kind) -> Button {
    let b = Button::with_label(label);
    b.add_css_class(match kind {
        Kind::Primary => "suggested-action",
        Kind::Secondary => "secondary-action",
        Kind::Danger => "destructive-action",
    });
    b
}

pub(crate) fn label(text: &str, class: &str) -> Label {
    let l = Label::new(Some(text));
    l.add_css_class(class);
    l.set_halign(Align::Start);
    l.set_xalign(0.0);
    l.set_wrap(true);
    l
}

/// The skeleton of every page: title, subtitle, a growing body and a footer
/// with the actions (secondary on the left, primary on the right).
pub(crate) struct PageBox {
    pub root: GtkBox,
    pub body: GtkBox,
    pub footer: GtkBox,
}

pub(crate) fn page(title: &str, subtitle: &str) -> PageBox {
    let root = GtkBox::new(Orientation::Vertical, 0);
    root.add_css_class("page");

    let t = label(title, "page-title");
    root.append(&t);
    if !subtitle.is_empty() {
        root.append(&label(subtitle, "page-subtitle"));
    }

    let body = GtkBox::new(Orientation::Vertical, 10);
    body.set_vexpand(true);
    body.set_margin_top(14);
    root.append(&body);

    let footer = GtkBox::new(Orientation::Horizontal, 10);
    footer.set_margin_top(14);
    footer.set_halign(Align::End);
    root.append(&footer);

    PageBox { root, body, footer }
}

/// A centered page for single-message states (done, error, nothing found).
pub(crate) fn message_page(icon: &str, size: i32, title: &str, text: &str) -> PageBox {
    let p = page("", "");
    p.root.set_valign(Align::Center);
    p.body.set_vexpand(false);
    p.body.set_valign(Align::Center);
    p.body.set_halign(Align::Center);
    p.body.set_margin_top(0);
    let ic = create_icon_widget("", icon, size);
    p.body.append(&ic);
    let t = label(title, "page-title");
    t.set_halign(Align::Center);
    t.set_justify(gtk4::Justification::Center);
    p.body.append(&t);
    let s = label(text, "page-subtitle");
    s.set_halign(Align::Center);
    s.set_justify(gtk4::Justification::Center);
    s.set_max_width_chars(60);
    s.set_width_chars(40);
    p.body.append(&s);
    p.footer.set_halign(Align::Center);
    p
}

pub(crate) fn clear_list(l: &ListBox) {
    while let Some(c) = l.first_child() {
        l.remove(&c);
    }
}

/// A scrolled, rounded list that fills the page body.
pub(crate) fn list(selection: SelectionMode) -> (ScrolledWindow, ListBox) {
    let lb = ListBox::new();
    lb.set_selection_mode(selection);
    lb.add_css_class("group");
    let sw = ScrolledWindow::builder()
        .hscrollbar_policy(gtk4::PolicyType::Never)
        .vexpand(true)
        .child(&lb)
        .build();
    (sw, lb)
}

/// A list row: optional icon, title and a secondary line. `id` is kept as the widget name.
pub(crate) fn row(id: &str, icon: Option<gtk4::Image>, title: &str, subtitle: &str) -> ListBoxRow {
    let r = ListBoxRow::new();
    r.set_widget_name(id);
    let h = GtkBox::new(Orientation::Horizontal, 12);
    h.add_css_class("row-box");
    if let Some(i) = icon {
        i.set_valign(Align::Center);
        h.append(&i);
    }
    let v = GtkBox::new(Orientation::Vertical, 1);
    v.set_valign(Align::Center);
    v.set_hexpand(true);
    v.append(&label(title, "row-title"));
    if !subtitle.is_empty() {
        v.append(&label(subtitle, "row-sub"));
    }
    h.append(&v);
    r.set_child(Some(&h));
    r
}

/// A single full-width line of muted text, used for empty and loading states.
pub(crate) fn note_row(text: &str) -> ListBoxRow {
    let r = ListBoxRow::new();
    r.set_selectable(false);
    r.set_activatable(false);
    let l = label(text, "row-sub");
    l.set_margin_top(18);
    l.set_margin_bottom(18);
    l.set_margin_start(14);
    l.set_margin_end(14);
    r.set_child(Some(&l));
    r
}

pub(crate) fn progress_bar() -> gtk4::ProgressBar {
    let p = gtk4::ProgressBar::new();
    p.add_css_class("progress-bar-thin");
    p
}

/// Label + control on one line, used for the small forms.
pub(crate) fn form_row(title: &str, control: &impl IsA<gtk4::Widget>) -> GtkBox {
    let h = GtkBox::new(Orientation::Horizontal, 12);
    let l = label(title, "row-title");
    l.set_width_chars(16);
    l.set_valign(Align::Center);
    h.append(&l);
    control.set_hexpand(true);
    h.append(control);
    h
}
