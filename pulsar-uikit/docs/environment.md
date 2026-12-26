# Environment variables

All of them are read at start-up (or on first use) by the library; none needs code in your app. Use them for tests,
screenshots and debugging.

## Look

| Variable | Effect |
|---|---|
| `UIKIT_APPEARANCE=light\|dark` | force the appearance for this process (not saved) |
| `UIKIT_SCALE=<0.25..8>` | UI scale factor (default: the compositor's) |
| `UIKIT_NO_TRANSPARENCY=1` | every material becomes an opaque fill |
| `UIKIT_LIQUID_GLASS=auto\|on\|off\|1\|0` | force Liquid Glass for this process; wins over `uikit.conf` ([liquid-glass.md](liquid-glass.md)) |
| `UIKIT_JELLY=on\|off\|1\|0` | force the elastic jelly deformation on or off for this process; wins over `uikit.conf` ([jelly.md](jelly.md)) |
| `UIKIT_JELLY_INTENSITY=<0..1.5>` | jelly strength for this process; wins over `uikit.conf` |
| `UIKIT_REDUCE_MOTION=1\|0` | pretend the desktop asks (or does not ask) for reduced motion; jelly and bounces switch off |
| `UIKIT_ICON_THEME=<name>` | icon theme used by `themedIcon()` and friends ([icons.md](icons.md)) |
| `UIKIT_LANGUAGE=<code>` | UI language, e.g. `es`, `de_DE`; first source consulted ([translating.md](translating.md)) |
| `UIKIT_LOCALEDIR=<dir>` | extra directory with `<lang>/LC_MESSAGES/<domain>.mo`, searched first |

## Rendering and platform

| Variable | Effect |
|---|---|
| `UIKIT_RENDERER=vulkan\|opengl` | choose the backend (default: Vulkan if available, else OpenGL) |
| `UIKIT_GLX=1` | do not restrict EGL to Mesa (opt-out of the hybrid-graphics optimisation below; renderer debugging) |
| `UIKIT_EGL_ALL_VENDORS=1` | on Wayland laptops where Mesa drives every screen uikit loads only Mesa's EGL (saves memory, does not wake the NVIDIA GPU); this loads all vendors again |
| `UIKIT_VK_VALIDATION=1` | enable Vulkan validation layers |
| `UIKIT_HWDEC=auto\|none\|vaapi\|cuda\|vulkan\|vdpau` | hardware video decoding ([media.md](media.md)) |
| `SDL_VIDEO_DRIVER=wayland\|x11` | SDL's own switch; force the backend |
| `WAYLAND_DISPLAY`, `XDG_RUNTIME_DIR` | which compositor to connect to (use a private one for tests) |

## Debugging and tests

| Variable | Effect |
|---|---|
| `UIKIT_VERBOSE=2` | print frames per second and CPU time per frame |
| `UIKIT_SCREENSHOT=<file.png>` | save the first window and quit; refine with `UIKIT_SCREENSHOT_FRAMES=<n>` (frames to render first), `UIKIT_SCREENSHOT_DELAY=<s>` and `UIKIT_SCREENSHOT_WINDOW=last` |
| `UIKIT_I18N_DUMP=<file>` | append every string looked up in the catalogues ([translating.md](translating.md)) |
| `UIKIT_TEST_SCENE=<name>` | renderer / typography test scenes of the demo app |

Apps may add their own (the stock ones use `UIKIT_DEMO` for scripted screenshot states); they are not part of the library.

For a screenshot without touching your desktop, run the app inside a private headless compositor, see
[getting started](getting-started.md#4-try-it-without-touching-your-desktop-headless).
