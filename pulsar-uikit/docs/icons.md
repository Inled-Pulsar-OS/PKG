# Icons

Program that draws all of them: [`examples/icons.cpp`](examples/icons.cpp).

## Built-in icons (`uikit::Icon`)

`enum class Icon` (`<uikit/icon.hpp>`) is a list of **[Ionicons](https://ionic.io/ionicons)** icons (MIT licence) compiled into the library as vector outlines. They
are rasterised once per pixel size into an alpha mask and drawn tinted, so they follow the theme and stay crisp on
HiDPI. The default is the outline style (a uniform round stroke); the `...Fill` enumerators (`GearFill`, `HeartFill`,
`SunFill`...) are the filled variants, meant for the selected or active state of a sidebar item or switch. Play, pause,
skip, rewind and forward are always solid. The weight is fixed (the `weight` argument of `drawIcon` is ignored).

```cpp
Button(Icon::Plus, "New")                         // icon + title
Button(Icon::Gear).style(ButtonStyle::Borderless) // icon only
SidebarItem("music", Icon::MusicNote, "Music")
MenuItem("Delete").withIcon(Icon::Trash)
painter.drawIcon(Icon::Star, rect, theme().colors.orange);
painter.drawIcon(Icon::Folder, rect, theme().colors.accent, IconStyle::Filled);  // selected / active state
```

`IconStyle::Filled` draws the solid variant of the icon (folder, document, heart, bell, gear, person, ...). Icons that
have no filled drawing (arrows, chevrons, marks) stay outlined. `SidebarItem` already uses it for the selected row.

| Group | Icons |
|---|---|
| Marks and arrows | `Checkmark Xmark Plus Minus Ellipsis ChevronLeft ChevronRight ChevronUp ChevronDown ChevronUpDown ArrowLeft ArrowRight ArrowUp ArrowDown ArrowDownCircle ArrowUpRight Multiply Divide Equal PlusMinus DeleteLeft Function` |
| System | `Magnifier Gear GearFill Sidebar Info Bell BellBadgeFill Person PersonCircle PersonCircleFill People Wifi Bluetooth Network Globe Moon Sun SunFill Lock Paintbrush Display Battery Power Shield AppearanceHalf Dock Accessibility Windows Terminal Sparkles Bolt Cloud Hourglass Clock ClockFill Calendar Envelope Tag` |
| Input and hardware | `Hand HandFill Keyboard KeyboardFill Mouse MouseFill Printer PrinterFill HardDrive UsbDrive Eject Speaker SpeakerSlash SpeakerWave3Fill` |
| Files and content | `Folder FolderPlus Document DocOnDoc Photo Film Trash Share Import Pencil Grid GridFill List Columns Library Album Gallery MusicNote Captions Heart HeartFill Star House` |
| Media | `Play Pause SkipBack SkipForward Backward Forward Expand Contract Repeat RepeatOne Shuffle ZoomIn ZoomOut` |
| Shapes | `Square Circle` |

`Icon::None` means "no icon". Using an icon that is not in the list: add it to `icon.hpp`, to the `MAP` table in
`tools/gen_ionicons.py`, and regenerate `src/widgets/ionicons_data.inc` (maintainers; see
[services](services.md)).

The artwork is Ionicons (MIT licence, Copyright Ionic). Symbols it does not draw (sidebar, keyboard, eject, zoom...)
are composed in the generator from the same round-stroke primitives. The licence text is in `third_party/ionicons/LICENSE` and the attribution is in `NOTICE`: keep them when you
redistribute a build.

## Application and themed icons (`<uikit/app_icons.hpp>`)

These return a decoded bitmap (`std::shared_ptr<ImageData>`, or `nullptr`) resolved through the desktop's icon theme
(GIO + gdk-pixbuf, PNG and SVG), so the **system theme decides the artwork**; nothing is bundled.

| Function | Use |
|---|---|
| `appIconForName(displayName, size = 64)` | icon of an installed application by display name or desktop id |
| `appIconForProcess(processName, command = {}, size = 64)` | matched from a running process |
| `themedIcon(iconName, size = 64)` | an explicit icon-theme name (`"folder"`, `"text-x-generic"`) or absolute path |
| `themedIconTinted(iconName, size, rgb)` | the same, recoloured with `0xRRGGBB` |
| `adwaitaIconTinted(iconName, size = 32, rgb = 0xFFFFFF)` | an Adwaita symbolic icon, recoloured |

Show one with `Image(themedIcon("folder", 64)).frame(32, 32)`, `MenuItem::withImage(img)` or `SidebarItem::image`.
When nothing is found the functions return `nullptr`: fall back to a generic theme icon (for instance
`themedIcon("application-x-executable")`) rather than drawing an invented one. `UIKIT_ICON_THEME` forces the theme.
Decoding is CPU work: do it off the UI thread for long lists and hand the result back with `App::post`.
