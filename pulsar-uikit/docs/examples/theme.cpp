#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-theme", "es.example.Theme");
    auto& window = app.createWindow({.title = "Theme", .width = 580, .height = 420});
    const Theme& t = theme();  // the live theme; colours change with appearance and accent

    std::vector<Element> swatches;
    for (auto [name, color] : {std::pair{"accent", t.colors.accent}, {"red", t.colors.red}, {"orange", t.colors.orange},
                               {"green", t.colors.green}, {"teal", t.colors.teal}, {"purple", t.colors.purple}})
        swatches.push_back(Label(name).verbatim().foreground(t.colors.onAccent).background(color).cornerRadius(8).padding(8, 12));

    std::vector<Element> accents;  // the macOS accent palette: set one and every app that follows it updates
    for (const AccentChoice& a : accentChoices())
        accents.push_back(Button(a.name).controlSize(ControlSize::Small).onClick([&app, c = a.color] { app.setAccentColor(c); }));

    window.setContent(VStack({Label("Large title").font(TextStyle::LargeTitle),
                              Label("Headline").font(TextStyle::Headline),
                              Label("Body (the default)"),
                              Label("Caption").font(TextStyle::Caption).secondary(),
                              Label("Custom font").font(t.font(TextStyle::Body).withSize(20).withWeight(FontWeight::Bold)),
                              HStack(swatches).spacing(6),
                              HStack({Button("Light").onClick([&app] { app.setAppearanceMode(AppearanceMode::Light); }),
                                      Button("Dark").onClick([&app] { app.setAppearanceMode(AppearanceMode::Dark); }),
                                      Button("Follow system").onClick([&app] { app.setAppearanceMode(AppearanceMode::System); })})
                                  .spacing(8),
                              HStack(accents).spacing(6),
                              Button("Follow the desktop accent").onClick([&app] { app.setAccentFollowsSystem(true); })})
                          .spacing(10)
                          .padding(24));
    return app.run();
}
