#include "file_panels.hpp"

#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "applications.hpp"
#include "file_icons.hpp"
#include <uikit/i18n.hpp>

namespace fs = std::filesystem;
using namespace uikit;
using uikit::i18n::tr;

namespace {

float textWidth(const std::string& text, const Font& font) {
    Label probe(text);
    probe.font(font);
    return probe.node()->naturalWidth();
}

}  // namespace

namespace finder {

namespace {

constexpr float kPad = 12;          // panel padding
constexpr float kRowHeight = 30;    // one application
constexpr float kIconSize = 20;
constexpr float kHeaderHeight = 22;
constexpr float kFooterHeight = 62;  // checkbox row + button row
constexpr float kMaxListHeight = 7 * kRowHeight;
constexpr float kWheelRow = 44;     // points per wheel notch
constexpr float kContentWidth = 336;

// --- application icons ----------------------------------------------------------------------------------

/// Themed SVG icons of applications, decoded once (a 20 pt row never needs more than 64 pixels). The desktop's
/// icon theme comes from GSettings; hicolor and Adwaita are always searched. Empty when there's no vector icon.
std::shared_ptr<ImageData> iconForThemeNameImpl(const std::string& name, int maxPx = 64) {
    static std::map<std::string, std::shared_ptr<ImageData>> cache;
    if (name.empty() || name.find('/') != std::string::npos) return nullptr;
    const std::string cacheKey = maxPx == 64 ? name : name + "@" + std::to_string(maxPx);
    if (auto it = cache.find(cacheKey); it != cache.end()) return it->second;
    std::vector<std::string> roots;
    if (const char* home = std::getenv("XDG_DATA_HOME"); home && *home) {
        roots.push_back(std::string(home) + "/icons");
    } else {
        roots.push_back(homeDirectory() + "/.local/share/icons");
    }
    const char* system = std::getenv("XDG_DATA_DIRS");
    std::stringstream ss(system && *system ? system : "/usr/local/share/:/usr/share/");
    std::string dir;
    while (std::getline(ss, dir, ':')) {
        if (!dir.empty()) roots.push_back(dir + "/icons");
    }
    static std::string theme;
    static bool themeChecked = false;
    // GSettings is the only record of the desktop's icon theme when the environment doesn't say.
    if (!themeChecked && !std::getenv("UIKIT_DEMO")) {
        themeChecked = true;
        if (FILE* pipe = ::popen("gsettings get org.gnome.desktop.interface icon-theme 2>/dev/null", "r")) {
            char buf[256] = {};
            if (std::fgets(buf, sizeof buf, pipe)) {
                std::string value(buf);
                while (!value.empty() && (value.back() == '\n' || value.back() == '\r')) value.pop_back();
                if (value.size() >= 2 && value.front() == '\'' && value.back() == '\'') value = value.substr(1, value.size() - 2);
                if (!value.empty() && value.find('/') == std::string::npos && value.find(' ') == std::string::npos) theme = value;
            }
            ::pclose(pipe);
        }
    }
    // Theme first, then the fallbacks every icon theme inherits from.
    std::vector<std::string> themes;
    if (!theme.empty()) themes.push_back(theme);
    for (const char* fallback : {"hicolor", "Adwaita"}) {
        if (std::find(themes.begin(), themes.end(), fallback) == themes.end()) themes.emplace_back(fallback);
    }
    // Raster sizes first: the decoder reads PNG, not the SVG most themes ship in scalable/.
    const char* sizes[] = {"256x256/apps", "128x128/apps", "64x64/apps", "48x48/apps", "32x32/apps", "scalable/apps"};
    const char* suffixes[] = {".png", ".svg", ".xpm"};
    std::shared_ptr<ImageData> image;
    for (const auto& t : themes) {
        for (const auto& root : roots) {
            for (const char* size : sizes) {
                for (const char* suffix : suffixes) {
                    const std::string path = root + "/" + t + "/" + size + "/" + name + suffix;
                    if (::access(path.c_str(), R_OK) != 0) continue;
                    image = ImageData::load(path, maxPx);
                    if (image) break;
                }
                if (image) break;
            }
            // Legacy: /usr/share/pixmaps/<name>.png, still where several entries point.
            if (!image) {
                for (const auto& iconsRoot : roots) {
                    const std::string base = iconsRoot.substr(0, iconsRoot.size() - std::strlen("/icons"));
                    for (const char* suffix : suffixes) {
                        const std::string path = base + "/pixmaps/" + name + suffix;
                        if (::access(path.c_str(), R_OK) != 0) continue;
                        image = ImageData::load(path, maxPx);
                        if (image) break;
                    }
                    if (image) break;
                }
            }
            if (image) break;
        }
        if (image) break;
    }
    cache[cacheKey] = image;
    return image;
}

/// The theme's icon, or a generic application mark coloured from the name so entries stay distinguishable.
void drawApplicationIcon(Painter& p, const Rect& r, const std::string& id, const std::shared_ptr<ImageData>& image) {
    if (image && image->width() > 0) {
        p.drawImage(r, *image);
        return;
    }
    const Theme& t = theme();
    const float d = std::min(r.width, r.height);
    const Rect box{r.center().x - d * 0.5f, r.center().y - d * 0.5f, d, d};
    uint32_t hash = 2166136261u;
    for (unsigned char c : id) hash = (hash ^ c) * 16777619u;
    const Color base = t.isDark() ? t.colors.secondaryFill.mix(t.colors.accent, static_cast<float>(hash % 100) / 250.0f)
                                  : t.colors.tertiaryFill.mix(t.colors.accent, 0.25f + static_cast<float>(hash % 100) / 400.0f);
    p.fillRoundedRect(box, d * 0.24f, base);
    p.drawIcon(Icon::Square, box.inset(d * 0.3f), t.colors.secondaryLabel.withAlpha(0.7f), 1.2f);
}

// --- permissions ----------------------------------------------------------------------------------------

enum class Access : std::uint8_t { None, ReadOnly, ReadWrite };

Access accessFor(unsigned mode, int who) {
    const unsigned read = 1u << (8 - who * 3);
    const unsigned write = 1u << (7 - who * 3);
    if ((mode & (read | write)) == (read | write)) return Access::ReadWrite;
    return (mode & read) ? Access::ReadOnly : Access::None;
}

unsigned modeWith(unsigned mode, int who, Access access) {
    const unsigned read = 1u << (8 - who * 3);
    const unsigned write = 1u << (7 - who * 3);
    mode &= ~(read | write);
    if (access != Access::None) mode |= read;
    if (access == Access::ReadWrite) mode |= write;
    return mode;
}

/// "rwxr-xr-x", with setuid/setgid/sticky as s/S and t/T where ls shows them.
std::string lsPermissions(unsigned mode, bool dir) {
    std::string s = dir ? "d" : "-";
    const char* rwx = "rwx";
    for (int i = 8; i >= 0; --i) s.push_back((mode & (1u << i)) ? rwx[(8 - i) % 3] : '-');
    for (int bit = 0; bit < 3; ++bit) {
        if (!(mode & (1u << (11 - bit)))) continue;
        const size_t at = 3 + static_cast<size_t>(2 - bit) * 3;
        s[at] = s[at] == 'x' ? (bit == 0 ? 't' : 's') : (bit == 0 ? 'T' : 'S');
    }
    return s;
}

std::string userLabel(uid_t uid) {
    const std::string id = std::to_string(uid);
    if (const auto* pw = ::getpwuid(uid)) return std::string(pw->pw_name) + " (" + id + ")";
    return id;
}

std::string groupLabel(gid_t gid) {
    const std::string id = std::to_string(gid);
    if (const auto* gr = ::getgrgid(gid)) return std::string(gr->gr_name) + " (" + id + ")";
    return id;
}

/// chmod and translate the usual failures into something the user can act on.
std::string applyMode(const std::string& path, unsigned mode) {
    if (::chmod(path.c_str(), static_cast<mode_t>(mode & 07777)) == 0) return {};
    switch (errno) {
        case EPERM: return tr("Only the owner can change permissions of this item.");
        case EROFS: return tr("This volume is read-only, permissions cannot be changed.");
        case ENOENT: return tr("The item no longer exists.");
        case EACCES: return tr("Permission denied to change permissions.");
        default: return tr("Cannot change permissions:") + " " + std::strerror(errno) + ".";
    }
}

void showError(WidgetHost& host, const std::string& message) {
    auto alert = std::make_shared<AlertView>(tr("Cannot complete this operation."), message,
                                             std::vector<AlertButton>{{tr("OK"), {}, ButtonStyle::Prominent}}, true);
    alert->show(host);
}

}  // namespace

std::shared_ptr<ImageData> applicationIconImage(const std::string& iconName, int maxPx) { return iconForThemeNameImpl(iconName, maxPx); }

// --- applications ----------------------------------------------------------------------------------------

std::vector<AppChoice> applicationChoices(const FileEntry& entry) {
    std::vector<AppChoice> out;
    for (const auto& id : applicationsFor(entry.path)) {
        if (id.empty()) continue;
        out.push_back({id, applicationDisplayName(id), applicationIcon(id), id == defaultApplicationId(entry.path)});
    }
    // Then, like GNOME's chooser, everything else that can open a file (browsers, editors, ...).
    for (const auto& id : otherApplicationsFor(entry.path)) {
        if (id.empty()) continue;
        out.push_back({id, applicationDisplayName(id), applicationIcon(id), false, false});
    }
    return out;
}

std::string permissionsProblem(const FileEntry& entry) {
    struct statvfs st {};
    if (::statvfs(parentPath(entry.path).c_str(), &st) == 0 && (st.f_flag & ST_RDONLY) != 0)
        return tr("This volume is read-only, permissions cannot be changed.");
    return {};
}

std::string openEntryWith(const FileEntry& entry, const std::string& id) {
    if (std::getenv("UIKIT_DEMO")) return {};  // demo runs never start other programs
    if (isInTrash(entry.path)) return "“" + entry.name + "” " + tr("is in the Trash. Please restore it first.");
    std::string error;
    if (!launchApplication(id, entry.path, &error)) {
        return error.empty() ? tr("Cannot start") + " “" + applicationDisplayName(id) + "”." : error;
    }
    return {};
}

std::string rememberProblem(const FileEntry& entry, const std::string& id) {
    if (isInTrash(entry.path)) return tr("Items in Trash cannot be set as default.");
    return defaultApplicationProblem(entry.path, id);
}

std::string rememberApplication(const FileEntry& entry, const std::string& id) {
    if (isInTrash(entry.path)) return tr("Items in Trash cannot be set as default.");
    if (!setDefaultApplication(entry.path, id)) return tr("Cannot write choice to mimeapps.list.");
    return {};
}

// --- OpenWithPanel ---------------------------------------------------------------------------------------

OpenWithPanel::OpenWithPanel(FileEntry entry, std::function<void()> onDone)
    : CenteredPanel(Material::Popover), m_entry(std::move(entry)), m_onDone(std::move(onDone)) {
    setPadding(Insets(kPad, kPad, kPad, kPad));
    if (!m_entry.path.empty()) m_choices = applicationChoices(m_entry);
    for (const auto& choice : m_choices) {
        m_icons.push_back(iconForThemeNameImpl(choice.icon));
        if (choice.current && m_selected.empty()) m_selected = choice.id;
    }
    // Only a recommended application is preselected; with none, the user picks one (OK stays disabled).
    if (m_selected.empty()) {
        for (const auto& choice : m_choices) {
            if (choice.recommended) {
                m_selected = choice.id;
                break;
            }
        }
    }
    const bool anyRecommended = std::any_of(m_choices.begin(), m_choices.end(), [](const AppChoice& c) { return c.recommended; });
    const bool anyOther = std::any_of(m_choices.begin(), m_choices.end(), [](const AppChoice& c) { return !c.recommended; });
    for (int pass = 0; pass < 2; ++pass) {
        const bool recommended = pass == 0;
        if (!(recommended ? anyRecommended : anyOther)) continue;
        if (anyRecommended && anyOther) m_rows.push_back({-1, recommended ? tr("Recommended Applications") : tr("Other Applications")});
        else if (!recommended) m_rows.push_back({-1, tr("Applications")});
        for (size_t i = 0; i < m_choices.size(); ++i) {
            if (m_choices[i].recommended == recommended) m_rows.push_back({static_cast<int>(i), {}});
        }
    }
}

bool OpenWithPanel::canRemember() const { return !m_entry.path.empty() && !m_entry.isDir && !isInTrash(m_entry.path); }

int OpenWithPanel::visibleRows() const { return std::max(1, static_cast<int>(m_rows.size())); }

float OpenWithPanel::listHeight() const { return std::min(kMaxListHeight, static_cast<float>(visibleRows()) * kRowHeight); }

float OpenWithPanel::footerY() const {
    const float base = canRemember() ? kFooterHeight : 0.0f;
    return frame().bottom() - kPad - base;
}

Size OpenWithPanel::measureContent(Size /*available*/) {
    const Theme& t = theme();
    const Font f = t.font(TextStyle::Body);
    Size window = host() ? host()->windowSize() : Size{1000, 700};
    float w = 260;
    for (const auto& choice : m_choices) w = std::max(w, 10 + kIconSize + 8 + textWidth(choice.name, f) + 30);
    if (canRemember()) w = std::max(w, 34 + textWidth(tr("Always open with this application"), f) + 12);
    w = std::min(w, window.width - 48);
    float h = kPad + kHeaderHeight + listHeight() + kPad;
    if (m_choices.empty()) h += 22;
    if (canRemember()) h += kFooterHeight;
    return {std::max(w, 220.0f), h};
}

Rect OpenWithPanel::rowRect(int index) const {
    return {frame().x + kPad, frame().y + kPad + kHeaderHeight + static_cast<float>(index) * kRowHeight - m_top,
            frame().width - kPad * 2, kRowHeight};
}

int OpenWithPanel::rowAt(Point p) const {
    for (int i = 0; i < static_cast<int>(m_rows.size()); ++i) {
        if (m_rows[static_cast<size_t>(i)].choice < 0) continue;
        const Rect row = rowRect(i);
        if (row.y < frame().y + kPad + kHeaderHeight || row.bottom() > frame().y + kPad + kHeaderHeight + listHeight()) continue;
        if (row.contains(p)) return m_rows[static_cast<size_t>(i)].choice;
    }
    return -1;
}

Rect OpenWithPanel::rememberBox() const {
    const float top = frame().bottom() - kPad - kFooterHeight;
    return {frame().x + kPad + 2, top + 8, 16, 16};
}

Rect OpenWithPanel::okRect() const { return {frame().right() - kPad - 84, frame().bottom() - kPad - 26, 84, 26}; }

Rect OpenWithPanel::cancelRect() const {
    const Rect ok = okRect();
    return {ok.x - 8 - 76, ok.y, 76, 26};
}

void OpenWithPanel::select(const std::string& id) {
    if (std::none_of(m_choices.begin(), m_choices.end(), [&](const AppChoice& c) { return c.id == id; })) return;
    m_selected = id;
    invalidate();
}

void OpenWithPanel::setRemember(bool on) {
    m_remember = on && canRemember();
    invalidate();
}

void OpenWithPanel::drawPanel(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const Rect r = frame();
    const Font titleFont = t.font(TextStyle::Subheadline).withWeight(FontWeight::Semibold);
    const std::string title = m_entry.path.empty() ? tr("Open With") : tr("Open With") + ": “" + m_entry.name + "”";
    p.drawText(truncateMiddle(p, title, titleFont, r.width - kPad * 2), {r.x + kPad, r.y + kPad, r.width - kPad * 2, kHeaderHeight},
               titleFont, c.label);

    const Rect list{r.x + kPad, r.y + kPad + kHeaderHeight, r.width - kPad * 2, listHeight()};
    p.pushClip(list);
    if (m_choices.empty()) {
        p.drawText(tr("No application found to open this item."), {list.x, list.y + 2, list.width, 20}, t.font(TextStyle::Body), c.secondaryLabel);
    }
    const Font f = t.font(TextStyle::Body);
    for (int ri = 0; ri < static_cast<int>(m_rows.size()); ++ri) {
        const Row& rowInfo = m_rows[static_cast<size_t>(ri)];
        const Rect row = rowRect(ri);
        if (rowInfo.choice < 0) {
            p.drawText(rowInfo.title, {row.x + 6, row.y + 6, row.width - 12, row.height - 6}, t.font(TextStyle::Caption).withWeight(FontWeight::Semibold),
                       c.secondaryLabel);
            continue;
        }
        const size_t i = static_cast<size_t>(rowInfo.choice);
        const bool sel = m_choices[i].id == m_selected;
        const bool hov = rowInfo.choice == m_hover;
        if (sel) p.fillRoundedRect(row.inset(0, 2), t.metrics.smallRadius + 1, c.accent);
        else if (hov) p.fillRoundedRect(row.inset(0, 2), t.metrics.smallRadius + 1, c.hover);
        const Color text = sel ? c.onAccent : c.label;
        const Rect icon{row.x + 6, row.center().y - kIconSize * 0.5f, kIconSize, kIconSize};
        drawApplicationIcon(p, icon, m_choices[i].id, m_icons[i]);
        p.drawText(m_choices[i].name, {icon.right() + 8, row.y, row.right() - icon.right() - 30, row.height}, f, text);
        if (m_choices[i].current) p.drawIcon(Icon::Checkmark, {row.right() - 20, row.center().y - 6, 12, 12}, sel ? c.onAccent : c.tertiaryLabel, 1.4f);
    }
    p.popClip();
    // Arrow hints for the rows beyond the visible ones.
    if (m_rows.size() > static_cast<size_t>(kMaxListHeight / kRowHeight)) {
        const bool more = listHeight() > 0 && m_top + listHeight() / kRowHeight < static_cast<float>(m_rows.size());
        if (m_top > 0.5f) p.drawIcon(Icon::ChevronUp, {list.center().x - 6, list.y - 2, 12, 12}, c.tertiaryLabel, 1.2f);
        if (more) p.drawIcon(Icon::ChevronDown, {list.center().x - 6, list.bottom() - 10, 12, 12}, c.tertiaryLabel, 1.2f);
    }
    if (!canRemember()) return;

    const float top = frame().bottom() - kPad - kFooterHeight;
    const float px = 1.0f / p.scale();
    p.fillRect({r.x + kPad, p.snap(top) - px, r.width - kPad * 2, px}, c.separator);
    const Rect box = rememberBox();
    const Rect boxRow{r.x + kPad, box.y - 8, r.width - kPad * 2, box.height + 16};
    // The buttons live on their own row below the checkbox, like macOS's sheet footers.
    if (m_hoverRemember) p.fillRoundedRect(boxRow, t.metrics.smallRadius, c.hover);
    p.fillRoundedRect(box, 4, m_remember ? c.accent : c.controlBackground, c.controlBorder, 0.5f);
    if (m_remember) p.drawIcon(Icon::Checkmark, box.inset(3), c.onAccent, 1.4f);
    p.drawText(tr("Always open with this application"), {box.right() + 8, boxRow.y, boxRow.width - 20, boxRow.height}, t.font(TextStyle::Body), c.label);

    const Font buttonFont = t.font(TextStyle::Body);
    const Rect cancel = cancelRect();
    p.fillRoundedRect(cancel, t.metrics.controlRadius, m_hoverCancel ? c.controlHover : c.control, c.controlBorder, 0.5f);
    p.drawText(tr("Cancel"), cancel, buttonFont, c.label, TextAlign::Center);
    const Rect ok = okRect();
    if (m_selected.empty()) {
        p.fillRoundedRect(ok, t.metrics.controlRadius, c.fill);
        p.drawText(tr("Open"), ok, buttonFont, c.tertiaryLabel, TextAlign::Center);
    } else {
        p.fillRoundedRect(ok, t.metrics.controlRadius, m_hoverOk ? c.accentHover : c.accent);
        p.drawText(tr("Open"), ok, buttonFont, c.onAccent, TextAlign::Center);
    }
}

bool OpenWithPanel::onPointerDown(const PointerEvent& e) {
    if (cancelRect().contains(e.position)) {
        close();
        return true;
    }
    if (!m_selected.empty() && okRect().contains(e.position)) {
        int index = 0;
        for (size_t i = 0; i < m_choices.size(); ++i) {
            if (m_choices[i].id == m_selected) index = static_cast<int>(i);
        }
        open(index);
        return true;
    }
    if (canRemember() && Rect{frame().x + kPad, rememberBox().y - 8,
                              frame().width - 2 * kPad, 32}.contains(e.position)) {
        m_remember = !m_remember;
        invalidate();
        return true;
    }
    const int row = rowAt(e.position);
    if (row < 0) return false;
    // A click only selects, so "Always open with this application" can still be ticked; a double click opens.
    m_selected = m_choices[static_cast<size_t>(row)].id;
    m_hover = row;
    invalidate();
    if (e.clickCount >= 2) open(row);
    return true;
}

void OpenWithPanel::onPointerMove(const PointerEvent& e) {
    const int row = rowAt(e.position);
    const bool remember = canRemember() && Rect{frame().x + kPad, rememberBox().y - 8,
                                                frame().width - 2 * kPad, 32}.contains(e.position);
    const bool ok = !m_selected.empty() && okRect().contains(e.position);
    const bool cancel = cancelRect().contains(e.position);
    if (row != m_hover || remember != m_hoverRemember || ok != m_hoverOk || cancel != m_hoverCancel) {
        m_hover = row;
        m_hoverRemember = remember;
        m_hoverOk = ok;
        m_hoverCancel = cancel;
        invalidate();
    }
}

void OpenWithPanel::onPointerUp(const PointerEvent& /*e*/) {}

void OpenWithPanel::onPointerLeave() {
    if (m_hover == -1 && !m_hoverRemember && !m_hoverOk && !m_hoverCancel) return;
    m_hover = -1;
    m_hoverRemember = m_hoverOk = m_hoverCancel = false;
    invalidate();
}

bool OpenWithPanel::onScroll(const ScrollEvent& e) {
    const float maxTop = std::max(0.0f, static_cast<float>(m_rows.size()) * kRowHeight - listHeight());
    const float next = std::clamp(m_top - e.delta.y * (kWheelRow / 60.0f), 0.0f, maxTop);
    if (next != m_top) {
        m_top = next;
        invalidate();
    }
    return true;
}

void OpenWithPanel::open(int index) {
    if (m_opening || index < 0 || index >= static_cast<int>(m_choices.size())) return;
    m_opening = true;
    m_selected = m_choices[static_cast<size_t>(index)].id;
    const std::string id = m_choices[static_cast<size_t>(index)].id;
    const bool remember = m_remember;
    std::string error;
    if (m_onOpen) error = m_onOpen(id, remember);
    auto keep = shared_from_this();  // the caller may drop the last outside reference from m_onDone
    if (!error.empty()) {
        m_opening = false;
        auto* shownHost = m_shownHost;
        close();
        if (shownHost) showError(*shownHost, error);
        return;
    }
    close();
}

void OpenWithPanel::close() {
    auto keep = shared_from_this();
    const bool shown = isShown();
    if (shown) dismiss();
    if (m_onDone && shown) m_onDone();
}

bool OpenWithPanel::onKeyDown(const KeyEvent& e) {
    if (e.key == Key::Escape) {
        close();
        return true;
    }
    if (e.key == Key::Enter) {
        for (size_t i = 0; i < m_choices.size(); ++i) {
            if (m_choices[i].id == m_selected) {
                open(static_cast<int>(i));
                break;
            }
        }
        return true;
    }
    if (e.key == Key::Up || e.key == Key::Down) {
        // Move the selection through the application rows (the headings are skipped).
        int at = -1;
        for (int ri = 0; ri < static_cast<int>(m_rows.size()); ++ri) {
            const int choice = m_rows[static_cast<size_t>(ri)].choice;
            if (choice >= 0 && m_choices[static_cast<size_t>(choice)].id == m_selected) at = ri;
        }
        const int step = e.key == Key::Down ? 1 : -1;
        for (int ri = at + step; ri >= 0 && ri < static_cast<int>(m_rows.size()); ri += step) {
            const int choice = m_rows[static_cast<size_t>(ri)].choice;
            if (choice < 0) continue;
            m_selected = m_choices[static_cast<size_t>(choice)].id;
            const float top = static_cast<float>(ri) * kRowHeight;
            if (top < m_top) m_top = top;
            if (top + kRowHeight > m_top + listHeight()) m_top = top + kRowHeight - listHeight();
            invalidate();
            break;
        }
        return true;
    }
    return false;
}

// --- Properties ------------------------------------------------------------------------------------------

namespace {

constexpr float kPropertyRow = 22;     // one row of the permission editor
constexpr float kMenuWidth = 168;    // the permission pop-up buttons

enum class Who : int { Owner, Group, Others };

std::string whoTitle(int who) { return who == 0 ? tr("Owner") : who == 1 ? tr("Group") : tr("Others"); }

std::string accessTitle(Access access) {
    switch (access) {
        case Access::ReadWrite: return tr("Read & Write");
        case Access::ReadOnly: return tr("Read Only");
        case Access::None: return tr("No Access");
    }
    return "";
}

/// `text` shortened with an ellipsis so it fits `maxWidth` (the painter does not clip, so long translations
/// used to spill out of their pop-up button).
std::string fitText(const Painter& p, const std::string& text, const Font& font, float maxWidth) {
    if (maxWidth <= 0 || p.measureText(text, font) <= maxWidth) return text;
    std::string cut = text;
    while (!cut.empty()) {
        // drop one whole UTF-8 character
        do { cut.pop_back(); } while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80);
        if (p.measureText(cut + "…", font) <= maxWidth) return cut + "…";
    }
    return "…";
}

/// "Key: Value" row; `trailing` stays at the far right.
Element propertyRow(std::string key, const Element& value, const Element& trailing = Spacer(0)) {
    return HStack({Label(std::move(key)).secondary().width(72).textAlign(TextAlign::Trailing), value, trailing})
        .spacing(8)
        .align(Alignment::Center);
}

/// The permission menus of the properties sheet. A change applies at once (chmod), reports a failure, and calls
/// `changed` after success so the browser can redraw the item with its new look.
class PermissionEditorView : public Widget {
public:
    PermissionEditorView(FileEntry entry, std::function<void()> changed) : m_entry(std::move(entry)), m_changed(std::move(changed)) {
        struct stat st {};
        if (::lstat(m_entry.path.c_str(), &st) == 0) m_mode = st.st_mode & 07777;
    }
    std::function<void(const std::string&)> onError;

    uikit::Size measureContent(uikit::Size available) override { return {available.width, (m_entry.isDir ? 3 : 4) * kPropertyRow}; }
    void draw(Painter& p) override {
        const Theme& t = theme();
        const auto& c = t.colors;
        const Font f = t.font(TextStyle::Body);
        for (int i = 0; i < 3; ++i) {
            const Rect row = rowRect(i);
            p.drawText(fitText(p, whoTitle(i), f, row.width - kMenuWidth - 12), {row.x, row.y, row.width - kMenuWidth - 8, row.height}, f, c.label);
            const Rect bezel = menuRect(i);
            p.fillRoundedRect(bezel, t.metrics.controlRadius, m_open == i ? c.controlPressed : m_hover == i ? c.controlHover : c.control,
                              c.controlBorder, 0.5f);
            const Rect textBox = bezel.inset(Insets(0, 0, 0, 26));
            p.drawText(fitText(p, accessTitle(accessFor(m_mode, i)), f, textBox.width - 8), textBox, f, c.label, TextAlign::Center);
            p.drawIcon(Icon::ChevronUpDown, {bezel.right() - 18, bezel.center().y - 5, 10, 10}, c.secondaryLabel, 1.3f);
        }
        if (!m_entry.isDir) {
            const Rect row = rowRect(3);
            p.drawText(fitText(p, tr("Allow executing file as program"), f, row.width - kMenuWidth - 12), {row.x, row.y, row.width - kMenuWidth - 8, row.height}, f, c.label);
            const Rect bezel = menuRect(3);
            p.fillRoundedRect(bezel, t.metrics.controlRadius, c.control, c.controlBorder, 0.5f);
            p.drawText(fitText(p, (m_mode & 0111) ? tr("Allowed (click to disable)") : tr("Not allowed (click to enable)"), f, bezel.width - 12),
                       bezel, f, c.label, TextAlign::Center);
        }
    }
    bool onPointerDown(const PointerEvent& e) override {
        if (!m_entry.isDir && rowRect(3).contains(e.position)) {
            std::string error = permissionsProblem(m_entry);
            struct stat st {};
            if (error.empty() && ::stat(m_entry.path.c_str(), &st) != 0)
                error = tr("Cannot read file permissions.");
            if (error.empty()) {
                const unsigned mode = (st.st_mode & 0111) ? (st.st_mode & 07777 & ~0111) : ((st.st_mode & 07777) | 0100);
                error = applyMode(m_entry.path, mode);
                if (error.empty()) {
                    m_mode = mode;
                    invalidate();
                    if (m_changed) m_changed();
                }
            }
            if (!error.empty() && onError) onError(error);
            return true;
        }
        for (int i = 0; i < 3; ++i) {
            if (!menuRect(i).contains(e.position)) continue;
            openMenu(i);
            return true;
        }
        return false;
    }
    void onPointerMove(const PointerEvent& e) override {
        int hover = -1;
        for (int i = 0; i < 3; ++i) {
            if (menuRect(i).contains(e.position)) hover = i;
        }
        if (hover == m_hover) return;
        m_hover = hover;
        invalidate();
    }
    void onPointerLeave() override {
        if (m_hover == -1) return;
        m_hover = -1;
        invalidate();
    }

    /// Sets the access for one class of user; returns the error, or "" when applied.
    std::string setAccess(int who, Access access);

private:
    Rect rowRect(int i) const { return {frame().x, frame().y + static_cast<float>(i) * kPropertyRow, frame().width, kPropertyRow}; }
    Rect menuRect(int i) const {
        const Rect row = rowRect(i);
        return {row.right() - kMenuWidth, row.y + 1, kMenuWidth, kPropertyRow - 3};
    }
    void openMenu(int who);

    FileEntry m_entry;
    std::function<void()> m_changed;
    unsigned m_mode = 0;
    int m_hover = -1;
    int m_open = -1;
    std::shared_ptr<MenuView> m_menu;
    std::shared_ptr<Widget> m_anchor;  // invisible: the menu's position under the pop-up button
};

std::string PermissionEditorView::setAccess(int who, Access access) {
    const unsigned mode = modeWith(m_mode, who, access);
    if (mode == m_mode) return {};
    if (const std::string problem = permissionsProblem(m_entry); !problem.empty()) return problem;
    if (const std::string error = applyMode(m_entry.path, mode); !error.empty()) return error;
    m_mode = mode;
    invalidate();
    if (m_changed) m_changed();
    return {};
}

void PermissionEditorView::openMenu(int who) {
    if (!host()) return;
    if (!m_menu) {
        m_menu = std::make_shared<MenuView>(std::vector<MenuItem>{});
        m_menu->setCentered(true);
        m_menu->setOnDismiss([this] {
            m_open = -1;
            invalidate();
        });
    }
    std::vector<MenuItem> items;
    for (Access access : {Access::ReadWrite, Access::ReadOnly, Access::None}) {
        items.push_back(MenuItem(accessTitle(access), [this, who, access] {
                            const std::string error = setAccess(who, access);
                            if (!error.empty() && onError) onError(error);
                        }).setChecked(accessFor(m_mode, who) == access));
    }
    m_menu->setItems(std::move(items));
    m_open = who;
    invalidate();
    // Anchor the menu to the pop-up button itself, not to the whole editor.
    if (!m_anchor) {
        m_anchor = std::make_shared<Widget>();
        addChild(m_anchor);
    }
    m_anchor->arrange(menuRect(who));
    m_menu->setGap(2);
    m_menu->setMinimumWidth(kMenuWidth);
    m_menu->showFrom(*m_anchor);
    host()->setFocus(m_menu.get(), false);
}

/// An invisible anchor: menus hang from a fake widget placed anywhere.
class AnchorView : public Widget {
public:
    uikit::Size measureContent(uikit::Size /*available*/) override { return {0, 0}; }
};

class RenamePanel : public CenteredPanel {
public:
    RenamePanel(FileEntry entry, std::function<bool(const std::string&)> rename)
        : CenteredPanel(Material::Popover), m_entry(std::move(entry)), m_rename(std::move(rename)) {
        setPadding(Insets(18));
        field.setText(m_entry.name);
        field.onSubmit([this](const std::string&) { save(); });
        auto cancel = Button(tr("Cancel")).onClick([this] { dismiss(); });
        auto saveButton = Button(tr("Rename")).style(ButtonStyle::Prominent).onClick([this] { save(); });
        addChild(VStack({Label(tr("Rename")).font(TextStyle::Headline), field,
                         HStack({Spacer(), cancel, saveButton}).spacing(8)})
                     .spacing(12)
                     .width(380)
                     .node());
    }

    void show(WidgetHost& host) {
        present(host);
        host.setFocus(field.node().get(), true);
        size_t stem = m_entry.isDir ? m_entry.name.size() : m_entry.name.rfind('.');
        if (stem == std::string::npos || stem == 0) stem = m_entry.name.size();
        field->moveCaret(0, false);
        field->moveCaret(stem, true);
    }

private:
    void save() {
        auto keep = shared_from_this();
        if (field.value() == m_entry.name) {
            dismiss();
        } else if (m_rename && m_rename(field.value())) {
            dismiss();
        }
    }

    FileEntry m_entry;
    std::function<bool(const std::string&)> m_rename;
    TextField field;
};

class PropertiesView : public CenteredPanel {
public:
    PropertiesView(FileEntry entry, Element appButton, std::function<void()> changed,
                   std::function<bool(const std::string&)> rename)
        : CenteredPanel(Material::Popover), m_entry(std::move(entry)), m_changed(std::move(changed)) {
        setPadding(Insets(20, 20, 18, 20));
        const FileEntry e = m_entry;
        // Header: the item's icon, its name and what kind of item it is.
        auto icon = std::make_shared<CanvasView>([e](Painter& p, const Rect& r) {
            IconStyle style;
            style.folderGlyph = e.isDir ? folderGlyphFor(e.path) : Icon::None;
            drawFileIcon(p, r, e, style);
        });
        icon->setFixedWidth(60);
        icon->setFixedHeight(60);
        m_name = Label(e.name).font(TextStyle::Headline).lineLimit(2).maxWidth(242);
        auto pencil = Button(Icon::Pencil).style(ButtonStyle::Borderless).tooltip(tr("Rename"));
        pencil.disabled(!rename || isInTrash(e.path));
        pencil.onClick([this, rename = std::move(rename)] {
            auto keep = shared_from_this();
            auto* host = m_shownHost;
            if (!host) return;
            auto panel = std::make_shared<RenamePanel>(m_entry, rename);
            dismiss();
            panel->show(*host);
        });
        auto subtitle = Label(kindDescription(e) + (e.isDir ? "" : " · " + formatSize(e.size))).secondary();
        m_sizeLabel = subtitle;
        auto header = HStack({HStack({Element(icon)}).frame(60, 60),
                              VStack({HStack({m_name, Spacer(), pencil}).spacing(4).align(Alignment::Center), subtitle})
                                  .spacing(2)})
                          .spacing(14)
                          .align(Alignment::Center);

        std::vector<Element> rows;
        rows.push_back(propertyRow(tr("Kind"), Label(kindLabel(e.kind)).font(TextStyle::Body)));
        rows.push_back(propertyRow(tr("Where"), Label(parentPath(e.path)).lineLimit(2)));
        if (e.isLink) {
            std::error_code ec;
            const std::string target = fs::read_symlink(e.path, ec).string();
            rows.push_back(propertyRow(tr("Original Item"), Label(target.empty() ? tr("(Unreadable)") : target).lineLimit(2)));
        }
        if (isInTrash(e.path)) {
            if (auto original = trashOriginalPath(e.path))
                rows.push_back(propertyRow(tr("Restore Location"), Label(parentPath(*original)).lineLimit(1)));
        }
        if (e.created > 0) rows.push_back(propertyRow(tr("Created"), Label(formatDate(e.created))));
        rows.push_back(propertyRow(tr("Modified"), Label(formatDate(e.modified))));
        struct stat st {};
        ::lstat(e.path.c_str(), &st);
        rows.push_back(propertyRow(tr("Owner"), Label(userLabel(st.st_uid))));
        rows.push_back(propertyRow(tr("Group"), Label(groupLabel(st.st_gid))));
        if (e.special != 0) {
            std::string flags;
            if (e.special & S_ISUID) flags += "setuid ";
            if (e.special & S_ISGID) flags += "setgid ";
            if (e.special & S_ISVTX) flags += "sticky ";
            flags.pop_back();
            rows.push_back(propertyRow(tr("Special Permissions"), Label(flags)));
        }
        rows.push_back(propertyRow(tr("Type"), Label(mimeTypeFor(e.path)).lineLimit(1)));
        const std::string appId = defaultApplicationId(e.path);
        rows.push_back(propertyRow(tr("Open With"), Label(appId.empty() ? tr("None") : applicationDisplayName(appId)).lineLimit(1), appButton));
        if (e.isDir) {
            m_sizeLabel = Label(tr("Calculating…")).secondary();
            rows.push_back(propertyRow(tr("Size"), m_sizeLabel));
        }
        auto rowsStack = VStack(rows).spacing(6);

        auto permissions = std::make_shared<PermissionEditorView>(e, [this] {
            struct stat current {};
            if (::lstat(m_entry.path.c_str(), &current) == 0)
                m_permissionReadout.setText(tr("Permissions:") + " " + lsPermissions(current.st_mode, m_entry.isDir));
            if (m_changed) m_changed();
        });
        permissions->onError = [this](const std::string& error) {
            if (m_shownHost) showError(*m_shownHost, error);
        };
        m_permissionReadout = Label(tr("Permissions:") + " " + lsPermissions(e.mode, e.isDir)).font(TextStyle::Caption).tertiary();
        auto permissionsTitle = HStack({Label(tr("Permissions")).font(TextStyle::Subheadline), Spacer(), m_permissionReadout}).spacing(8);
        auto permissionsBox = VStack({Element(permissionsTitle), Element(permissions)}).spacing(8);
        auto done = Button(tr("Done")).style(ButtonStyle::Prominent).onClick([this] {
            if (m_shown) dismiss();
        });
        auto buttons = HStack({Spacer(), done}).spacing(8);
        addChild(VStack({header.node(), Divider().node(), rowsStack.node(), Divider().node(), permissionsBox.node(),
                         Divider().node(), buttons.node()})
                     .spacing(12)
                     .width(380)
                     .node());
    }

    void setFolderSize(std::uintmax_t bytes, size_t items) {
        m_sizeLabel.setText(formatSize(bytes) + " (" + itemCount(items) + ")");
    }

protected:
    void drawPanel(Painter& p) override { paintChildren(p); }

private:
    FileEntry m_entry;
    std::function<void()> m_changed;
    Label m_name;
    Label m_sizeLabel;
    Label m_permissionReadout;
    std::shared_ptr<PermissionEditorView> m_permissions;
};

std::weak_ptr<PropertiesView> latestProperties;

}  // namespace

void presentProperties(WidgetHost& host, const FileEntry& entry, const Element& appButton,
                       std::function<void()> changed, std::function<bool(const std::string&)> rename) {
    auto panel = std::make_shared<PropertiesView>(entry, appButton, std::move(changed), std::move(rename));
    panel->present(host);
    // Only the newest sheet reports its size; an older one may still be fading out behind it.
    latestProperties = panel;
}

void closeProperties(WidgetHost& /*host*/) {
    if (auto panel = latestProperties.lock(); panel && panel->isShown()) panel->dismiss();
}

void setLatestFolderSize(std::uintmax_t bytes, size_t items) {
    if (auto panel = latestProperties.lock()) panel->setFolderSize(bytes, items);
}

}  // namespace finder
