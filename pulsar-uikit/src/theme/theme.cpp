#include "uikit/theme.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>

#include "uikit/glass.hpp"

namespace uikit {

namespace {

// Light/dark pairs follow the macOS 26 system palette.
struct Pair {
    Color light;
    Color dark;
    [[nodiscard]] Color pick(bool isDark) const { return isDark ? dark : light; }
};

constexpr Pair kRed{Color::hex(0xFF383C), Color::hex(0xFF4245)};
constexpr Pair kOrange{Color::hex(0xFF8D28), Color::hex(0xFF9230)};
constexpr Pair kYellow{Color::hex(0xFFCC00), Color::hex(0xFFD600)};
constexpr Pair kGreen{Color::hex(0x34C759), Color::hex(0x30D158)};
constexpr Pair kMint{Color::hex(0x00C8B3), Color::hex(0x00DAC3)};
constexpr Pair kTeal{Color::hex(0x00C3D0), Color::hex(0x00D2E0)};
constexpr Pair kCyan{Color::hex(0x00C0E8), Color::hex(0x3CD3FE)};
constexpr Pair kBlue{Color::hex(0x0088FF), Color::hex(0x0091FF)};
constexpr Pair kIndigo{Color::hex(0x6155F5), Color::hex(0x6D7CFF)};
constexpr Pair kPurple{Color::hex(0xCB30E0), Color::hex(0xDB34F2)};
constexpr Pair kPink{Color::hex(0xFF2D55), Color::hex(0xFF375F)};
constexpr Pair kBrown{Color::hex(0xAC7F5E), Color::hex(0xB78A66)};
constexpr Pair kGray{Color::hex(0x8E8E93), Color::hex(0x8E8E93)};

}  // namespace

Font Theme::font(TextStyle style) const {
    switch (style) {
        case TextStyle::LargeTitle: return {26, FontWeight::Bold, 32};
        case TextStyle::Title1: return {22, FontWeight::Bold, 28};
        case TextStyle::Title2: return {18, FontWeight::Semibold, 23};
        case TextStyle::Title3: return {16, FontWeight::Semibold, 21};
        case TextStyle::Headline: return {13, FontWeight::Semibold, 16};
        case TextStyle::Body: return {13, FontWeight::Regular, 16};
        case TextStyle::Callout: return {12, FontWeight::Medium, 15};
        case TextStyle::Subheadline: return {12, FontWeight::Regular, 15};
        case TextStyle::Footnote: return {11, FontWeight::Regular, 14};
        case TextStyle::Caption: return {11, FontWeight::Medium, 14};
    }
    return {};
}

// UIKIT_NO_TRANSPARENCY=1 (the reduce-transparency switch) turns every material into a solid fill.
static bool reduceTransparency() {
    static const bool reduce = [] {
        const char* v = std::getenv("UIKIT_NO_TRANSPARENCY");
        return v && *v && *v != '0';
    }();
    return reduce;
}

namespace {

// The 0.3.x look: a plain translucent blur with a tint. No lens, dispersion, glow or adaptive tone.
MaterialStyle classicMaterial(Material m, bool dark, const ThemeColors& colors) {
    MaterialStyle s;
    s.blurRadius = 8;
    s.saturation = 1.3f;
    s.noise = 0.003f;
    s.tint = Color::white(0.04f);
    s.highlight = Color::transparent();
    s.border = dark ? Color::white(0.16f) : Color::black(0.09f);
    s.toneLow = dark ? 0.07f : 0.22f;
    s.toneHigh = dark ? 0.42f : 0.97f;
    s.shadowOpacity = dark ? 0.38f : 0.14f;
    s.shadowBlur = 24;
    s.shadowOffsetY = 6;
    switch (m) {
        case Material::Sidebar:
            s.blurRadius = 24;
            s.shadowOpacity = dark ? 0.45f : 0.16f;
            s.shadowBlur = 20;
            s.shadowOffsetY = 4;
            break;
        case Material::Menu:
        case Material::Popover:
            s.blurRadius = 12;
            break;
        case Material::Titlebar:
            s.blurRadius = 20;
            s.border = Color::transparent();
            s.shadowOpacity = 0;
            break;
        case Material::Glass:
            s.shadowOpacity = dark ? 0.30f : 0.16f;
            s.shadowBlur = 6;
            s.shadowOffsetY = 1;
            break;
        case Material::GlassClear:
            s.blurRadius = 1.5f;
            s.toneLow = dark ? 0.02f : 0.08f;
            s.toneHigh = dark ? 0.92f : 1.0f;
            s.shadowBlur = 14;
            s.shadowOffsetY = 4;
            break;
        case Material::Knob:
            // Classic knobs are opaque.
            s.tint = colors.knob;
            s.blurRadius = 0;
            s.border = colors.knobBorder;
            s.toneLow = 0;
            s.toneHigh = 1;
            s.saturation = 1;
            s.noise = 0;
            s.shadowOpacity = 0.22f;
            s.shadowBlur = 3;
            s.shadowOffsetY = 1;
            break;
    }
    return s;
}

}  // namespace

MaterialStyle Theme::material(Material m) const {
    const bool dark = isDark();
    MaterialStyle s = classicMaterial(m, dark, colors);
    if (liquidGlassActive()) {
        // Liquid Glass (see docs/liquid-glass.md): nearly clear interior, gentle blur, a thin bright rim lit from the
        // top-left, and a lens that bends the backdrop in a narrow band along the edge. Colour comes from the backdrop;
        // legibility from a local lift/dim, not from a grey veil.
        s = MaterialStyle{};
        s.highlight = Color::transparent();
        // Same character as the Pulsar GNOME Liquid Glass extension: a calm blur, no colour boost, a light tint, a
        // narrow lens band with moderate refraction and a faint chromatic fringe, and a soft, thin rim light.
        s.blurRadius = 8;
        s.saturation = dark ? 1.06f : 1.08f;
        s.noise = 0.006f;
        s.tint = dark ? Color::black(0.09f) : Color::white(0.10f);
        s.border = dark ? Color::white(0.05f) : Color::black(0.04f);
        s.bezelWidth = 18;
        s.refraction = 14;
        s.dispersion = 0.06f;
        s.rimStrength = dark ? 0.50f : 0.58f;
        s.glow = 0.20f;
        s.adaptive = 0.15f;
        s.legibleLow = dark ? 0.0f : 0.40f;   // light glass lifts dark content ...
        s.legibleHigh = dark ? 0.50f : 1.0f;  // ... dark glass dims bright content
        s.shadowOpacity = dark ? 0.30f : 0.12f;
        s.shadowBlur = 24;
        s.shadowOffsetY = 6;
        switch (m) {
            case Material::Sidebar:
                s.blurRadius = 12;
                s.shadowBlur = 24;
                s.shadowOffsetY = 4;
                break;
            case Material::Menu:
            case Material::Popover:
                s.blurRadius = 10;
                s.adaptive = 0.5f;
                break;
            case Material::Titlebar:
                // Finder toolbar bar: a distinct, uniformly frosted strip over the content with a
                // crisp lower edge (no fade). Strong blur, bright content is
                // held back for legibility; no lens, rim or shadow.
                s.blurRadius = 16;
                s.tint = dark ? Color::black(0.10f) : Color::white(0.34f);
                s.adaptive = 0.30f;
                s.legibleLow = dark ? 0.0f : 0.35f;
                s.legibleHigh = dark ? 0.46f : 1.0f;
                s.fadeBottom = 0;
                s.bezelWidth = s.refraction = s.dispersion = s.rimStrength = s.glow = 0;
                s.border = Color::transparent();
                s.shadowOpacity = 0;
                break;
            case Material::Glass:
                s.shadowOpacity = dark ? 0.34f : 0.16f;
                s.shadowBlur = 22;
                s.shadowOffsetY = 6;
                break;
            case Material::GlassClear:
                // Stays close to the content: little blur, light tint, a dimming layer in dark mode.
                s.blurRadius = 2;
                s.tint = dark ? Color::black(0.03f) : Color::white(0.03f);
                s.adaptive = 0;
                s.dim = dark ? 0.08f : 0;
                s.saturation = 1.05f;
                s.shadowBlur = 20;
                s.shadowOffsetY = 6;
                break;
            case Material::Knob:
                // A small bead of glass over a track: the whole width is bezel, strong refraction and zoom.
                s.blurRadius = 1;
                s.tint = dark ? Color::white(0.06f) : Color::white(0.14f);
                s.border = dark ? Color::white(0.10f) : Color::black(0.04f);
                s.bezelWidth = 100;
                s.refraction = 12;
                s.dispersion = 0.10f;
                s.magnify = 0.08f;
                s.saturation = 1.04f;
                s.adaptive = 0;
                s.rimStrength = 0.75f;
                s.shadowOpacity = dark ? 0.40f : 0.24f;
                s.shadowBlur = 8;
                s.shadowOffsetY = 3;
                break;
        }
    }
    if (reduceTransparency()) {
        // Solid, opaque panels: no backdrop, lens or rim. Shadows and borders stay so edges remain defined.
        s.tint = m == Material::Knob ? (dark ? Color::hex(0xE8E8EA) : Color::white())
                                     : (dark ? Color::hex(0x2C2C2E) : Color::hex(0xF2F2F4));
        s.blurRadius = 0;
        s.bezelWidth = s.refraction = s.dispersion = s.magnify = s.glow = s.rimStrength = s.adaptive = s.dim = 0;
        s.interaction = 0;
        s.noise = 0;
        if (m == Material::Titlebar) s.tint = s.tint.withAlpha(0.92f);
    }
    return s;
}

Theme Theme::make(Appearance appearance, Color accent) {
    Theme t;
    t.appearance = appearance;
    const bool dark = appearance == Appearance::Dark;
    ThemeColors& c = t.colors;

    // The default accent has a slightly brighter dark-mode variant, like systemBlue.
    if (accent == kBlue.light && dark) accent = kBlue.dark;
    c.accent = accent;
    c.accentHover = accent.lighter(0.06f);
    c.accentPressed = accent.lighter(-0.14f);
    c.onAccent = Color::white();

    const Color ink = dark ? Color::white() : Color::black();
    c.label = ink.withAlpha(0.88f);
    c.secondaryLabel = ink.withAlpha(dark ? 0.60f : 0.58f);
    c.tertiaryLabel = ink.withAlpha(0.30f);
    c.quaternaryLabel = ink.withAlpha(0.10f);
    c.placeholder = ink.withAlpha(dark ? 0.36f : 0.34f);

    if (dark) {
        c.windowBackground = Color::hex(0x1E1E20);
        c.contentBackground = Color::hex(0x1C1C1E);
        c.groupedBackground = Color::hex(0x1C1C1E);
        c.cardBackground = Color::hex(0x2C2C2E);
        c.controlBackground = Color::white(0.06f);
        c.control = Color::white(0.14f);
        c.controlHover = Color::white(0.18f);
        c.controlPressed = Color::white(0.24f);
        c.controlBorder = Color::white(0.07f);
        c.controlShadow = Color::black(0.35f);
        c.toggleOff = Color::hex(0x373739);  // alpha(#dedede, .06) over a dark card
        c.knob = Color::white();
        c.knobBorder = Color::black(0.35f);
        c.shadow = Color::black(0.50f);
        c.windowBorder = Color::black(0.70f);
        c.windowHighlight = Color::white(0.13f);
    } else {
        // macOS 27: very light grey page canvas with pure white grouped cards.
        c.windowBackground = Color::hex(0xF5F5F7);
        c.contentBackground = Color::white();
        c.groupedBackground = Color::hex(0xF5F5F7);
        c.cardBackground = Color::white();
        c.controlBackground = Color::white();
        c.control = Color::white();
        c.controlHover = Color::white();
        c.controlPressed = Color::hex(0xE4E4E7);
        c.controlBorder = Color::black(0.05f);
        c.controlShadow = Color::black(0.14f);
        c.toggleOff = Color::hex(0xD6D6DB);
        c.knob = Color::white();
        c.knobBorder = Color::black(0.10f);
        c.shadow = Color::black(0.22f);
        c.windowBorder = Color::black(0.16f);
        c.windowHighlight = Color::white(0.55f);
    }

    c.fill = ink.withAlpha(dark ? 0.12f : 0.09f);
    c.secondaryFill = ink.withAlpha(dark ? 0.08f : 0.06f);
    c.tertiaryFill = ink.withAlpha(0.04f);
    c.separator = ink.withAlpha(dark ? 0.12f : 0.10f);
    c.focusRing = accent.withAlpha(0.5f);
    c.textSelection = accent.withAlpha(dark ? 0.40f : 0.28f);
    c.selection = accent;
    c.unemphasizedSelection = ink.withAlpha(dark ? 0.12f : 0.08f);
    c.hover = ink.withAlpha(dark ? 0.07f : 0.05f);
    c.destructive = kRed.pick(dark);

    c.red = kRed.pick(dark);
    c.orange = kOrange.pick(dark);
    c.yellow = kYellow.pick(dark);
    c.green = kGreen.pick(dark);
    c.mint = kMint.pick(dark);
    c.teal = kTeal.pick(dark);
    c.cyan = kCyan.pick(dark);
    c.blue = kBlue.pick(dark);
    c.indigo = kIndigo.pick(dark);
    c.purple = kPurple.pick(dark);
    c.pink = kPink.pick(dark);
    c.brown = kBrown.pick(dark);
    c.gray = kGray.pick(dark);
    return t;
}

namespace {

constexpr AccentChoice kAccents[] = {
    {"Blue", Theme::defaultAccent()}, {"Purple", Color::hex(0xA550A7)},   {"Pink", Color::hex(0xF74F9E)},
    {"Red", Color::hex(0xFF5257)},    {"Orange", Color::hex(0xF7821B)},   {"Yellow", Color::hex(0xFFC600)},
    {"Green", Color::hex(0x62BA46)},  {"Graphite", Color::hex(0x8C8C8C)},
};

/// Hue in degrees and saturation (HSV).
void hueSat(Color c, float& hue, float& sat) {
    const float mx = std::max({c.r, c.g, c.b});
    const float mn = std::min({c.r, c.g, c.b});
    const float d = mx - mn;
    sat = mx > 0 ? d / mx : 0;
    if (d <= 0) {
        hue = 0;
    } else if (mx == c.r) {
        hue = 60 * std::fmod((c.g - c.b) / d + 6, 6.0f);
    } else if (mx == c.g) {
        hue = 60 * ((c.b - c.r) / d + 2);
    } else {
        hue = 60 * ((c.r - c.g) / d + 4);
    }
}

}  // namespace

std::span<const AccentChoice> accentChoices() { return kAccents; }

const AccentChoice& nearestAccent(Color c) {
    float hue = 0;
    float sat = 0;
    hueSat(c, hue, sat);
    const AccentChoice& graphite = kAccents[std::size(kAccents) - 1];
    if (sat < 0.22f) return graphite;
    const AccentChoice* best = &kAccents[0];
    float bestDist = 1e9f;
    for (const auto& a : kAccents) {
        if (&a == &graphite) continue;
        float h = 0;
        float s = 0;
        hueSat(a.color, h, s);
        float d = std::abs(h - hue);
        d = std::min(d, 360 - d);
        if (d < bestDist) {
            bestDist = d;
            best = &a;
        }
    }
    return *best;
}

}  // namespace uikit
