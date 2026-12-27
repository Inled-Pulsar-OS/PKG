#include "appsfolder_ui.hpp"

#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

#include <uikit/i18n.hpp>

#include "applications.hpp"
#include "file_panels.hpp"
#include "panels.hpp"

namespace fs = std::filesystem;
using namespace uikit;
using uikit::i18n::tr;

namespace finder::apps {

namespace {

std::mutex g_mutex;
std::vector<AppInfo> g_apps;
bool g_scanned = false;
bool g_detailsStarted = false;
int g_generation = 0;
std::function<void()> g_onChanged;
std::string g_filter;

}  // namespace

const Config& config() {
    static const Config cfg = [] {
        Config c = defaultConfig();
        if (const char* fx = std::getenv("PULSAR_FILES_APPS_FIXTURE"); fx && *fx) {
            const std::string f = fx;
            c.home = f + "/home";
            c.dataDirs = {f + "/home/.local/share", f + "/share", f + "/share/flatpak/exports/share"};
            c.macDirs = {f + "/home/Applications", f + "/mac"};
            c.cacheDir = f + "/cache";
            c.binDir = f + "/bin";
        }
        return c;
    }();
    return cfg;
}

bool uninstallAllowed() { return !std::getenv("UIKIT_DEMO") || !config().binDir.empty(); }

void setFilter(const std::string& text) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_filter = text;
}

void setOnChanged(std::function<void()> fn) { g_onChanged = std::move(fn); }

void invalidate() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_scanned = false;
    g_detailsStarted = false;
    ++g_generation;
}

static void startDetails() {
    // Called with the mutex held.
    if (g_detailsStarted) return;
    g_detailsStarted = true;
    std::vector<AppInfo> copy = g_apps;
    const int generation = g_generation;
    std::thread([copy = std::move(copy), generation]() mutable {
        resolveDetails(copy, config());
        App::current().post([copy = std::move(copy), generation] {
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                if (generation != g_generation) return;
                for (auto& a : g_apps)
                    for (const auto& c : copy)
                        if (c.path == a.path) { a = c; break; }
            }
            if (g_onChanged) g_onChanged();
        });
    }).detach();
}

std::vector<FileEntry> listEntries() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_scanned) {
        g_apps = scan(config());
        g_scanned = true;
        g_detailsStarted = false;
        startDetails();
    }
    std::vector<FileEntry> out;
    auto lower = [](std::string v) { std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return std::tolower(c); }); return v; };
    const std::string needle = lower(g_filter);
    for (const auto& a : g_apps) {
        if (!needle.empty() && lower(a.name).find(needle) == std::string::npos && lower(a.package).find(needle) == std::string::npos) continue;
        FileEntry e;
        e.name = a.name;
        e.path = a.path;
        e.kind = FileKind::Executable;
        e.isDir = false;
        e.size = static_cast<std::uintmax_t>(a.size);
        e.modified = a.modified;
        e.created = a.modified;
        e.mode = 0555;
        out.push_back(std::move(e));
    }
    return out;
}

const AppInfo* infoFor(const std::string& path) {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const auto& a : g_apps)
        if (a.path == path) return &a;  // stable until invalidate(): the vector isn't resized between scans
    return nullptr;
}

std::shared_ptr<ImageData> iconFor(const std::string& path, float /*pixels*/) {
    static std::map<std::string, std::shared_ptr<ImageData>> cache;
    if (auto it = cache.find(path); it != cache.end()) return it->second;
    const AppInfo* a = infoFor(path);
    if (!a) return nullptr;
    std::shared_ptr<ImageData> image;
    if (!a->icon.empty() && a->icon[0] == '/') image = ImageData::load(a->icon, 256);
    else image = applicationIconImage(a->icon, 256);
    if (!image) image = applicationIconImage("application-x-executable", 256);
    if (image || a->detailsLoaded) cache[path] = image;  // keep asking only while the entry may still change
    return image;
}

// --- panels ------------------------------------------------------------------------------------------------------------

namespace {

std::string originText(const AppInfo& a) {
    switch (a.origin) {
        case Origin::Package: return tr("System package");
        case Origin::Flatpak: return tr("Flatpak");
        case Origin::User: return tr("Your launcher");
        case Origin::MacBundle: return tr("macOS application");
    }
    return {};
}

Element infoRow(const std::string& key, const std::string& value) {
    auto k = Label(key).font(TextStyle::Subheadline).secondary().width(96).textAlign(TextAlign::Trailing);
    auto v = Label(value).verbatim().font(TextStyle::Subheadline).maxWidth(280).lineLimit(3);
    return HStack({k, v}).spacing(10).align(Alignment::TopLeading);
}

/// A panel with a stack of content and nothing else: shown, dismissed by Escape or its own buttons.
class SimplePanel : public CenteredPanel {
public:
    explicit SimplePanel(const Element& content, std::function<void()> onClose) : CenteredPanel(Material::Popover), m_onClose(std::move(onClose)) {
        setPadding(Insets(22, 24, 20, 24));
        addChild(content.widget());
    }
    bool onKeyDown(const KeyEvent& e) override {
        if (e.key == Key::Escape || e.key == Key::Enter) { close(); return true; }
        return false;
    }
    void close() {
        auto keep = shared_from_this();
        dismiss();
        if (m_onClose) m_onClose();
    }
    void drawPanel(Painter& p) override { paintChildren(p); }

private:
    std::function<void()> m_onClose;
};

}  // namespace

void Controller::open(const std::string& path) {
    const AppInfo* a = infoFor(path);
    if (!a) return;
    if (m_h.demo) return;  // demo runs never start programs
    std::string error;
    bool ok = false;
    if (a->origin == Origin::MacBundle) {
        ok = spawnDetachedProcess({"pulsar-appexec", a->path}, &error);
    } else if (!(ok = spawnDetachedProcess({"gio", "launch", a->path}, &error))) {
        ok = launchApplication(a->desktopId, {}, &error);
    }
    if (!ok && m_h.alert) m_h.alert(tr("Cannot open") + " “" + a->name + "”", error.empty() ? tr("The application could not be started.") : error);
}

void Controller::showInfo(const std::string& path) {
    const AppInfo* ai = infoFor(path);
    if (!ai || !m_h.host || !m_h.host()) return;
    const AppInfo a = *ai;
    const auto icon = iconFor(path, 128);
    auto canvas = Canvas([icon](Painter& p, const Rect& r) {
        if (icon && icon->width() > 0) p.drawImage(r, *icon);
    });
    canvas.frame(64, 64);
    std::vector<Element> rows;
    rows.emplace_back(infoRow(tr("Kind"), originText(a)));
    if (!a.version.empty()) rows.emplace_back(infoRow(tr("Version"), a.version));
    if (!a.package.empty()) rows.emplace_back(infoRow(a.origin == Origin::Package ? tr("Package") : a.origin == Origin::Flatpak ? tr("Flatpak ID") : tr("Identifier"), a.package));
    if (a.size) rows.emplace_back(infoRow(tr("Size"), formatSize(a.size)));
    if (a.modified) rows.emplace_back(infoRow(a.origin == Origin::Package || a.origin == Origin::Flatpak ? tr("Installed") : tr("Modified"), formatDate(a.modified)));
    rows.emplace_back(infoRow(tr("Where"), a.path));
    if (!a.comment.empty() && a.origin != Origin::MacBundle) rows.emplace_back(infoRow(tr("Description"), a.comment));
    const Protection prot = protection(a);
    if (prot.blocked) rows.emplace_back(infoRow(tr("Protected"), prot.reason));
    auto holder = std::make_shared<std::weak_ptr<SimplePanel>>();
    auto closePanel = [holder] { if (auto pnl = holder->lock()) pnl->close(); };
    std::vector<Element> buttons;
    buttons.emplace_back(Button(tr("Open")).onClick([this, path, closePanel] { closePanel(); open(path); }));
    buttons.emplace_back(Button(a.origin == Origin::Package ? tr("Package Files…") : tr("Show in Folder")).onClick([this, path, a, closePanel] {
        if (a.origin == Origin::Package) showPackageFiles(path);
        else { closePanel(); if (m_h.navigate) m_h.navigate(fs::path(a.path).parent_path().string(), a.path); }
    }));
    buttons.emplace_back(Button(tr("Done")).style(ButtonStyle::Prominent).onClick(closePanel));
    auto title = Label(a.name).verbatim().font(TextStyle::Title3).maxWidth(380);
    auto head = HStack({canvas, VStack({title, Label(originText(a)).font(TextStyle::Subheadline).secondary()}).spacing(5).align(Alignment::TopLeading)}).spacing(14).align(Alignment::Leading);
    auto body = VStack(rows).spacing(6).align(Alignment::TopLeading);
    auto content = VStack({head, Divider(), body, Spacer(6), HStack(buttons).spacing(8)}).spacing(12).align(Alignment::TopLeading);
    content.width(440);
    auto panel = std::make_shared<SimplePanel>(content, [this] { if (m_h.refocus) m_h.refocus(); });
    *holder = panel;
    panel->present(*m_h.host());
}

void Controller::showPackageFiles(const std::string& path) {
    const AppInfo* ai = infoFor(path);
    if (!ai || !m_h.host || !m_h.host()) return;
    const AppInfo a = *ai;
    std::thread([this, a] {
        const auto files = packageFiles(a, config());
        App::current().post([this, a, files] {
            if (!m_h.host || !m_h.host()) return;
            std::string text;
            for (const auto& f : files) text += f + "\n";
            if (text.empty()) text = tr("No files were listed for this package.");
            auto list = Label(text).verbatim().font(TextStyle::Caption).lineLimit(0).maxWidth(520);
            auto scroll = ScrollView(list);
            scroll.height(300).width(540);
            auto holder = std::make_shared<std::weak_ptr<SimplePanel>>();
            auto done = Button(tr("Done")).style(ButtonStyle::Prominent).onClick([holder] { if (auto pnl = holder->lock()) pnl->close(); });
            const std::string head = a.package.empty() ? a.name : a.package;
            auto content = VStack({Label(tr("Files of") + " “" + head + "”").verbatim().font(TextStyle::Headline), Label(std::to_string(files.size()) + " " + tr("files")).verbatim().font(TextStyle::Subheadline).secondary(), scroll, done})
                               .spacing(10).align(Alignment::TopLeading);
            auto panel = std::make_shared<SimplePanel>(content, [this] { if (m_h.refocus) m_h.refocus(); });
            *holder = panel;
            panel->present(*m_h.host());
        });
    }).detach();
}

void Controller::addToDock(const std::string& path) {
    const AppInfo* a = infoFor(path);
    if (!a) return;
    const AppInfo copy = *a;
    std::thread([this, copy] {
        const std::string error = finder::apps::addToDock(copy, config());
        App::current().post([this, copy, error] {
            if (!error.empty() && m_h.alert) m_h.alert(tr("Cannot add to the Dock"), error);
        });
    }).detach();
}

void Controller::findMore() {
    if (m_h.demo) return;
    std::string error;
    if (!spawnDetachedProcess({"gio", "launch", "/usr/share/applications/es.inled.AppInstall.desktop"}, &error) &&
        !spawnDetachedProcess({"appinstall-gui"}, &error) && m_h.alert)
        m_h.alert(tr("AppInstall is not installed"), tr("AppInstall is the store where you can find and install more applications."));
}

void Controller::uninstall(const std::string& path) {
    const AppInfo* ai = infoFor(path);
    if (!ai || !m_h.host || !m_h.host()) return;
    const AppInfo a = *ai;
    const UninstallPlan plan = planUninstall(a, config());
    if (!plan.error.empty()) {
        if (m_h.alert) m_h.alert("“" + a.name + "” " + tr("can't be uninstalled"), plan.error);
        return;
    }
    if (!uninstallAllowed()) {
        if (m_h.alert) m_h.alert(tr("Uninstalling is off in demo runs"), tr("Demo runs only remove things through the fake test programs."));
        return;
    }
    // What would go with it: asked of the package manager in print-only mode, off the UI thread.
    std::thread([this, a, plan] {
        std::string error;
        const std::vector<std::string> pkgs = removalPreview(a, config(), &error);
        App::current().post([this, a, plan, pkgs, error] {
            if (!m_h.host || !m_h.host()) return;
            auto alert = [&](const std::string& t, const std::string& d) { if (m_h.alert) m_h.alert(t, d); };
            if (a.origin == Origin::Package && pkgs.empty()) {
                alert(tr("Cannot uninstall"), error.empty() ? tr("The package manager could not tell what removing this would affect.") : error);
                return;
            }
            std::string extra;
            for (const auto& p : pkgs) {
                if (p == a.package) continue;
                if (protectionForPackage(p).blocked) {
                    alert(tr("Cannot uninstall"), tr("Removing this application would also remove") + " “" + p + "”. " + protectionForPackage(p).reason);
                    return;
                }
                extra += (extra.empty() ? "" : ", ") + p;
            }
            std::string detail;
            if (plan.trash) detail = tr("It will be moved to the Trash.");
            else if (a.origin == Origin::Flatpak) detail = tr("The Flatpak application and its programs will be removed. Your data stays in ~/.var/app.");
            else {
                detail = tr("This removes the package") + " “" + a.package + "”";
                if (!extra.empty()) detail += " " + tr("and these packages that only it needed:") + " " + extra;
                detail += ". " + tr("You will be asked for your password.");
            }
            auto confirm = std::make_shared<AlertView>(
                tr("Uninstall") + " “" + a.name + "”?", detail,
                std::vector<AlertButton>{{tr("Cancel"), [this] { if (m_h.refocus) m_h.refocus(); }},
                                         {tr("Uninstall"), [this, a, plan] {
                                              auto finish = [this, a](bool ok, const std::string& output) {
                                                  invalidate();
                                                  if (m_h.reload) m_h.reload();
                                                  if (!ok && m_h.alert) m_h.alert(tr("Cannot uninstall") + " “" + a.name + "”", output.empty() ? tr("The removal failed.") : output);
                                                  if (m_h.refocus) m_h.refocus();
                                              };
                                              if (plan.trash) {
                                                  std::error_code ec;
                                                  const bool writable = ::access(fs::path(a.path).parent_path().c_str(), W_OK) == 0;
                                                  if (writable && m_h.trash) {
                                                      m_h.trash({a.path}, [finish] { finish(true, {}); });
                                                  } else if (a.origin == Origin::MacBundle && a.path.ends_with(".app") && a.path.rfind("/Applications/", 0) == 0) {
                                                      std::thread([this, a, finish] {
                                                          const RunResult r = run({"pkexec", "rm", "-rf", "--", a.path}, config());
                                                          App::current().post([finish, r] { finish(r.status == 0, r.status == 126 || r.status == 127 ? tr("Cancelled, or you are not allowed to do this.") : r.output); });
                                                      }).detach();
                                                  } else {
                                                      finish(false, tr("You don't have permission to remove this."));
                                                  }
                                                  return;
                                              }
                                              std::thread([this, plan, finish] {
                                                  const RunResult r = run(plan.argv, config(), 900);
                                                  App::current().post([finish, r] {
                                                      std::string out = r.output;
                                                      if (out.size() > 600) out = out.substr(out.size() - 600);
                                                      finish(r.status == 0, r.status == 126 || r.status == 127 ? tr("Cancelled, or you are not allowed to do this.") : out);
                                                  });
                                              }).detach();
                                          }, ButtonStyle::Destructive}},
                true);
            confirm->show(*m_h.host());
        });
    }).detach();
}

std::vector<MenuItem> Controller::itemMenu(const std::vector<std::string>& paths) {
    std::vector<MenuItem> items;
    if (paths.empty()) return items;
    const std::string first = paths.front();
    const AppInfo* a = infoFor(first);
    if (!a) return items;
    const bool single = paths.size() == 1;
    items.push_back(MenuItem(tr("Open"), [this, paths] { for (const auto& p : paths) open(p); }).withIcon(Icon::ArrowUpRight));
    items.push_back(MenuItem::separator());
    items.push_back(MenuItem(tr("Get Info"), [this, first] { showInfo(first); }).withIcon(Icon::Info).withShortcut("Ctrl+I").disabled(!single));
    if (a->origin == Origin::Package)
        items.push_back(MenuItem(tr("Show Package Files"), [this, first] { showPackageFiles(first); }).withIcon(Icon::Library).disabled(!single));
    items.push_back(MenuItem(tr("Show in Folder"), [this, a = *a] { if (m_h.navigate) m_h.navigate(fs::path(a.path).parent_path().string(), a.path); }).withIcon(Icon::Folder).disabled(!single));
    items.push_back(MenuItem(tr("Add to Dock"), [this, first] { addToDock(first); }).withIcon(Icon::Dock).disabled(!single || a->desktopId.empty()));
    items.push_back(MenuItem(tr("Copy Path"), [this, p = a->path] { if (m_h.copyText) m_h.copyText(p); }).withIcon(Icon::DocOnDoc).disabled(!single));
    items.push_back(MenuItem::separator());
    const Protection prot = protection(*a);
    items.push_back(MenuItem(prot.blocked ? tr("Uninstall… (protected)") : tr("Uninstall…"), [this, first] { uninstall(first); }).withIcon(Icon::Trash).asDestructive().disabled(!single));
    return items;
}

std::vector<MenuItem> Controller::backgroundMenu() {
    std::vector<MenuItem> items;
    items.push_back(MenuItem(tr("Find More in AppInstall"), [this] { findMore(); }).withIcon(Icon::Library));
    items.push_back(MenuItem(tr("Refresh"), [this] { invalidate(); if (m_h.reload) m_h.reload(); }).withIcon(Icon::Repeat));
    return items;
}

}  // namespace finder::apps
