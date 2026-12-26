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
