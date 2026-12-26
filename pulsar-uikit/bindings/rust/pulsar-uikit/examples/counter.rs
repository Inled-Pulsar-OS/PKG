//! A counter: shared mutable state with `Rc<Cell<_>>`, handlers that update a label. `cargo run --example counter`.
use std::cell::Cell;
use std::rc::Rc;

use pulsar_uikit::*;

pub struct Counter {
    pub window: Window,
    pub label: Label,
    pub plus: Button,
    pub minus: Button,
    pub reset: Button,
}

pub fn build(app: &App) -> Result<Counter> {
    let count = Rc::new(Cell::new(0i64));
    let label = Label::new("0")?.style(TextStyle::LargeTitle).verbatim();
    let plus = Button::new("Add")?.icon(Icon::Plus).prominent();
    let minus = Button::new("Subtract")?.icon(Icon::Minus);
    let reset = Button::new("Reset")?.tooltip("Back to zero").enabled(false);

    // Every handler needs the same things; a closure that refreshes the view keeps them in one place.
    let show = {
        let (count, label, reset) = (count.clone(), label.clone(), reset.clone());
        move || {
            let _ = label.set_text(&count.get().to_string());
            let _ = reset.set_enabled(count.get() != 0);
        }
    };
    let change = |delta: i64| {
        let (count, show) = (count.clone(), show.clone());
        move || {
            count.set(if delta == 0 { 0 } else { count.get() + delta });
            show();
        }
    };
    let plus = plus.on_click(change(1));
    let minus = minus.on_click(change(-1));
    let reset = reset.on_click(change(0));

    let ui = VStack::new()?
        .spacing(16.0)
        .padding(24.0)
        .align(HAlign::Center, VAlign::Center)
        .child(&label)
        .child(HStack::new()?.spacing(8.0).child(&minus).child(&plus))
        .child(&reset);
    let window = app.window("Counter").size(320, 220).content(ui).build()?;
    Ok(Counter { window, label, plus, minus, reset })
}

#[allow(dead_code)]
fn main() -> Result<()> {
    let app = App::new("example-counter", Some("es.example.Counter"))?;
    let _counter = build(&app)?;
    std::process::exit(app.run());
}
