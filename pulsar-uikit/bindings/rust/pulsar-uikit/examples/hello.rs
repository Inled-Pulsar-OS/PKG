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
