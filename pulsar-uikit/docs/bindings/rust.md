# Rust

Two crates in the workspace `bindings/rust`:

| Crate | What |
|---|---|
| `pulsar-uikit-sys` | Raw `unsafe extern "C"` declarations of `uikit_c.h`, no logic. For people writing their own wrapper. |
| `pulsar-uikit` | The safe crate: builders, closures, `Result`, `!Send` handles. Use this one. |

Both are GPL-3.0-or-later. They have **no dependencies** beyond each other and `std`, so they build offline.

## Building against the library

`pulsar-uikit-sys/build.rs` finds `libuikit_c` in this order: `UIKIT_C_LIB_DIR=<dir>` (a build tree or a private
prefix), then `pkg-config --libs uikit-c` (the installed package; honours `PKG_CONFIG_PATH`), then plain `-luikit_c`.
When running against a build tree (not installed) also put that directory in `LD_LIBRARY_PATH`.

```toml
[dependencies]
pulsar-uikit = { path = "bindings/rust/pulsar-uikit" }   # until it is published
```

**The raw bindings are pre-generated, not produced by bindgen at build time.** `bindings.rs` and `icons.rs` in
`pulsar-uikit-sys/src` are written by `tools/gen_c_bindings.py` and `tools/gen_c_icons.py` from `uikit_c.h` and
`icon.hpp`, committed, and `ctest` (`uikit_bindings_in_sync`) fails when they drift. That keeps `libclang` and
`bindgen` out of everybody's build. After changing the header, run `python3 tools/gen_c_bindings.py` and commit the result.

## Hello World

<!-- example: bindings/rust/pulsar-uikit/examples/hello.rs -->
```rust
//! The smallest app: a title and a button. Run with `cargo run --example hello`.
use pulsar_uikit::*;

pub struct Hello {
    pub window: Window,
    pub title: Label,
    pub button: Button,
}

pub fn build(app: &App) -> Result<Hello> {
    let quit = app.handle(); // a weak handle: closures are 'static and cannot borrow `app`
    let title = Label::new("Hello, Pulsar")?.style(TextStyle::Title1);
    let button = Button::new("Quit")?.prominent().on_click(move || {
        let _ = quit.quit(0);
    });
    let ui = VStack::new()?.spacing(12.0).padding(24.0).child(&title).child(&button);
    let window = app.window("Hello").size(360, 200).content(ui).build()?;
    Ok(Hello { window, title, button })
}

#[allow(dead_code)]
fn main() -> Result<()> {
    let app = App::new("example-hello", Some("es.example.Hello"))?;
    let _hello = build(&app)?;
    std::process::exit(app.run());
}
```

## The shape of the API

* **Builders.** `Label::new("x")?.style(TextStyle::Title1).secondary()`. Constructors return `Result` (they fail with
  no `App` or no display); modifiers take `self` and return it; the common ones (`padding`, `width`, `fill`, `jelly`...)
  are in the `WidgetExt` trait, so they chain on every widget.
* **Handles are cheap and `Clone`.** `child(&label)` keeps your handle; `child(label)` gives it away. Cloning a handle (`label.clone()`) is how a
  closure gets to change a widget later.
* **`!Send`.** `App`, `Window`, every widget, `State` and `Menu` contain a `PhantomData<*const ()>`, so the compiler
  rejects moving them to another thread. `post()` is the one function that takes a `Send` closure.
* **Closures are `'static`.** The widget owns the boxed closure and drops it when the callback is replaced or the
  `App` is dropped. Share state with `Rc<Cell<_>>` / `Rc<RefCell<_>>` or with a [`State`](c.md#state). To quit from a
  closure use `app.handle()`, a weak `AppHandle` (`quit`, `after`) that fails with `ErrorKind::NoApp` once the app is gone.
* **Panics do not cross into C.** A panic in a callback is caught at the boundary and printed to stderr; the UI goes on.
* **`Error`** has `kind()` (`ErrorKind::NoDisplay`, `AppExists`, `WrongThread`, ...), `message()` (the library's text)
  and implements `std::error::Error`.

## Counter and State

<!-- example: bindings/rust/pulsar-uikit/examples/counter.rs -->
```rust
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
```

<!-- example: bindings/rust/pulsar-uikit/examples/form.rs -->
```rust
//! A Settings-style form: toggles, a slider, a text field and a picker sharing `State`. `cargo run --example form`.
use pulsar_uikit::*;

pub struct Settings {
    pub window: Window,
    pub wifi: State<bool>,
    pub volume: State<f64>,
    pub name: State<String>,
    pub theme: State<i32>,
    pub toggle: Toggle,
    pub slider: Slider,
    pub field: TextField,
    pub picker: Picker,
    pub summary: Label,
    pub level: ProgressBar,
}

pub fn build(app: &App) -> Result<Settings> {
    let wifi = State::new(true)?;
    let volume = State::new(0.4)?;
    let name = State::new("Pulsar laptop".to_string())?;
    let theme = State::new(0)?;

    theme.observe(|index| {
        let _ = theme::set_appearance([Appearance::System, Appearance::Light, Appearance::Dark][*index as usize % 3]);
    })?;

    let toggle = Toggle::new("", true)?.bind(&wifi);
    let slider = Slider::new(0.4, 0.0, 1.0)?.step(0.05).width(180.0).bind(&volume);
    let level = ProgressBar::new(0.4)?;
    let field = TextField::new("Computer name")?.width(200.0).bind(&name);
    let picker = Picker::new(&["Automatic", "Light", "Dark"], 0)?.bind(&theme);
    let summary = Label::new("")?.style(TextStyle::Footnote).verbatim();

    let form = Form::new()?
        .section(
            Section::with_footer("Network", Some("Known networks are joined automatically."))?
                .row(Row::new("Wi-Fi", &toggle)?)
                .row(Row::with_subtitle("Ask to join networks", Checkbox::new("", true)?, "Notify when no known network is available")?),
        )
        .section(Section::new("Sound")?.row(Row::new("Volume", &slider)?).row(Row::new("Level", &level)?))
        .section(
            Section::new("General")?
                .row(Row::new("Name", &field)?)
                .row(Row::new("Appearance", &picker)?)
                .row(Row::new("Sidebar size", SegmentedControl::new(&["Small", "Medium", "Large"], 1)?)?),
        );

    // One refresh function for the three states that feed the summary.
    let refresh = {
        let (wifi, volume, name, summary, level) = (wifi.clone(), volume.clone(), name.clone(), summary.clone(), level.clone());
        move || {
            let v = volume.get().unwrap_or(0.0);
            let _ = summary.set_text(&format!(
                "{}: Wi-Fi {}, volume {}%",
                name.get().unwrap_or_default(),
                if wifi.get().unwrap_or(false) { "on" } else { "off" },
                (v * 100.0).round()
            ));
            let _ = level.set_value(v);
        }
    };
    wifi.observe({ let r = refresh.clone(); move |_| r() })?;
    volume.observe({ let r = refresh.clone(); move |_| r() })?;
    name.observe({ let r = refresh.clone(); move |_| r() })?;
    refresh();
    // The slider is only usable while Wi-Fi is on.
    slider.bind_enabled(&wifi)?;

    let ui = VStack::new()?
        .spacing(18.0)
        .padding(24.0)
        .child(Label::new("Settings")?.style(TextStyle::Title1))
        .child(form)
        .child(&summary);
    let window = app.window("Settings").size(520, 640).content(ui).build()?;
    Ok(Settings { window, wifi, volume, name, theme, toggle, slider, field, picker, summary, level })
}

#[allow(dead_code)]
fn main() -> Result<()> {
    let app = App::new("example-form", Some("es.example.Form"))?;
    let _settings = build(&app)?;
    std::process::exit(app.run());
}
```

`State<T>` is typed (`bool`, `i32`, `f64`, `String`) and `.bind(&state)` only compiles on widgets of the right value type: a
`Slider` takes a `State<f64>`, a `Toggle` a `State<bool>`.

## Tests

`bindings/rust/pulsar-uikit/tests`: `loading.rs` (no display needed) and `ui.rs` (one process, one `App`, every
example built and driven from inside the loop). Run them in an isolated session so nothing opens on your desktop:

```sh
cd bindings/rust
UIKIT_C_LIB_DIR=<build>/src/capi LD_LIBRARY_PATH=<build>/src/capi:<build>/src \
  ../../tests/isolated-session.sh cargo test --offline
```
