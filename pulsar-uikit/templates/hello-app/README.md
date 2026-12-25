# hello-app: a uikit application template

A complete, installable uikit app: window, a button, keyboard shortcut (Ctrl+W), remembered window size, desktop
entry, icon and a Spanish translation. Copy this folder, then:

1. Pick **your** app id (reverse DNS of a domain you control) and rename it everywhere: `ID es.example.HelloApp` in
   `CMakeLists.txt`, `data/es.example.HelloApp.{desktop,svg}` (file names, `Icon=` and `StartupWMClass=`).
2. Replace `main.cpp`, the icon and the strings; keep `App app(name, UIKIT_DESKTOP_ID)`.
3. Update translations (see [translating](../../docs/translating.md)):

```sh
xgettext --from-code=UTF-8 --language=C++ --keyword=Label --keyword=Button --keyword=tr --keyword=ntr:1,2 \
         --keyword=trc:1c,2 --package-name=hello-app -o po/hello-app.pot main.cpp
msgmerge --update po/es.po po/hello-app.pot
```

## Build, install, run

Needs the `pulsar-uikit` package (headers and CMake package), CMake, Ninja, a C++20 compiler and gettext.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
./build/hello-app                                   # run from the build tree
sudo cmake --install build                          # or: DESTDIR=$PWD/staging cmake --install build
```

Try the Spanish translation without installing system-wide:

```sh
DESTDIR=$PWD/staging cmake --install build
UIKIT_LANGUAGE=es UIKIT_LOCALEDIR=$PWD/staging/usr/share/locale ./build/hello-app
```

To look at it without opening a window on your desktop, run it in a private headless compositor; see
[getting started](../../docs/getting-started.md#4-try-it-without-touching-your-desktop-headless).

Packaging: see [packaging](../../docs/packaging.md) (PKGBUILD and `DEBIAN/control` examples).
