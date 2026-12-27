#pragma once

// Applications folder, the Files side: the virtual location's listing, icons, context menu and the information,
// package-files and uninstall panels. The logic that doesn't draw is in appsfolder.hpp.

#include <uikit/uikit.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "appsfolder.hpp"
#include "file_model.hpp"

namespace finder::apps {

/// Where this process looks for applications. PULSAR_FILES_APPS_FIXTURE=<dir> (tests and screenshots) points everything at a
/// fake machine made by tests/make_apps_fixture.sh, including FAKE package-manager programs.
const Config& config();
/// True when uninstalling is allowed to run: always on a normal run, only with a fixture in demo mode (UIKIT_DEMO).
bool uninstallAllowed();

/// The apps as Files items (name, path = launcher or bundle, size, date). Scans on first use; details (package, version,
/// size) arrive later from a worker thread and `setOnChanged` fires.
std::vector<FileEntry> listEntries();
void invalidate();  ///< forget the scan: the next listEntries() reads the disk again
/// Only applications whose name (or package) contains `text`, case-insensitively; "" shows all.
void setFilter(const std::string& text);
void setOnChanged(std::function<void()> fn);
const AppInfo* infoFor(const std::string& path);
/// The application's icon for a grid cell `pixels` wide (device pixels); nullptr until/unless one exists.
std::shared_ptr<uikit::ImageData> iconFor(const std::string& path, float pixels);

/// What the folder needs from the window.
struct Hooks {
    std::function<uikit::WidgetHost*()> host;
    std::function<void(const std::string& title, const std::string& detail)> alert;
    std::function<void(const std::vector<std::string>& paths, std::function<void()> done)> trash;  ///< Files' own Move to Trash
    std::function<void(const std::string& folder, const std::string& select)> navigate;
    std::function<void()> reload;
    std::function<void(const std::string& text)> copyText;
    std::function<void()> refocus;
    bool demo = false;  ///< demo runs never start programs
};

class Controller {
public:
    explicit Controller(Hooks hooks) : m_h(std::move(hooks)) {}
    void open(const std::string& path);
    void showInfo(const std::string& path);
    void showPackageFiles(const std::string& path);
    void uninstall(const std::string& path);
    void addToDock(const std::string& path);
    void findMore();
    std::vector<uikit::MenuItem> itemMenu(const std::vector<std::string>& paths);
    std::vector<uikit::MenuItem> backgroundMenu();

private:
    Hooks m_h;
};

}  // namespace finder::apps
