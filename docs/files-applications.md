# Files: the Applications folder

"Applications" in the Files sidebar manages **what is installed**. To **find and install** more, use AppInstall
(the store); the folder has a context-menu entry, **Find More in AppInstall**, that opens it.

## For users

Click *Applications* in the sidebar (or run `pulsar-files applications:`). You see one icon per application, with its name:

* installed programs (system packages from pacman or apt, and your own launchers in `~/.local/share/applications`),
* Flatpak applications,
* macOS applications (`.app` bundles in `~/Applications` and `/Applications`; they run through Pulsar AppExec).

Search filters by name. Double-click opens. Right-click (or Space for the information panel) offers:

| Item | What it does |
|---|---|
| Open | Starts the application. |
| Get Info | Origin, version, package, size, install date, path, description. |
| Show Package Files | The files its package installed (system packages). |
| Show in Folder | Goes to the folder that holds the launcher or bundle. |
| Add to Dock | Adds it to the Pulsar Dock (`org.gnome.shell favorite-apps`). |
| Copy Path | Copies the launcher or bundle path. |
| Uninstall… | Asks first. System packages need your password (PolicyKit); Flatpak removes the app and keeps your data in `~/.var/app`; macOS apps and your own launchers go to the Trash. |

**Protected items.** Pulsar OS itself (`pulsaros-*`, `pulsar-*`, Files, Settings...), the desktop session (GNOME Shell, Mutter, the login screen,
NetworkManager, PipeWire...) and the essential system (kernel, glibc, systemd, the package manager...) can't be uninstalled from here;
the dialog says why. Before removing a package, Files asks the package manager what the removal would also take
(`pacman -Rnsp`, `apt-get -s remove`; nothing is removed by that), and stops if any of it is protected.
Dragging an application out of the folder copies the launcher; it never moves or deletes it.

## For developers

Code: `appsfolder.hpp` / `appsfolder_core.cpp` (no UI, tested), `appsfolder_ui.*` (listing, icons, panels, menu), and small hooks in
`main.cpp`, `file_model.cpp` (`applications:` is a virtual location like `recents:`), `views.cpp` and `file_icons.cpp` (the application's own icon).

* `scan()` reads files only (desktop entries; `Info.plist` XML or `bplist00`, bounded; the largest PNG of the `.icns`, cached in `~/.cache/pulsar-files/app-icons`).
* `resolveDetails()` runs `pacman -Qo/-Qi` or `dpkg -S`/`dpkg-query`, and `flatpak list`, off the UI thread; the grid refreshes when it ends.
* `protection()` / `protectionForPackage()` are the list of things that can't go; add new essentials there.
* Every external program goes through `Config::binDir`. Tests (`tests/apps_test.cpp`, `-DPULSAR_FILES_TESTS=ON`, `ctest`) build a fake machine with
  `tests/make_apps_fixture.sh` whose `pacman`, `pkexec`, `flatpak` and `gsettings` only log to `calls.log`. Never run uninstall tests against real tools.
* Screenshots: `tests/run-apps-headless.sh <build> <out> "<UIKIT_DEMO steps>" <name> light|dark` (Xvfb, fake HOME, fixture;
  steps `apps`, `appsearch:<text>`, `appuninstall:<name>`, `appfiles:<name>`, `menu:<name>`, `info:<name>`). Demo runs never start programs, and uninstalling in a
  demo run only works with the fixture's fake programs (`PULSAR_FILES_APPS_FIXTURE`).
