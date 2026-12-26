# What each language covers

`C++` is the complete API. The C layer covers what an application needs to build and run an ordinary window UI; Python and
Rust expose the same set. "Yes" means the feature is available and tested; "-" means it is not.

| Area | C++ | C | Python | Rust |
|---|---|---|---|---|
| App, event loop, quit, keep-alive, timers (`after`), `post` from threads | yes | yes | yes | yes |
| Windows (size, title, fullscreen, close veto, files dropped, autosave) | yes | yes | yes | yes |
| Dialogs (alert) and file/folder pickers | yes | yes | yes | yes |
| Stacks, ZStack, spacer, divider, padding, sizing, fill, flex | yes | yes | yes | yes |
| Label, Button, Toggle, Checkbox, Slider, TextField | yes | yes | yes | yes |
| SegmentedControl, Picker, ProgressBar (determinate, indeterminate, spinner) | yes | yes | yes | yes |
| Image (file, themed icon), Ionicons `Icon` | yes | yes | yes | yes |
| Menu, MenuButton, Popover | yes | yes | yes | yes |
| Form, FormSection, FormRow | yes | yes | yes | yes |
| ScrollView, SplitView, Sidebar, Toolbar | yes | yes | yes | yes |
| Theme: appearance mode, accent colour | yes | yes | yes | yes |
| Jelly (global and per-widget) | yes | yes | yes | yes |
| Translations (`tr`, `trc`, `ntr`, extra domains), settings store | yes | yes | yes | yes |
| Reactive state binding (`State`, bind, bind enabled/visible) | via handles | yes | yes | yes |
| Simulated input for tests (`send_key`, `send_text`, `click`) | tests only | yes | yes | yes |
| `AppearanceSettings` composite widget | yes | - | - | - |
| Custom widgets, `Canvas`, `Painter`, custom drawing | yes | - | - | - |
| Raw events (pointer, scroll, key handlers on any widget), focus, cursors | yes | - | - | - |
| Animation (`Animated<T>`, curves) | yes | - | - | - |
| Liquid Glass material parameters, `Theme` fine tuning, custom fonts | yes | - | - | - |
| Media: `AudioOutput`, `VideoTexture`, `MediaPlayer` (separate `libuikit_media`) | yes | - | - | - |
| Shared services: JSON reader, app-icon lookup | yes | - | - | - |
| Drag and drop between widgets (only files dropped on a window) | yes | partial | partial | partial |
| Save-file dialog | - (does not exist) | - | - | - |

Why the gaps: they are the parts that need C++ types to cross the boundary (a `Painter` or a `Widget` subclass has no
stable C shape) or that are not needed by ordinary apps. If you need one, either write that part in C++ or ask for a C
function: adding functions is cheap and does not break anything ([ABI policy](abi-policy.md)).

## Differences you will notice

* Containers are one kind: add children with `container_add`; a Form/Section/Row reports the stack kind.
* Programmatic changes never fire callbacks (the C++ API behaves the same, the bindings only make it uniform).
* There is exactly one `App` per process, and `run()` once.
* Dialogs are non-modal.
