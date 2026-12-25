# Getting started

## 1. Install

On Pulsar OS the toolkit is already installed (`pulsar-uikit`). On another Arch or Debian system, install it from the
Pulsar OS repository (`apt.inled.es`):

* Arch: add the `[inled]` repository to `/etc/pacman.conf`
  (`Server = https://apt.inled.es/arch/$arch`), then `sudo pacman -S pulsar-uikit`.
* Debian: add the Pulsar OS apt source (`deb [signed-by=<keyring>] https://apt.inled.es <branch> main`, key at
  `https://apt.inled.es/archive.key`), then `sudo apt install pulsar-uikit`.

The same package carries the headers (`/usr/include/uikit`), the library (`libuikit.so.0`, `libuikit_media.so.0`) and
the CMake package (`/usr/lib/cmake/uikit`), so there is no separate `-dev` package. To build the package yourself
instead, see [packaging.md](packaging.md).

You also need a C++20 compiler, CMake ≥ 3.21 and Ninja (or make).

## 2. Hello World

```cpp
// main.cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("hello", UIKIT_DESKTOP_ID);
    auto& window = app.createWindow({.title = "Hello", .width = 360, .height = 200});
    window.setContent(VStack({Label("Hello, Pulsar").font(TextStyle::Title1),
                              Button("Click me").style(ButtonStyle::Prominent).onClick([] {})})
                          .spacing(12)
                          .padding(24));
    return app.run();
}
```

```cmake
# CMakeLists.txt
cmake_minimum_required(VERSION 3.21)
project(hello CXX)
find_package(uikit REQUIRED)
uikit_app(hello ID es.example.Hello SOURCES main.cpp)   # also install data/es.example.Hello.desktop and .svg
```

`uikit_app()` links `uikit::uikit`, defines `UIKIT_DESKTOP_ID` (the app id string), and installs the binary, the
desktop entry and the icon. Both files must exist next to the `CMakeLists.txt`:

```
hello/
├── CMakeLists.txt
├── main.cpp
└── data/
    ├── es.example.Hello.desktop   # must contain StartupWMClass=es.example.Hello
    └── es.example.Hello.svg
```

A complete, working copy of this project is in [`../templates/hello-app`](../templates/hello-app).

```sh
cmake -S . -B build -G Ninja
cmake --build build
./build/hello
```

For video or audio add `uikit::media`: `target_link_libraries(myapp PRIVATE uikit::media)` (FFmpeg-based
`uikit::MediaPlayer`, see [media](media.md)). Without `uikit_app()` you only need
`find_package(uikit REQUIRED)` and `target_link_libraries(myapp PRIVATE uikit::uikit)`; then pass the app id to
`App` yourself.

## 3. The shape of every app

1. Create **one** `App` (the name picks the settings directory `~/.config/uikit/<name>/`; the second argument is the
   reverse-DNS app id, see [app identity](app-identity.md)).
2. `app.createWindow({...})` returns a `Window&`. Describe the content as a tree of handles and give it to
   `window.setContent(...)`.
3. `return app.run();` runs the event loop until the last window closes.

State is plain C++: keep it in variables captured by the callbacks (`[=]` copies of handles are the idiom) and
update widgets from callbacks (`label.node()->setText(...)`). See [concepts](concepts.md).

## 4. Try it without touching your desktop (headless)

Any uikit program can render its first window to a PNG and quit. Run it in a private compositor so nothing opens
on your real desktop:

```sh
mkdir -p /tmp/uik/home /tmp/uik/run && chmod 700 /tmp/uik/run
env -i HOME=/tmp/uik/home XDG_RUNTIME_DIR=/tmp/uik/run PATH=/usr/bin LANG=C.UTF-8 \
    GSETTINGS_BACKEND=keyfile UIKIT_SCREENSHOT=/tmp/uik/hello.png UIKIT_SCREENSHOT_FRAMES=8 \
    dbus-run-session -- mutter --headless --wayland --no-x11 --virtual-monitor 1280x800 -- ./build/hello
```

`UIKIT_APPEARANCE=light|dark`, `UIKIT_SCALE=2` and `UIKIT_LANGUAGE=es` change what is rendered; see
[environment variables](environment.md). The script [`examples/check.sh`](examples/check.sh) does exactly this for
every example of this documentation.

## 5. Where next

* Lay things out: [layout](layout.md). Look through the [components](components/README.md).
* Several windows, dialogs, file pickers, preferences: [windows](windows.md).
* Translate it: [translating](translating.md). Ship it: [packaging](packaging.md).
