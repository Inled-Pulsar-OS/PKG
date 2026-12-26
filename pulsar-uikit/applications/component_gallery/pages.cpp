// The page registry: id, category, title and the plain-language "when to use". Demos come from snippets/<id>.cpp.
#include "gallery.hpp"

using namespace uikit;

namespace gallery {

namespace {

struct Row {
    const char* id;
    Category category;
};

// Sidebar order. "home" is the overview page and has no snippet.
constexpr Row kIndex[] = {
    {"home", Category::Controls},
    {"button", Category::Controls},
    {"slider", Category::Controls},
    {"progress_bar", Category::Controls},
    {"label", Category::Text},
    {"text_field", Category::Text},
    {"toggle", Category::Selection},
    {"checkbox", Category::Selection},
    {"segmented_control", Category::Selection},
    {"picker", Category::Selection},
    {"sidebar", Category::Navigation},
    {"split_view", Category::Navigation},
    {"toolbar", Category::Navigation},
    {"nav_pill", Category::Navigation},
    {"stacks", Category::Layout},
    {"modifiers", Category::Layout},
    {"flow_layout", Category::Layout},
    {"scroll_view", Category::Layout},
    {"form", Category::Layout},
    {"menu", Category::Menus},
    {"context_menu", Category::Menus},
    {"popover", Category::Menus},
    {"tooltip", Category::Menus},
    {"dialog_window", Category::Dialogs},
    {"file_pickers", Category::Dialogs},
    {"icons", Category::Icons},
    {"app_icons", Category::Icons},
    {"theme_colors", Category::Theme},
    {"appearance_settings", Category::Theme},
    {"type_scale", Category::Typography},
    {"fonts", Category::Typography},
    {"animation", Category::Animation},
    {"jelly", Category::Animation},
    {"materials", Category::Glass},
    {"liquid_glass", Category::Glass},
    {"canvas", Category::Drawing},
    {"custom_widget", Category::Drawing},
    {"image", Category::Drawing},
    {"media_player", Category::Media},
    {"audio_output", Category::Media},
    {"shortcuts", Category::Interaction},
    {"cursors", Category::Interaction},
    {"drag_drop", Category::Interaction},
    {"pointer_events", Category::Interaction},
    {"settings", Category::Services},
    {"i18n", Category::Services},
    {"json", Category::Services},
    {"windows", Category::Services},
};

}  // namespace

std::vector<std::pair<std::string, Category>> pageIndex() {
    std::vector<std::pair<std::string, Category>> out;
    for (const Row& r : kIndex) out.emplace_back(r.id, r.category);
    return out;
}

std::string categoryTitle(Category c) {
    switch (c) {
        case Category::Controls: return i18n::tr("Controls");
        case Category::Text: return i18n::tr("Text and input");
        case Category::Selection: return i18n::tr("Selection");
        case Category::Navigation: return i18n::tr("Navigation");
        case Category::Layout: return i18n::tr("Containers and layout");
        case Category::Menus: return i18n::tr("Menus and popovers");
        case Category::Dialogs: return i18n::tr("Dialogs");
        case Category::Icons: return i18n::tr("Icons");
        case Category::Theme: return i18n::tr("Color and theme");
        case Category::Typography: return i18n::tr("Typography");
        case Category::Animation: return i18n::tr("Animation and jelly");
        case Category::Glass: return i18n::tr("Liquid Glass");
        case Category::Drawing: return i18n::tr("Custom drawing");
        case Category::Media: return i18n::tr("Media");
        case Category::Interaction: return i18n::tr("Input and events");
        case Category::Services: return i18n::tr("Services");
        case Category::Count: break;
    }
    return {};
}

Icon categoryIcon(Category c) {
    static constexpr Icon icons[] = {Icon::Square,   Icon::Pencil,    Icon::Checkmark, Icon::Sidebar,
                                     Icon::Grid,     Icon::Ellipsis,  Icon::Windows,   Icon::Gallery,
                                     Icon::Paintbrush, Icon::Captions, Icon::Bolt,      Icon::Sparkles,
                                     Icon::Pencil,   Icon::Film,      Icon::Keyboard,  Icon::Gear};
    return icons[static_cast<int>(c)];
}

Color categoryColor(Category c) {
    const ThemeColors& t = theme().colors;
    const Color colors[] = {t.blue,   t.orange, t.green, t.purple, t.teal,  t.pink,  t.red,    t.indigo,
                            t.orange, t.brown,  t.mint,  t.cyan,   t.green, t.red,   t.purple, t.gray};
    return colors[static_cast<int>(c)];
}

std::vector<Page> buildPages() {
    auto V = [](Element (*fn)()) { return std::function<Element()>(fn); };
    std::vector<Page> p;
    auto add = [&](const char* id, Category cat, std::string title, Icon icon, std::string summary,
                   std::function<Element()> variants, std::string header, AutoOpen open = AutoOpen::None) {
        Page page;
        page.id = id;
        page.category = cat;
        page.title = std::move(title);
        page.icon = icon;
        page.summary = std::move(summary);
        page.variants = std::move(variants);
        page.header = std::move(header);
        page.autoOpen = open;
        p.push_back(std::move(page));
    };
    using C = Category;
    add("home", C::Controls, uiText("Overview"), Icon::House, {}, {}, {});

    add("button", C::Controls, uiText("Button"), Icon::Square,
        uiText("Use a button for one clear action. Make the main action Prominent, keep dangerous ones Destructive, and use Borderless in toolbars and Glass when it floats over content."),
        V(variantsButton), "uikit/widgets/button.hpp");
    add("slider", C::Controls, uiText("Slider"), Icon::PlusMinus,
        uiText("Use a slider to pick a number inside a range when an approximate value is fine: volume, brightness, zoom. Add a step when only certain values make sense."),
        V(variantsSlider), "uikit/widgets/slider.hpp");
    add("progress_bar", C::Controls, uiText("Progress"), Icon::Hourglass,
        uiText("Show that something is happening. Use a bar with a value when you know how far along it is, and the indeterminate bar or the spinner when you do not."),
        V(variantsProgress), "uikit/widgets/progress_bar.hpp");

    add("label", C::Text, uiText("Label"), Icon::Captions,
        uiText("Use a label for any text that the user only reads: titles, explanations, values. It wraps by itself and follows the type scale and the light or dark appearance."),
        V(variantsLabel), "uikit/widgets/label.hpp");
    add("text_field", C::Text, uiText("Text field"), Icon::Pencil,
        uiText("Use a text field when the user types a short line: a name, a search, a password. It supports selection, clipboard, input methods and a clear button in search mode."),
        V(variantsTextField), "uikit/widgets/text_field.hpp", AutoOpen::Focus);

    add("toggle", C::Selection, uiText("Toggle"), Icon::Circle,
        uiText("Use a switch for a setting that is either on or off and takes effect immediately, like Wi-Fi or Dark mode. The knob can be dragged or clicked."),
        V(variantsToggle), "uikit/widgets/toggle.hpp");
    add("checkbox", C::Selection, uiText("Checkbox"), Icon::Checkmark,
        uiText("Use a checkbox for an option inside a form or a list of options, where the user may tick several and confirms later."),
        V(variantsCheckbox), "uikit/widgets/checkbox.hpp");
    add("segmented_control", C::Selection, uiText("Segmented control"), Icon::Columns,
        uiText("Use it to switch between a few related views or modes (two to five), with everything visible at once. Segments can have text or icons."),
        V(variantsSegmented), "uikit/widgets/segmented_control.hpp");
    add("picker", C::Selection, uiText("Picker"), Icon::ChevronUpDown,
        uiText("Use a pop-up picker when there are more options than a segmented control can show, or when space is tight. It shows the current choice and a checkmarked list."),
        V(variantsPicker), "uikit/widgets/menu.hpp", AutoOpen::Menu);

    add("sidebar", C::Navigation, uiText("Sidebar"), Icon::Sidebar,
        uiText("Use a sidebar as the main navigation of an app: a list of places or categories with icons, badges, sections and drag to reorder."),
        {}, "uikit/widgets/sidebar.hpp");
    add("split_view", C::Navigation, uiText("Split view"), Icon::Columns,
        uiText("Use a split view for the classic sidebar plus detail layout. The sidebar floats on glass under the title bar, can be resized and collapses with an animation."),
        {}, "uikit/widgets/split_view.hpp");
    add("toolbar", C::Navigation, uiText("Toolbar"), Icon::List,
        uiText("Use the toolbar for the actions that matter to the whole window. Group related ones on a glass capsule and let the rest fold into a menu when there is no room."),
        {}, "uikit/widgets/toolbar.hpp");
    add("nav_pill", C::Navigation, uiText("Back and forward"), Icon::ChevronLeft,
        uiText("Use the navigation pill in apps with history (a file browser, a settings app) so Back and Forward look and behave the same everywhere."),
        V(variantsNavPill), "uikit/widgets/toolbar.hpp");

    add("stacks", C::Layout, uiText("Stacks and spacers"), Icon::List,
        uiText("Build almost every layout from VStack and HStack. Spacers push things apart, dividers separate them, and alignment and spacing take care of the rest."),
        V(variantsStacks), "uikit/layout.hpp");
    add("modifiers", C::Layout, uiText("Modifiers"), Icon::Pencil,
        uiText("Every widget accepts the same chain of modifiers: padding, size, flex, background, corner radius, opacity, disabled, hidden and tooltip. Chain them instead of writing layout code."),
        {}, "uikit/widget.hpp");
    add("flow_layout", C::Layout, uiText("Custom layout"), Icon::Tag,
        uiText("When the stacks do not fit, write a container: measure the children, then place them. This one wraps tags into rows."),
        {}, "uikit/widget.hpp");
    add("scroll_view", C::Layout, uiText("Scroll view"), Icon::ArrowDown,
        uiText("Use a scroll view when the content is taller or wider than the space. It has wheel, touchpad momentum, rubber-band overscroll, overlay scrollbars and optional soft or hard edges."),
        V(variantsScrollView), "uikit/widgets/scroll_view.hpp");
    add("form", C::Layout, uiText("Form"), Icon::Document,
        uiText("Use a form for settings: sections of rows, each with a title, an optional explanation and a control on the right, like System Settings."),
        {}, "uikit/widgets/form.hpp");

    add("menu", C::Menus, uiText("Menu"), Icon::Ellipsis,
        uiText("Use a menu button for a list of commands that would clutter the screen. Items can have icons, shortcuts, checkmarks, submenus and a destructive style."),
        V(variantsMenu), "uikit/widgets/menu.hpp", AutoOpen::Menu);
    add("context_menu", C::Menus, uiText("Context menu"), Icon::Mouse,
        uiText("Open a menu with the right mouse button on anything: a file, a row, a canvas. It is the same menu panel anchored to the pointer."),
        {}, "uikit/widgets/menu.hpp");
    add("popover", C::Menus, uiText("Popover"), Icon::Info,
        uiText("Use a popover for a small floating panel tied to a control: extra options, a quick editor, an explanation. It closes when the user clicks elsewhere."),
        {}, "uikit/widgets/popover.hpp", AutoOpen::Popover);
    add("tooltip", C::Menus, uiText("Tooltip"), Icon::Info,
        uiText("Give icon-only controls a tooltip so people learn what they do. It shows after the pointer rests on the control and is also the accessible name."),
        {}, "uikit/widget.hpp");

    add("dialog_window", C::Dialogs, uiText("Dialog window"), Icon::Windows,
        uiText("Ask a question or collect a few values in a small window without title bar. You place the buttons; the window handles rounded corners, clipping and closing."),
        {}, "uikit/app.hpp");
    add("file_pickers", C::Dialogs, uiText("File pickers"), Icon::FolderPlus,
        uiText("Let the user choose files or a folder with the system dialog. Pass filters for the types you accept and react in the callback; nothing blocks the interface."),
        {}, "uikit/app.hpp");

    add("icons", C::Icons, uiText("Icons"), Icon::Gallery,
        uiText("Draw built-in Ionicons anywhere, tinted with any colour. Use the filled style for a selected or active state and the outline style for the rest."),
        V(variantsIcons), "uikit/icon.hpp");
    add("app_icons", C::Icons, uiText("Application icons"), Icon::Dock,
        uiText("Show the real icon of an installed app or a themed icon by name, as the desktop would. When it is missing you get nothing, so keep a fallback."),
        {}, "uikit/app_icons.hpp");

    add("theme_colors", C::Theme, uiText("Theme colors"), Icon::Paintbrush,
        uiText("Never hard-code colours: ask the theme. These semantic colours change with light or dark and with the accent, so your app always matches the desktop."),
        V(variantsThemeColors), "uikit/theme.hpp");
    add("appearance_settings", C::Theme, uiText("Appearance settings"), Icon::AppearanceHalf,
        uiText("Drop these ready-made pickers into a settings window to let people choose automatic, light or dark and an accent colour. The choice is saved for you."),
        {}, "uikit/widgets/appearance_settings.hpp");

    add("type_scale", C::Typography, uiText("Type scale"), Icon::Captions,
        uiText("Pick a text style instead of a size: ten styles from Large Title to Caption keep every screen consistent and scale together."),
        V(variantsTypeScale), "uikit/theme.hpp");
    add("fonts", C::Typography, uiText("Fonts"), Icon::Pencil,
        uiText("Inter ships with uikit. Use weights and italics freely, load other families from files or from the desktop's fonts, and add fallbacks for scripts Inter does not cover."),
        V(variantsFonts), "uikit/font.hpp");

    add("animation", C::Animation, uiText("Animation"), Icon::Sparkles,
        uiText("Animate a value with Animated and a Transition instead of writing timers. Pick a curve to taste; the frames only run while something moves."),
        {}, "uikit/animation.hpp");
    add("jelly", C::Animation, uiText("Jelly"), Icon::Bolt,
        uiText("Jelly makes controls elastic: they squash under the pointer and spring back. Set it per widget, for a whole container or globally, and tune the intensity. Reduce motion always wins."),
        {}, "uikit/jelly.hpp");

    add("materials", C::Glass, uiText("Materials"), Icon::Display,
        uiText("Materials are the blurred, tinted glass that separates floating things from the content below. Pick the one that matches the role: sidebar, menu, popover, glass or knob."),
        V(variantsMaterials), "uikit/theme.hpp");
    add("liquid_glass", C::Glass, uiText("Liquid Glass"), Icon::Sparkles,
        uiText("Liquid Glass adds lensing, a lit rim and subtle dispersion to materials. It follows the desktop and you can switch it on or off; flat materials are the fallback."),
        {}, "uikit/glass.hpp");

    add("canvas", C::Drawing, uiText("Canvas"), Icon::Paintbrush,
        uiText("When no widget draws what you need, use a Canvas and paint with the Painter: shapes, gradients, text, icons, glass and shadows. It reports clicks and drags."),
        {}, "uikit/canvas.hpp");
    add("custom_widget", C::Drawing, uiText("Custom widget"), Icon::Star,
        uiText("Subclass Widget to make a reusable control: measure it, draw it, handle the pointer and keys, and let Tab reach it. Wrap it in Custom to get the modifiers."),
        {}, "uikit/widget.hpp");
    add("image", C::Drawing, uiText("Image"), Icon::Photo,
        uiText("Show a picture from a file, from memory or from generated pixels, with fit, fill or stretch. Decode on a worker thread for big files."),
        V(variantsImage), "uikit/widgets/image.hpp");

    add("media_player", C::Media, uiText("Media player"), Icon::Film,
        uiText("Play video and audio files with hardware decoding where available. It hands you frames; you decide how to draw them and which controls to add."),
        {}, "uikit/media_player.hpp");
    add("audio_output", C::Media, uiText("Audio output"), Icon::Speaker,
        uiText("Send sound to the default speakers: write samples from any thread and the output plays them. Useful for alerts, synthesis and your own decoders."),
        {}, "uikit/audio.hpp");

    add("shortcuts", C::Interaction, uiText("Keyboard shortcuts"), Icon::Keyboard,
        uiText("Handle the keys no control used, for app-wide shortcuts. Controls themselves are reachable with Tab, arrows, Space and Enter, so keep everything operable by keyboard."),
        {}, "uikit/window.hpp");
    add("cursors", C::Interaction, uiText("Cursors"), Icon::Mouse,
        uiText("Change the pointer over a region to tell people what it does: a hand for links, a text cursor for editing, resize arrows for handles."),
        V(variantsCursors), "uikit/events.hpp");
    add("drag_drop", C::Interaction, uiText("Drag and drop"), Icon::Import,
        uiText("Accept files dragged from the file manager onto the window or a region, and reorder rows by dragging in a sidebar."),
        {}, "uikit/window.hpp");
    add("pointer_events", C::Interaction, uiText("Pointer events"), Icon::Hand,
        uiText("See exactly what a widget receives: position, buttons, clicks, wheel and modifiers. Use it as a reference when writing your own controls."),
        {}, "uikit/events.hpp");

    add("settings", C::Services, uiText("Settings"), Icon::Gear,
        uiText("Remember small preferences between runs. Values are saved atomically a moment after they change, in a plain file in the user's config folder."),
        {}, "uikit/settings.hpp");
    add("i18n", C::Services, uiText("Translations"), Icon::Globe,
        uiText("Widget text translates by itself from gettext catalogues. Use tr, plural forms and named placeholders for everything else, and write whole sentences."),
        {}, "uikit/i18n.hpp");
    add("json", C::Services, uiText("JSON reader"), Icon::Terminal,
        uiText("A small, forgiving JSON reader for tool output and API answers. Bad input gives empty values, never exceptions."),
        {}, "uikit/json.hpp");
    add("windows", C::Services, uiText("Windows"), Icon::Windows,
        uiText("Create extra windows, resize them, go full screen, hide the chrome for media, and veto closing when there are unsaved changes."),
        {}, "uikit/window.hpp");
    return p;
}

}  // namespace gallery
