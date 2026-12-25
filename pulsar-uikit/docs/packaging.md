# Packaging

## Your app

1. A `CMakeLists.txt` with `find_package(uikit REQUIRED)` and `uikit_app(...)`, see [getting started](getting-started.md).
2. `data/<id>.desktop` and `data/<id>.svg`, see [app identity](app-identity.md).
3. Runtime dependency: the `pulsar-uikit` package (it brings SDL3, FreeType, fontconfig, FFmpeg libraries, GLib,
   gdk-pixbuf). Nothing from the toolkit is copied into your app.
4. Translations: install `.mo` files to `/usr/share/locale/<lang>/LC_MESSAGES/<domain>.mo`, see [translating](translating.md).

Build recipe used by every Pulsar app (`prepare-assets.sh` staging a `DESTDIR`):

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
DESTDIR="$PWD/staging" cmake --install build
```

### Arch Linux `PKGBUILD`

```bash
pkgname=notes
pkgver=1.0.0
pkgrel=1
pkgdesc="Write and organise notes"
arch=('x86_64')
url="https://example.org/notes"
license=('GPL-3.0-only')              # uikit is GPL-3.0: the combined work must be GPL-compatible
depends=('pulsar-uikit' 'glibc' 'gcc-libs' 'hicolor-icon-theme')
makedepends=('cmake' 'ninja' 'gettext')
source=("$pkgname-$pkgver.tar.gz")
sha256sums=('SKIP')

build() {
    cmake -S "$pkgname-$pkgver" -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
    cmake --build build
}

package() {
    DESTDIR="$pkgdir" cmake --install build
    for po in "$pkgname-$pkgver"/po/*.po; do
        lang=$(basename "$po" .po)
        install -d "$pkgdir/usr/share/locale/$lang/LC_MESSAGES"
        msgfmt "$po" -o "$pkgdir/usr/share/locale/$lang/LC_MESSAGES/notes.mo"
    done
}
```

### Debian `DEBIAN/control` (binary package built from a staging directory)

```
Package: notes
Version: 1.0.0
Section: utils
Priority: optional
Architecture: amd64
Maintainer: Your Name <you@example.org>
Depends: pulsar-uikit, libc6, libstdc++6, hicolor-icon-theme
Recommends: libvulkan1
Description: Write and organise notes
 A Liquid Glass note-taking app built on uikit.
```

Create the package with `dpkg-deb --build staging notes_1.0.0_amd64.deb` after running `cmake --install` into
`staging/` and copying `DEBIAN/control` next to `usr/`. The headers needed to build against uikit ship in the
`pulsar-uikit` package itself (no separate `-dev`), so a build chroot needs only that package plus CMake and a compiler.

## Packaging uikit itself (maintainers)

* `pulsar-uikit` ships `libuikit.so.0`, `libuikit_media.so.0`, headers in `/usr/include/uikit` and the CMake package
  `/usr/lib/cmake/uikit` (which provides `uikit_app()`).
* Inside the PKG repository: `arch/package-and-deploy.sh pulsar-uikit` for Arch, `debian-chroot-build.sh pulsar-uikit`
  for Debian (list `pulsar-uikit` first when building several packages).
* Bump the library's **major SONAME** only when the ABI breaks; apps then need a rebuild. Adding functions or
  enumerators at the end of an enum does not break source compatibility.
* `libuikit` derives from GPL-3.0 code, see `NOTICE`.
* Optional CMake switches when building the library: `UIKIT_BUILD_APPS` (component gallery), `UIKIT_BUILD_TESTS`,
  `UIKIT_VULKAN` (Vulkan backend), `UIKIT_USE_SYSTEM_DEPS`, `UIKIT_SHARED`, `UIKIT_SANITIZE`.
