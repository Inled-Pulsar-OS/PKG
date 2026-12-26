# pulsar-uikit

Safe Rust bindings for [pulsar-uikit](../../../README.md), built on its stable C API (`libuikit_c`).

```rust
use pulsar_uikit::*;

fn main() -> Result<()> {
    let app = App::new("hello", Some("org.example.Hello"))?;
    let quit = app.handle();
    let ui = VStack::new()?.spacing(12.0).padding(24.0)
        .child(Label::new("Hello, Pulsar")?.style(TextStyle::Title1))
        .child(Button::new("Quit")?.prominent().on_click(move || { let _ = quit.quit(0); }));
    let _window = app.window("Hello").size(360, 200).content(ui).build()?;
    std::process::exit(app.run());
}
```

UI types are `!Send`; closures are `'static` and owned by the widget. Full guide: `docs/bindings/rust.md`.
Requires the `pulsar-uikit` package (library, header and `uikit-c.pc`). GPL-3.0-or-later.
