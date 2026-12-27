#pragma once

// The Applications folder of Files (virtual location "applications:"): what is installed, where it came from, and how
// to remove it. This header is the part that does not draw anything (appsfolder_core.cpp, covered by tests/apps_test.cpp).
// The panels and the icon cache are in appsfolder_ui.cpp.
//
// Safety rules: nothing here runs a removal on its own. Every external command goes through Config::binDir, so tests point
// it at a directory of fake programs; planUninstall() only builds a command line, and protection() has the last word.

#include <cstdint>
#include <ctime>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace finder::apps {

/// Virtual location shown by the sidebar item "Applications".
inline constexpr const char* kApplicationsLocation = "applications:";

enum class Origin : std::uint8_t {
    Package,    ///< installed by pacman or apt (a .desktop entry from /usr/share)
    Flatpak,    ///< a Flatpak application (its exported .desktop entry)
    User,       ///< a launcher in ~/.local/share/applications (AppImage integrations, hand-made entries)
    MacBundle,  ///< a macOS ".app" bundle in ~/Applications or /Applications (run through pulsar-appexec)
};

struct AppInfo {
    std::string path;       ///< the .desktop file or the .app bundle; also the item's path inside Files
    std::string desktopId;  ///< "firefox.desktop" (empty for bundles)
    std::string name;
    std::string comment;
    std::string icon;       ///< themed icon name, or an absolute path (bundles: the PNG extracted from the .icns)
    std::string exec;
    Origin origin = Origin::Package;
    std::string package;    ///< owning package (Package origin), Flatpak application id, or ""
    std::string version;
    std::uintmax_t size = 0;  ///< bytes; 0 when unknown
    std::time_t modified = 0; ///< install date when known, else the entry's modification time
    bool detailsLoaded = false;
};

/// Where things are. Defaults come from the environment; tests build their own.
struct Config {
    std::vector<std::string> dataDirs;  ///< XDG data directories, user one first; "<dir>/applications" is read
    std::vector<std::string> macDirs;   ///< folders with .app bundles
    std::string home;
    std::string cacheDir;               ///< where bundle icons are extracted
    /// When set, external programs (pacman, dpkg, flatpak, pkexec, gsettings...) are looked up ONLY in this directory.
    /// Empty = PATH. Used by the tests with fake programs.
    std::string binDir;
    std::string locale;                 ///< "es", "pt-br" ... for Name[xx]; defaults to $LANG
};
/// $XDG_DATA_HOME, $XDG_DATA_DIRS, ~/Applications, /Applications; PULSAR_FILES_APPS_BINDIR overrides binDir (tests).
Config defaultConfig();

// --- scanning (no external processes) ------------------------------------------------------------------------------------

/// Every launcher and bundle, sorted by name. Reads files only.
std::vector<AppInfo> scan(const Config& cfg);
/// Parses one desktop entry; nullopt when it is hidden, not an Application, or has no name.
std::optional<AppInfo> parseDesktopEntry(const std::string& path, const Config& cfg);
/// A ".app" bundle: Info.plist (XML or binary) name and version, the best PNG of its .icns written to cfg.cacheDir.
std::optional<AppInfo> readBundle(const std::string& bundlePath, const Config& cfg);

// Small parsers, public for the tests.
/// Top-level string values of an Info.plist, XML or "bplist00". Bounded: gives up on files over 8 MiB or malformed offsets.
std::map<std::string, std::string> parsePlist(const std::string& bytes);
/// The largest PNG embedded in an .icns file ("" when there is none).
std::string largestPngInIcns(const std::string& bytes);

// --- who owns it (external processes: call off the UI thread) --------------------------------------------------------------

/// Fills package, version, size and date for the entries, with one pacman/dpkg call for the owners and one for the details.
/// Flatpak entries ask `flatpak list`. Safe to call repeatedly.
void resolveDetails(std::vector<AppInfo>& apps, const Config& cfg);
/// Files the owning package installs ("" entries removed; directories dropped). Capped at `limit`.
std::vector<std::string> packageFiles(const AppInfo& app, const Config& cfg, std::size_t limit = 2000);

// --- protection and uninstall ---------------------------------------------------------------------------------------------

struct Protection {
    bool blocked = false;
    std::string reason;  ///< shown to the user when blocked
};
/// Whether this application may be removed from Files. Essential system packages, Pulsar OS itself and the desktop session are not.
Protection protection(const AppInfo& app);
/// Same test for a plain package name (used on the list of packages a removal would drag along).
Protection protectionForPackage(const std::string& package);

struct UninstallPlan {
    std::vector<std::string> argv;  ///< the command, empty when `trash` is set or on error
    bool trash = false;             ///< the item goes to the Trash (macOS bundles, user launchers) instead of a package manager
    std::string target;             ///< what is removed, for the dialog
    std::string error;              ///< non-empty: can't uninstall; shown instead of the dialog
    std::string verb;               ///< "pacman", "apt", "flatpak", "trash"
};
/// Builds the removal command. Does not run anything.
UninstallPlan planUninstall(const AppInfo& app, const Config& cfg);
/// Packages the removal would take with it (`pacman -Rnsp` / `apt-get -s remove`; nothing is removed). Empty on failure,
/// with `error` set. Flatpak and bundles return just their own name.
std::vector<std::string> removalPreview(const AppInfo& app, const Config& cfg, std::string* error);

struct RunResult {
    int status = -1;
    std::string output;
};
/// Runs argv (resolved through cfg.binDir when set) to completion with a timeout; stderr is merged into the output.
RunResult run(const std::vector<std::string>& argv, const Config& cfg, int timeoutSeconds = 600);
/// Whether `program` exists (in binDir or PATH).
bool haveProgram(const std::string& program, const Config& cfg);

// --- dock and AppInstall ---------------------------------------------------------------------------------------------

/// Adds `desktopId` to a gsettings string-array text ("['a.desktop', 'b.desktop']" or "@as []"); the same text when it is there.
std::string addToFavoritesText(const std::string& current, const std::string& desktopId);
/// org.gnome.shell favorite-apps: what the Pulsar Dock shows. Error text, or "" on success.
std::string addToDock(const AppInfo& app, const Config& cfg);

const char* originLabel(Origin o);  ///< English, for tr()

}  // namespace finder::apps
