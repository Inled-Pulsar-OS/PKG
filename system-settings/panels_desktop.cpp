// Appearance, Multitasking, Notifications, Search and Apps: almost entirely GSettings, plus GIO's
// application registry for default apps.
#include <gio/gdesktopappinfo.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <thread>

#include "glib_support.hpp"
#include "kconfig.hpp"
#include "panels.hpp"
#include "panels_shared.hpp"
#include "ui.hpp"

using namespace uikit;
namespace fs = std::filesystem;

namespace {

constexpr const char* kInterface = "org.gnome.desktop.interface";
constexpr const char* kBackground = "org.gnome.desktop.background";
constexpr const char* kMutter = "org.gnome.mutter";
constexpr const char* kWm = "org.gnome.desktop.wm.preferences";

std::string fileUri(const std::string& path) {
    char* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);
    std::string s = uri ? uri : "";
    g_free(uri);
    return s;
}

std::string extension(const std::string& path) { return ui::lower(fs::path(path).extension().string()); }

bool isImage(const std::string& path) {
    static const std::set<std::string> kExt = {".png", ".jpg", ".jpeg", ".webp", ".jxl", ".svg", ".bmp", ".gif", ".tif", ".tiff", ".avif", ".heic"};
    return kExt.contains(extension(path));
}

std::vector<std::string> dataDirs() {
    std::vector<std::string> dirs{g_get_user_data_dir()};
    for (const char* const* d = g_get_system_data_dirs(); *d; ++d) dirs.emplace_back(*d);
    return dirs;
}

// Appearance: style previews -------------------------------------------------------------------------

/// A miniature desktop in the given appearance: wallpaper wash, a window with a sidebar and content.
void drawStylePreview(Painter& p, const Rect& r, bool dark, Color accent) {
    const Theme t = Theme::make(dark ? Appearance::Dark : Appearance::Light, accent);
    const auto& c = t.colors;
    p.pushClip(r, 8);
    p.fillVerticalGradient(r, 8, accent.mix(dark ? Color::black() : Color::white(), dark ? 0.45f : 0.35f),
                           accent.mix(dark ? Color::black() : Color::white(), dark ? 0.7f : 0.1f));
    const Rect w{r.x + r.width * 0.12f, r.y + r.height * 0.16f, r.width * 0.76f, r.height * 0.68f};
    p.drawShadow(w, 5, Color::black(0.25f), 6, {0, 2});
    p.fillRoundedRect(w, 5, c.windowBackground, c.windowBorder, 0.5f);
    const Rect side{w.x + 3, w.y + 3, w.width * 0.3f, w.height - 6};
    p.fillRoundedRect(side, 3.5f, c.secondaryFill);
    const Color lights[] = {c.red, c.yellow, c.green};
    for (int i = 0; i < 3; ++i) p.fillCircle({side.x + 5 + static_cast<float>(i) * 5.5f, side.y + 5}, 1.8f, lights[i]);
    for (int i = 0; i < 3; ++i) {
        p.fillRoundedRect({side.x + 4, side.y + 13 + static_cast<float>(i) * 7, side.width - 8, 4}, 2,
                          i == 0 ? c.accent : c.fill);
    }
    const float cx = side.right() + 6;
    p.fillRoundedRect({cx, w.y + 8, w.right() - cx - 8, 5}, 2.5f, c.fill);
    p.fillRoundedRect({cx, w.y + 17, (w.right() - cx - 8) * 0.7f, 5}, 2.5f, c.fill);
    p.fillRoundedRect({w.right() - 28, w.bottom() - 14, 20, 8}, 4, c.accent);
    p.popClip();
    p.strokeRoundedRect(r, 8, c.separator, 1);
}

struct NamedColor {
    const char* id;
    const char* name;
    Color color;
};

// GNOME's accent palette (libadwaita); these are the values the desktop renders, not UI colours of ours.
const NamedColor kGnomeAccents[] = {
    {"blue", "Blue", Color::hex(0x3584e4)},     {"teal", "Teal", Color::hex(0x2190a4)},
    {"green", "Green", Color::hex(0x3a944a)},   {"yellow", "Yellow", Color::hex(0xc88800)},
    {"orange", "Orange", Color::hex(0xed5b00)}, {"red", "Red", Color::hex(0xe62d42)},
    {"pink", "Pink", Color::hex(0xd56199)},     {"purple", "Purple", Color::hex(0x9141ac)},
    {"slate", "Slate", Color::hex(0x6f8396)},
};

Color gnomeAccent(const gx::Key& key) {
    const std::string id = key.getString("blue");
    for (const auto& a : kGnomeAccents) {
        if (id == a.id) return a.color;
    }
    return kGnomeAccents[0].color;
}

Element styleSection() {
    gx::Key scheme(kInterface, "color-scheme");
    gx::Key accent(kInterface, "accent-color");

    auto styles = ui::ChoiceGrid(2, {150, 118}, 18, [accent](Painter& p, const Rect& cell, int i, bool selected, bool hovered) {
        const auto& c = theme().colors;
        const Rect preview{cell.x, cell.y, cell.width, cell.height - 22};
        drawStylePreview(p, preview, i == 1, accent ? gnomeAccent(accent) : c.accent);
        if (selected) p.strokeRoundedRect(preview.outset(3.5f), 11, c.accent, 3);
        else if (hovered) p.strokeRoundedRect(preview.outset(3.5f), 11, c.secondaryFill, 3);
        const Font f = theme().font(TextStyle::Subheadline).withWeight(selected ? FontWeight::Semibold : FontWeight::Regular);
        p.drawText(uikit::uiText(i == 0 ? "Default" : "Dark"), {cell.x, preview.bottom() + 5, cell.width, 16}, f,
                   selected ? c.label : c.secondaryLabel, TextAlign::Center);
    });
    styles.onChoose([scheme](int i) { scheme.setString(i == 1 ? "prefer-dark" : "default"); });
    ui::bindControl(scheme, styles, [weak = std::weak_ptr<ui::ChoiceGridView>(styles.node())](const gx::Key& k, bool) {
        if (auto grid = weak.lock()) grid->setSelected(k.getString() == "prefer-dark" ? 1 : 0);
    });

    std::vector<Element> rows{FormRow(HStack({Spacer(), styles, Spacer()}))};
    if (accent) {
        auto dots = ui::ChoiceGrid(9, {22, 22}, 12, [](Painter& p, const Rect& cell, int i, bool selected, bool hovered) {
            const Point ctr = cell.center();
            const Color col = kGnomeAccents[i].color;
            p.drawShadow(cell, 11, Color::black(0.15f), 2, {0, 0.5f});
            p.fillCircle(ctr, 11, col);
            p.strokeCircle(ctr, 11, Color::black(0.12f), 0.5f);
            if (selected) p.fillCircle(ctr, 3, Color::white());
            else if (hovered) p.strokeCircle(ctr, 13.5f, theme().colors.secondaryFill, 2);
        });
        dots.caption([](int i) { return std::string(kGnomeAccents[i].name); });
        dots.onChoose([accent](int i) { accent.setString(kGnomeAccents[i].id); });
        ui::bindControl(accent, dots,
                        [weak = std::weak_ptr<ui::ChoiceGridView>(dots.node()),
                         preview = std::weak_ptr<ui::ChoiceGridView>(styles.node())](const gx::Key& k, bool) {
                            if (auto grid = weak.lock()) {
                                int selected = -1;
                                for (int i = 0; i < 9; ++i)
                                    if (k.getString() == kGnomeAccents[i].id) selected = i;
                                grid->setSelected(selected);
                            }
                            if (auto grid = preview.lock()) grid->invalidate();
                        });
        rows.push_back(FormRow("Accent Color", dots));
    }

    gx::Key iconStyle("org.gnome.shell.extensions.pulsaros-ui-tweaks", "icon-style");
    if (iconStyle) {
        static const char* kIconStyleIds[] = {"default", "clear", "tinted"};
        static const char* kIconStyleNames[] = {"Default", "Clear", "Tinted"};
        auto iconStyles = ui::ChoiceGrid(3, {54, 66}, 8, [accent](Painter& p, const Rect& cell, int i, bool selected, bool hovered) {
            const auto& c = theme().colors;
            const Rect box{cell.x + 5, cell.y + 4, 44, 44};
            Color acc = accent ? gnomeAccent(accent) : c.accent;
            if (selected) p.strokeRoundedRect(box.outset(3.5f), 12, c.accent, 2.5f);
            else if (hovered) p.strokeRoundedRect(box.outset(3.5f), 12, c.secondaryFill, 2.0f);

            Color bgTop = Color::hex(0x1f7ae0), bgBot = Color::hex(0x0b4ea2);
            Color cloud = Color::white(0.95f), sun = Color::hex(0xffcc00);
            if (i == 1) { // Clear
                bgTop = Color::hex(0xa8aeb5); bgBot = Color::hex(0x7c828a);
                cloud = Color::white(0.75f); sun = Color::white(0.55f);
            } else if (i == 2) { // Tinted
                bgTop = acc.withAlpha(0.72f); bgBot = acc;
                cloud = Color::white(0.92f); sun = Color::white(0.70f);
            }
            p.drawShadow(box, 10, Color::black(0.18f), 4, {0, 1});
            p.fillRoundedRect(box, 10, bgBot);
            p.fillRoundedRect({box.x, box.y, box.width, box.height * 0.55f}, 10, bgTop);
            p.fillCircle({box.x + 28, box.y + 17}, 6, sun);
            p.fillRoundedRect({box.x + 10, box.y + 20, 24, 11}, 5.5f, cloud);
            const Font f = theme().font(TextStyle::Caption).withWeight(selected ? FontWeight::Semibold : FontWeight::Regular);
            p.drawText(uikit::uiText(kIconStyleNames[i]), {cell.x, box.bottom() + 6, cell.width, 16}, f,
                       selected ? c.label : c.secondaryLabel, TextAlign::Center);
        });
        iconStyles.onChoose([iconStyle](int i) {
            if (i >= 0 && i < 3) {
                iconStyle.setString(kIconStyleIds[i]);
                if (i == 0) {
                    gx::Key(kInterface, "icon-theme").setString("MacTahoe-blue-light");
                }
            }
        });
        ui::bindControl(iconStyle, iconStyles, [weak = std::weak_ptr<ui::ChoiceGridView>(iconStyles.node())](const gx::Key& k, bool) {
            if (auto grid = weak.lock()) {
                std::string cur = k.getString();
                int idx = 0;
                for (int i = 0; i < 3; ++i)
                    if (cur == kIconStyleIds[i]) idx = i;
                grid->setSelected(idx);
            }
        });
        rows.push_back(FormRow(uikit::uiText("Icon & widget style"), HStack({Spacer(), iconStyles, Spacer()})));
    }

    return ui::section("Style", rows);
}

// Appearance: wallpapers ---------------------------------------------------------------------------------

struct Wallpaper {
    std::string name;
    std::string light;
    std::string dark;
    std::string options = "zoom";
    Color fallback = Color::hex(0x3071AE);
    std::shared_ptr<ImageData> thumb;
};

std::string xmlText(const std::string& block, const std::string& tag) {
    const std::string open = "<" + tag + ">";
    size_t a = block.find(open);
    if (a == std::string::npos) return {};
    a += open.size();
    size_t b = block.find("</" + tag + ">", a);
    if (b == std::string::npos) return {};
    std::string s = block.substr(a, b - a);
    for (auto [from, to] : {std::pair{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}}) {
        for (size_t i; (i = s.find(from)) != std::string::npos;) s.replace(i, std::string(from).size(), to);
    }
    return ui::trim(s);
}

std::vector<Wallpaper> findWallpapers() {
    std::vector<Wallpaper> out;
    std::set<std::string> seen;
    for (const auto& dir : dataDirs()) {
        std::error_code ec;
        const fs::path props = fs::path(dir) / "gnome-background-properties";
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(props, ec)) {
            if (e.path().extension() == ".xml") files.push_back(e.path());
        }
        std::sort(files.begin(), files.end());
        for (const auto& f : files) {
            std::ifstream in(f);
            std::stringstream ss;
            ss << in.rdbuf();
            const std::string xml = ss.str();
            for (size_t pos = 0; (pos = xml.find("<wallpaper", pos)) != std::string::npos;) {
                size_t end = xml.find("</wallpaper>", pos);
                if (end == std::string::npos) break;
                const std::string block = xml.substr(pos, end - pos);
                pos = end;
                if (block.find("deleted=\"true\"") != std::string::npos) continue;
                Wallpaper w;
                w.name = xmlText(block, "name");
                w.light = xmlText(block, "filename");
                w.dark = xmlText(block, "filename-dark");
                if (auto o = xmlText(block, "options"); !o.empty()) w.options = o;
                if (auto c = Color::parse(xmlText(block, "pcolor"))) w.fallback = *c;
                if (w.light.empty() || !fs::exists(w.light, ec) || !seen.insert(w.light).second) continue;
                if (!w.dark.empty() && !fs::exists(w.dark, ec)) w.dark.clear();
                out.push_back(std::move(w));
            }
        }
    }
    // Pictures the user added (GNOME Settings copies them here too).
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(fs::path(g_get_user_data_dir()) / "backgrounds", ec)) {
        const std::string path = e.path().string();
        if (!isImage(path) || !seen.insert(path).second) continue;
        Wallpaper w;
        w.name = e.path().stem().string();
        w.light = path;
        out.push_back(std::move(w));
    }
    return out;
}

/// Small preview of an image. GNOME's own thumbnail cache first (it has decoded the JPEG XL wallpapers
/// already), then stb for the formats it knows, then ImageMagick into our cache. Worker thread only.
std::shared_ptr<ImageData> makeThumbnail(const std::string& path) {
    const std::string uri = fileUri(path);
    if (uri.empty()) return nullptr;
    char* md5 = g_compute_checksum_for_string(G_CHECKSUM_MD5, uri.c_str(), -1);
    const std::string hash = md5;
    g_free(md5);
    const std::string cache = g_get_user_cache_dir();
    std::error_code ec;
    for (const char* size : {"large", "x-large", "normal"}) {
        const std::string t = cache + "/thumbnails/" + size + "/" + hash + ".png";
        if (fs::exists(t, ec)) {
            if (auto img = ImageData::load(t, 320)) return img;
        }
    }
    static const std::set<std::string> kStb = {".png", ".jpg", ".jpeg", ".bmp", ".gif", ".tga"};
    if (kStb.contains(extension(path))) return ImageData::load(path, 320);
    const fs::path own = fs::path(cache) / "uikit" / "system-settings" / "thumbnails" / (hash + ".png");
    if (!fs::exists(own, ec)) {
        const char* tool = gx::haveProgram("magick") ? "magick" : gx::haveProgram("convert") ? "convert" : nullptr;
        if (!tool) return nullptr;
        fs::create_directories(own.parent_path(), ec);
        if (!gx::runSync({tool, path + "[0]", "-thumbnail", "320x320", own.string()}).ok()) return nullptr;
    }
    return ImageData::load(own.string(), 320);
}

/// Draws `img` covering `r` (aspect fill), rounded.
void drawCover(Painter& p, const Rect& r, const ImageData& img, float radius) {
    const float ia = static_cast<float>(img.width()) / static_cast<float>(std::max(1, img.height()));
    const float ra = r.width / r.height;
    Rect src{0, 0, 1, 1};
    if (ia > ra) {
        src.width = ra / ia;
        src.x = (1 - src.width) * 0.5f;
    } else {
        src.height = ia / ra;
        src.y = (1 - src.height) * 0.5f;
    }
    p.drawImage(r, img, radius, 1, src);
}

Element backgroundSection(Context& ctx) {
    gx::Key uri(kBackground, "picture-uri");
    gx::Key uriDark(kBackground, "picture-uri-dark");
    gx::Key options(kBackground, "picture-options");
    if (!uri) return Element();

    auto walls = std::make_shared<std::vector<Wallpaper>>(findWallpapers());
    auto grid = ui::ChoiceGrid(static_cast<int>(walls->size()), {140, 88}, 12,
                               [walls](Painter& p, const Rect& cell, int i, bool selected, bool hovered) {
                                   const auto& c = theme().colors;
                                   const Wallpaper& w = (*walls)[static_cast<size_t>(i)];
                                   if (w.thumb) {
                                       drawCover(p, cell, *w.thumb, 8);
                                   } else {
                                       p.fillVerticalGradient(cell, 8, w.fallback.mix(Color::white(), 0.2f), w.fallback);
                                   }
                                   p.strokeRoundedRect(cell, 8, Color::black(0.1f), 0.5f);
                                   if (selected) p.strokeRoundedRect(cell.outset(3.5f), 11, c.accent, 3);
                                   else if (hovered) p.strokeRoundedRect(cell.outset(3.5f), 11, c.secondaryFill, 3);
                               });
    grid.wraps().caption([walls](int i) { return (*walls)[static_cast<size_t>(i)].name; });

    auto sync = [walls, grid, uri, uriDark] {
        const std::string light = uri.getString();
        const std::string dark = uriDark.getString();
        int sel = -1;
        for (size_t i = 0; i < walls->size(); ++i) {
            const auto& w = (*walls)[i];
            if (fileUri(w.light) == light || (!w.dark.empty() && fileUri(w.dark) == dark)) sel = static_cast<int>(i);
        }
        grid->setSelected(sel);
    };
    auto loadThumbs = [walls, grid](size_t from) {
        for (size_t i = from; i < walls->size(); ++i) {
            gx::background([walls, grid, i, path = (*walls)[i].light] {
                auto img = makeThumbnail(path);
                if (!img) return;
                gx::toUi([walls, grid, i, img] {
                    if (i < walls->size()) (*walls)[i].thumb = img;
                    grid->invalidate();
                });
            });
        }
    };
    auto apply = [uri, uriDark, options](const Wallpaper& w) {
        uri.setString(fileUri(w.light));
        if (uriDark) uriDark.setString(fileUri(w.dark.empty() ? w.light : w.dark));
        if (options) options.setString(w.options);
    };
    sync();
    loadThumbs(0);
    grid.onChoose([walls, apply](int i) { apply((*walls)[static_cast<size_t>(i)]); });
    uri.watch(sync);
    uriDark.watch(sync);

    auto add = Button(Icon::Plus, "Add Picture…");
    add.onClick([&app = ctx.app, &window = ctx.window, walls, grid, apply, loadThumbs, sync] {
        app.openFiles({{"Images", "png;jpg;jpeg;webp;jxl;svg;avif"}}, true,
                      [walls, grid, apply, loadThumbs, sync](std::vector<std::string> paths) mutable {
                          if (paths.empty()) return;
                          const size_t first = walls->size();
                          const fs::path dir = fs::path(g_get_user_data_dir()) / "backgrounds";
                          for (const auto& p : paths) {
                              // Copied like GNOME Settings does, so the wallpaper survives the original moving.
                              std::string target = p;
                              if (!gx::readOnly()) {
                                  std::error_code ec;
                                  fs::create_directories(dir, ec);
                                  const fs::path t = dir / fs::path(p).filename();
                                  if (fs::exists(t, ec) || fs::copy_file(p, t, ec)) target = t.string();
                              }
                              Wallpaper w;
                              w.name = fs::path(p).stem().string();
                              w.light = target;
                              walls->push_back(std::move(w));
                          }
                          grid->setCount(static_cast<int>(walls->size()));
                          loadThumbs(first);
                          apply(walls->back());
                          sync();
                      },
                      &window);
    });

    auto picker = ui::pickerRow("Picture Position", options,
                                {{"Zoom", "zoom"}, {"Centered", "centered"}, {"Scaled", "scaled"},
                                 {"Stretched", "stretched"}, {"Spanned", "spanned"}, {"Wallpaper", "wallpaper"}});

    auto liveWallpaperBtn = Button("Choose Video…");
    liveWallpaperBtn.onClick([] {
        gx::run({"/bin/sh", "-c", "/usr/bin/pulsaros-live-wallpaper set-dialog"});
    });
    auto stopLiveWallpaperBtn = Button("Stop");
    stopLiveWallpaperBtn.onClick([] {
        gx::run({"/bin/sh", "-c", "/usr/bin/pulsaros-live-wallpaper stop"});
    });
    auto liveRow = FormRow("Animated & Video Wallpaper", liveWallpaperBtn,
                           "Video wallpapers for desktop and lockscreen");
    auto liveStopRow = FormRow("Stop Live Wallpaper", stopLiveWallpaperBtn,
                               "Restore static picture wallpaper");

    auto downloadAppleBtn = Button("Download Collection…");
    auto downloadProgress = ProgressBar(0.0f);
    auto downloadStatus = Label("").font(TextStyle::Subheadline).secondary();
    auto progressStack = HStack({downloadStatus, Spacer(), downloadProgress}).spacing(8).align(Alignment::Center);

    downloadAppleBtn.onClick([app = &ctx.app, downloadAppleBtn, downloadProgress, downloadStatus]() mutable {
        downloadAppleBtn.setDisabled(true);
        downloadStatus.setText("Starting download…");
        downloadProgress.setValue(0.0f);
        std::thread([app, downloadAppleBtn, downloadProgress, downloadStatus]() mutable {
            FILE* pipe = popen("/usr/bin/pulsaros-download-wallpapers", "r");
            if (!pipe) {
                app->post([downloadAppleBtn, downloadStatus]() mutable {
                    downloadStatus.setText("Failed to start downloader");
                    downloadAppleBtn.setDisabled(false);
                });
                return;
            }
            char buffer[256];
            std::string finalText;  // set from the script's RESULT:/ERROR: line
            while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
                std::string line(buffer);
                while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
                if (line.rfind("ERROR:", 0) == 0) {
                    const std::string kind = line.substr(6);
                    if (kind == "offline")
                        finalText = uikit::i18n::tr("Can't reach the wallpaper repository. Check your connection.");
                    else if (kind == "nothing")
                        finalText = uikit::i18n::tr("The wallpaper repository is empty.");
                    else if (kind == "permission")
                        finalText = uikit::i18n::tr("Administrator permission is needed to install the wallpapers.");
                    else
                        finalText = uikit::i18n::tr("The wallpapers could not be downloaded.");
                } else if (line.rfind("RESULT:", 0) == 0) {
                    int added = 0, replaced = 0, same = 0, failed = 0;
                    std::sscanf(line.c_str() + 7, "%d:%d:%d:%d", &added, &replaced, &same, &failed);
                    if (failed > 0)
                        finalText = uikit::i18n::tr("%d wallpapers failed to download. Try again.");
                    else if (added + replaced == 0)
                        finalText = uikit::i18n::tr("Everything is already up to date.");
                    else
                        finalText = uikit::i18n::tr("Done: %d new, %d updated.");
                    if (failed > 0) {
                        char b[200]; std::snprintf(b, sizeof b, finalText.c_str(), failed); finalText = b;
                    } else if (added + replaced > 0) {
                        char b[200]; std::snprintf(b, sizeof b, finalText.c_str(), added, replaced); finalText = b;
                    }
                } else if (line.rfind("PROGRESS:", 0) == 0) {
                    auto p1 = line.find(':', 9);
                    if (p1 != std::string::npos) {
                        float fraction = static_cast<float>(std::atof(line.substr(9, p1 - 9).c_str()));
                        auto p2 = line.find(':', p1 + 1);
                        std::string progressInfo = p2 != std::string::npos ? line.substr(p1 + 1, p2 - p1 - 1) : "";
                        std::string name = p2 != std::string::npos ? line.substr(p2 + 1) : "";
                        std::string statusText = progressInfo.empty() ? name : (progressInfo + " · " + name);
                        app->post([downloadProgress, downloadStatus, fraction, statusText]() mutable {
                            downloadProgress.setValue(fraction);
                            downloadStatus.setText(statusText);
                        });
                    }
                }
            }
            const int rc = pclose(pipe);
            if (finalText.empty())
                finalText = rc == 0 ? uikit::i18n::tr("Download completed!")
                                    : uikit::i18n::tr("The wallpapers could not be downloaded.");
            app->post([downloadAppleBtn, downloadProgress, downloadStatus, finalText, rc]() mutable {
                downloadProgress.setValue(rc == 0 ? 1.0f : 0.0f);
                downloadStatus.setText(finalText);
                downloadAppleBtn.setDisabled(false);
            });
        }).detach();
    });

    auto downloadAppleRow = FormRow("macOS Wallpaper Collection", downloadAppleBtn,
                                    uikit::i18n::tr("Downloads every wallpaper in the collection and replaces the ones that changed"));
    auto progressRow = FormRow(progressStack);

    return ui::section("Background", {FormRow(grid).padding(Insets(10, 8)), picker, liveRow, liveStopRow, downloadAppleRow, progressRow, FormRow(HStack({Spacer(), add}))});
}

// Appearance: fonts and themes ------------------------------------------------------------------------------

std::vector<std::string> fontFamilies() {
    static std::vector<std::string> cached;
    if (!cached.empty()) return cached;
    auto r = gx::runSync({"fc-list", ":", "family"});
    std::set<std::string> fams;
    for (const auto& line : ui::split(r.out, '\n')) {
        const std::string f = ui::trim(line.substr(0, line.find(',')));
        if (!f.empty() && f[0] != '.') fams.insert(f);
    }
    cached.assign(fams.begin(), fams.end());
    return cached;
}

/// "Adwaita Sans 11" -> {"Adwaita Sans", 11}.
std::pair<std::string, int> splitFont(const std::string& desc) {
    const size_t sp = desc.find_last_of(' ');
    if (sp != std::string::npos) {
        const std::string tail = desc.substr(sp + 1);
        if (!tail.empty() && std::all_of(tail.begin(), tail.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) || c == '.'; }))
            return {desc.substr(0, sp), static_cast<int>(std::atof(tail.c_str()))};
    }
    return {desc, 11};
}

FormRow fontRow(const std::string& title, const gx::Key& key) {
    auto button = Button("");
    std::vector<std::string> sizes;
    for (int s = 6; s <= 24; ++s) sizes.push_back(std::to_string(s));
    auto size = Picker(sizes, 0);
    button.onClick([key, anchor = ui::Anchor(button)] {
        std::vector<ui::Option> items;
        for (const auto& f : fontFamilies()) items.push_back({f, f});
        ui::chooseFromList(anchor, items, [key](const std::string& family) {
            key.setString(family + " " + std::to_string(splitFont(key.getString()).second));
        }, "Search Fonts");
    });
    size.onChange([key](int i) { key.setString(splitFont(key.getString()).first + " " + std::to_string(i + 6)); });
    return ui::boundRow(title, key, HStack({button, size}).spacing(6).align(Alignment::Center), {},
                        [weakButton = std::weak_ptr<ButtonView>(button.node()),
                         weakSize = std::weak_ptr<PickerView>(size.node())](const gx::Key& k, bool) {
                            auto [family, pt] = splitFont(k.getString());
                            if (auto b = weakButton.lock()) b->setTitle(family);
                            if (auto p = weakSize.lock()) p->setSelected(std::clamp(pt, 6, 24) - 6);
                        });
}

/// Theme directories under every icons/ or themes/ dir that satisfy `accept`.
std::vector<ui::Option> themes(const char* sub, const std::function<bool(const fs::path&)>& accept) {
    std::set<std::string> names;
    std::vector<fs::path> roots;
    for (const auto& d : dataDirs()) roots.push_back(fs::path(d) / sub);
    if (std::string(sub) == "icons") roots.push_back(fs::path(g_get_home_dir()) / ".icons");
    if (std::string(sub) == "themes") roots.push_back(fs::path(g_get_home_dir()) / ".themes");
    for (const auto& root : roots) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(root, ec)) {
            if (e.is_directory(ec) && accept(e.path())) names.insert(e.path().filename().string());
        }
    }
    std::vector<ui::Option> out;
    for (const auto& n : names) out.push_back({n, n});
    return out;
}

Element fontsSection() {
    auto scale = [](float v) {
        char buf[16];
        std::snprintf(buf, sizeof buf, "%.2f×", static_cast<double>(v));
        return std::string(buf);
    };
    return ui::section("Fonts", {
        fontRow("Interface Text", gx::Key(kInterface, "font-name")),
        fontRow("Document Text", gx::Key(kInterface, "document-font-name")),
        fontRow("Monospace Text", gx::Key(kInterface, "monospace-font-name")),
        ui::sliderValueRow("Scaling Factor", gx::Key(kInterface, "text-scaling-factor"), 0.5f, 3.0f, 0.05f, scale),
        ui::pickerRow("Hinting", gx::Key(kInterface, "font-hinting"),
                      {{"Full", "full"}, {"Medium", "medium"}, {"Slight", "slight"}, {"None", "none"}}),
        ui::pickerRow("Antialiasing", gx::Key(kInterface, "font-antialiasing"),
                      {{"Standard (Grayscale)", "grayscale"}, {"Subpixel (LCD screens)", "rgba"}, {"None", "none"}}),
    });
}

Element themesSection() {
    std::error_code ec;
    auto cursors = themes("icons", [&](const fs::path& p) { return fs::exists(p / "cursors", ec); });
    auto icons = themes("icons", [&](const fs::path& p) {
        return fs::exists(p / "index.theme", ec) && !fs::exists(p / "cursors", ec) && p.filename() != "default";
    });
    auto legacy = themes("themes", [&](const fs::path& p) { return fs::exists(p / "gtk-3.0", ec); });
    std::vector<Element> rows{
        ui::pickerRow("Cursor", gx::Key(kInterface, "cursor-theme"), cursors),
        ui::pickerRow("Cursor Size", gx::Key(kInterface, "cursor-size"),
                      {{"Default (24)", "24"}, {"Medium (32)", "32"}, {"Large (48)", "48"}, {"Larger (64)", "64"},
                       {"Largest (96)", "96"}}),
        ui::pickerRow("Icons", gx::Key(kInterface, "icon-theme"), icons),
    };
    // Adwaita is built into GTK 3 and has no directory; offer it anyway.
    if (std::none_of(legacy.begin(), legacy.end(), [](const ui::Option& o) { return o.value == "Adwaita"; }))
        legacy.insert(legacy.begin(), {"Adwaita", "Adwaita"});
    rows.push_back(ui::pickerRow("Legacy Applications", gx::Key(kInterface, "gtk-theme"), legacy,
                                 "GTK 3 theme; GTK 4 apps always use Adwaita"));
    return ui::section("Themes", rows);
}

}  // namespace

namespace shared {
void stylePreview(Painter& p, const Rect& r, bool dark, Color accent) { drawStylePreview(p, r, dark, accent); }
std::shared_ptr<ImageData> thumbnail(const std::string& path) { return makeThumbnail(path); }
void cover(Painter& p, const Rect& r, const ImageData& img, float radius) { drawCover(p, r, img, radius); }
std::vector<std::string> fontFamilies() { return ::fontFamilies(); }
std::vector<ui::Option> themeDirs(const char* sub, const std::function<bool(const fs::path&)>& accept) { return themes(sub, accept); }
std::vector<std::string> dataDirs() { return ::dataDirs(); }
std::string fileUri(const std::string& path) { return ::fileUri(path); }
bool isImage(const std::string& path) { return ::isImage(path); }
}  // namespace shared

Element shared::liquidGlassRow(const std::string& title) {
    auto modeIndex = [] {
        switch (uikit::glassMode()) {
            case uikit::GlassMode::Auto: return 0;
            case uikit::GlassMode::On: return 1;
            case uikit::GlassMode::Off: return 2;
        }
        return 0;
    };
    auto control = SegmentedControl({"Automatic", "On", "Off"}, modeIndex());
    control.onChange([](int i) {
        uikit::setGlassMode(i == 1 ? uikit::GlassMode::On : i == 2 ? uikit::GlassMode::Off : uikit::GlassMode::Auto);
    });
    // Follow changes made elsewhere (another app, the conf file); drop the listener once the panel is gone.
    auto id = std::make_shared<int>(0);
    *id = uikit::onGlassChanged([weak = std::weak_ptr<SegmentedControlView>(control.node()), id, modeIndex] {
        if (auto c = weak.lock()) c->setSelected(modeIndex());
        else uikit::removeGlassListener(*id);
    });
    return FormRow(title, control);
}

Element shared::liquidGlassSection() {
    return ui::section("", {liquidGlassRow("Liquid Glass")},
                       "Automatic follows the desktop's Liquid Glass setting.");
}

Element pulsarFeaturesSection() {
    std::vector<Element> rows;

    // 1. macOS Keyboard Remap (Cmd as Ctrl)
    bool remapActive = false;
    auto remapRes = gx::runSync({"/bin/sh", "-c", "gsettings get org.gnome.desktop.input-sources xkb-options 2>/dev/null"});
    if (remapRes.out.find("swap_lwin_lctl") != std::string::npos || remapRes.out.find("swap_lalt_lwin") != std::string::npos || remapRes.out.find("altwin:swap_alt_win") != std::string::npos) {
        remapActive = true;
    }
    auto remapToggle = Toggle("", remapActive);
    remapToggle.onChange([](bool active) {
        if (active) gx::run({"/usr/bin/pulsaros-toggle-remap", "macos"});
        else gx::run({"/usr/bin/pulsaros-toggle-remap", "gnome"});
    });
    rows.push_back(FormRow("macOS Keyboard Remap (Cmd as Ctrl)", remapToggle,
                           "Swap Control and Command for standard macOS shortcuts"));

    // 2. macOS Fullscreen Spaces
    gx::Key fsSpacesKey("org.gnome.shell.extensions.pulsaros-global-menu", "macos-fullscreen-spaces");
    rows.push_back(ui::toggleRow("macOS Fullscreen Spaces", fsSpacesKey,
                                 "Move maximized apps to dedicated workspaces"));

    // Extensions currently enabled (Liquid Glass and the top bar toggles below).
    auto notchRes = gx::runSync({"/bin/sh", "-c", "gnome-extensions list --enabled 2>/dev/null"});

    // 5. Cursors
    std::string curCursor = gx::Key(kInterface, "cursor-theme").getString();
    int curIdx = (curCursor.find("Tahoe") != std::string::npos || curCursor.find("tahoe") != std::string::npos) ? 0 : 1;
    auto cursorPicker = Picker({"Tahoe (macOS)", "Adwaita (GNOME)"}, curIdx);
    cursorPicker.onChange([](int idx) {
        if (idx == 0) gx::Key(kInterface, "cursor-theme").setString("MacTahoe-light");
        else gx::Key(kInterface, "cursor-theme").setString("Adwaita");
    });
    rows.push_back(FormRow("Mouse & Trackpad Cursors", cursorPicker,
                           "Tahoe cursor with drop shadow or classic Adwaita"));

    // 6. Icon Theme
    std::string curIcon = gx::Key(kInterface, "icon-theme").getString();
    int iconIdx = 0;
    if (curIcon.find("macOS-27") != std::string::npos || curIcon.find("macOS-27-Icons") != std::string::npos || curIcon.find("GoldenGate") != std::string::npos) {
        iconIdx = 1;
    }
    auto iconPicker = Picker({std::string(uikit::uiText("macOS 26 Tahoe (Default)")), std::string(uikit::uiText("macOS 27 Golden Gate"))}, iconIdx);
    iconPicker.onChange([](int idx) {
        if (idx == 1) {
            gx::Key(kInterface, "icon-theme").setString("macOS-27-Icons");
        } else {
            std::string scheme = gx::Key(kInterface, "color-scheme").getString();
            if (scheme == "prefer-light" || scheme == "default")
                gx::Key(kInterface, "icon-theme").setString("MacTahoe-blue-light");
            else
                gx::Key(kInterface, "icon-theme").setString("MacTahoe-blue-dark");
        }
    });
    rows.push_back(FormRow(uikit::uiText("Icon Theme"), iconPicker,
                           uikit::uiText("Choose between macOS 26 Tahoe (Default) and macOS 27 Golden Gate")));

    // 6. Smooth Cursor Glide Motion
    gx::Key smoothCursorKey("org.gnome.shell.extensions.pulsaros-ui-tweaks", "smooth-cursor");
    rows.push_back(ui::toggleRow("Smooth Cursor Glide", smoothCursorKey,
                                 "Fluid macOS-like spring motion and scalable cursor"));

    // 7. Top Bar Menu & Control Center
    bool menuBarActive = (notchRes.out.find("pulsar-menu-bar@inled.es") != std::string::npos);
    auto menuBarToggle = Toggle("", menuBarActive);
    menuBarToggle.onChange([](bool active) {
        if (active) gx::run({"gnome-extensions", "enable", "pulsar-menu-bar@inled.es"});
        else gx::run({"gnome-extensions", "disable", "pulsar-menu-bar@inled.es"});
    });
    rows.push_back(FormRow("Separate Menu Bar Icons", menuBarToggle,
                           "Show individual Wi-Fi, Bluetooth and Control Center icons"));

    // 8. Shell Layout Restore
    auto restoreLayoutBtn = Button("Restore Layout");
    restoreLayoutBtn.onClick([] {
        gx::run({"/usr/bin/pulsaros-restore-shell-layout"});
    });
    rows.push_back(FormRow("Shell Layout & Desktop", restoreLayoutBtn,
                           "Reset top bar, clock and desktop layout to defaults"));

    return ui::section("Desktop Experience & macOS Style", rows);
}

// Liquid Glass: the desktop-wide effect first, then the setting for the Pulsar (uikit) apps that builds on it.
Element desktopGlassSection() {
    std::vector<Element> rows;
    auto enabledRes = gx::runSync({"/bin/sh", "-c", "gnome-extensions list --enabled 2>/dev/null"});
    bool lgActive = false;
    std::string lgUuid = "liquid-glass@thinkingcoding1231.gmail.com";
    if (enabledRes.out.find(lgUuid) != std::string::npos) lgActive = true;
    auto lgToggle = Toggle("", lgActive);
    lgToggle.onChange([lgUuid](bool active) {
        if (active) {
            std::string cmd =
                "gnome-extensions disable blur-my-shell@aunetx >/dev/null 2>&1 || true; "
                "gnome-extensions enable " + lgUuid + " >/dev/null 2>&1 || "
                "busctl --user call org.gnome.Shell.Extensions /org/gnome/Shell/Extensions "
                "org.gnome.Shell.Extensions EnableExtension s " + lgUuid + " >/dev/null 2>&1 || true; "
                "gsettings set org.gnome.shell.extensions.dash-to-dock apply-custom-theme true 2>/dev/null || true; "
                "gsettings set org.gnome.shell.extensions.dash-to-dock background-opacity 0.0 2>/dev/null || true; "
                "style=$(/usr/bin/pulsaros-set-liquid-glass-style status 2>/dev/null || echo new); "
                "/usr/bin/pulsaros-set-liquid-glass-style \"${style:-new}\" >/dev/null 2>&1 || true";
            gx::run({"/bin/sh", "-c", cmd});
        } else {
            std::string cmd =
                "gnome-extensions disable " + lgUuid + " >/dev/null 2>&1 || "
                "busctl --user call org.gnome.Shell.Extensions /org/gnome/Shell/Extensions "
                "org.gnome.Shell.Extensions DisableExtension s " + lgUuid + " >/dev/null 2>&1 || true; "
                "gsettings set org.gnome.shell.extensions.dash-to-dock apply-custom-theme false 2>/dev/null || true; "
                "gsettings set org.gnome.shell.extensions.dash-to-dock background-opacity 0.15 2>/dev/null || true; "
                "gnome-extensions enable blur-my-shell@aunetx >/dev/null 2>&1 || true";
            gx::run({"/bin/sh", "-c", cmd});
        }
    });

    int lgStyleIdx = 0;
    auto lgStyleRes = gx::runSync({"/usr/bin/pulsaros-set-liquid-glass-style", "status"});
    if (lgStyleRes.out.find("classic") != std::string::npos) lgStyleIdx = 1;
    auto lgStylePicker = Picker({"Vibrant (Tahoe)", "Classic (Frosted)"}, lgStyleIdx);
    lgStylePicker.onChange([](int idx) {
        if (idx == 0) gx::run({"/usr/bin/pulsaros-set-liquid-glass-style", "new"});
        else gx::run({"/usr/bin/pulsaros-set-liquid-glass-style", "classic"});
    });
    auto lgPrefsBtn = Button("Configure…");
    lgPrefsBtn.onClick([lgUuid] {
        gx::run({"gnome-extensions", "prefs", lgUuid});
    });
    rows.push_back(FormRow("Liquid Glass Desktop Effects", lgToggle,
                           "Translucent frosted blur for desktop elements"));
    rows.push_back(FormRow("Liquid Glass Style", lgStylePicker,
                           "Choose between Tahoe vibrancy and classic frosted blur"));
    rows.push_back(FormRow("Liquid Glass Preferences", lgPrefsBtn,
                           "Adjust opacity, corner radius and shadows"));

    rows.push_back(shared::liquidGlassRow(uikit::i18n::tr("Liquid Glass in Pulsar apps")));
    return ui::section("Liquid Glass", rows,
                       uikit::i18n::tr("Applies to the Pulsar apps. Automatic follows the Liquid Glass Desktop Effects switch above."));
}

Element appearancePanel(Context& ctx) {
    if (desk::kde()) return kde::appearancePanel(ctx);
    if (ctx.demo == "fonts") {
        ctx.app.after(0.6, [anchor = ctx.anchor] {
            std::vector<ui::Option> items;
            for (const auto& f : fontFamilies()) items.push_back({f, f});
            ui::chooseFromList(anchor, items, [](const std::string&) {}, "Search Fonts");
        });
    }
    std::vector<Element> sections{styleSection(), desktopGlassSection()};
    if (auto bg = backgroundSection(ctx)) sections.push_back(bg);
    sections.push_back(pulsarFeaturesSection());
    sections.push_back(fontsSection());
    sections.push_back(themesSection());
    return ui::page(sections);
}

// Isle (the island in the top bar) ---------------------------------------------------------------------------

Element islePanel(Context&) {
    std::vector<Element> rows;
    bool notchActive = false;
    std::string notchUuid = "isle@zickrian.github.io";
    auto notchRes = gx::runSync({"/bin/sh", "-c", "gnome-extensions list --enabled 2>/dev/null"});
    if (notchRes.out.find(notchUuid) != std::string::npos) notchActive = true;

    auto notchToggle = Toggle("", notchActive);
    notchToggle.onChange([notchUuid](bool active) {
        if (active) gx::run({"gnome-extensions", "enable", notchUuid});
        else gx::run({"gnome-extensions", "disable", notchUuid});
    });
    auto notchPrefsBtn = Button("Configure…");
    notchPrefsBtn.onClick([notchUuid] {
        gx::run({"gnome-extensions", "prefs", notchUuid});
    });
    rows.push_back(FormRow("Isle", notchToggle,
                           uikit::i18n::tr("Island in the top bar: music, alerts, timer and file shelf")));
    // The main options, bound to Isle's own settings (a missing schema gives disabled rows).
    const std::string isleSchema = "org.gnome.shell.extensions.isle";
    rows.push_back(ui::toggleRow("Volume and brightness in the island", gx::Key(isleSchema, "replace-osd"),
                                 uikit::i18n::tr("Show the volume and brightness changes in the island")));
    rows.push_back(ui::toggleRow("System alerts", gx::Key(isleSchema, "system-alerts"),
                                 uikit::i18n::tr("Battery, network, Bluetooth and Caps Lock alerts")));
    rows.push_back(ui::toggleRow("Album covers", gx::Key(isleSchema, "album-covers"),
                                 uikit::i18n::tr("Show the cover of the song that is playing")));
    rows.push_back(ui::toggleRow("Synced lyrics", gx::Key(isleSchema, "lyrics-online"),
                                 uikit::i18n::tr("Look up lyrics online by title and artist")));
    rows.push_back(FormRow("Isle Preferences", notchPrefsBtn,
                           uikit::i18n::tr("All the island's options: size, pages, alerts and behavior")));

    return ui::page({ui::section("", rows)});
}

// Multitasking ---------------------------------------------------------------------------------------------

Element multitaskingPanel(Context& ctx) {
    if (desk::kde()) return kde::multitaskingPanel(ctx);
    gx::Key dynamic(kMutter, "dynamic-workspaces");
    gx::Key count(kWm, "num-workspaces");
    std::vector<std::string> numbers;
    for (int i = 1; i <= 16; ++i) numbers.push_back(std::to_string(i));
    auto countPicker = Picker(numbers, static_cast<int>(std::clamp<std::int64_t>(count.getInt(4), 1, 16)) - 1);
    countPicker.onChange([count](int i) { count.setInt(i + 1); });
    auto syncCount = [count, countPicker, dynamic]() mutable {
        countPicker->setSelected(static_cast<int>(std::clamp<std::int64_t>(count.getInt(4), 1, 16)) - 1);
        countPicker.setDisabled(!count || dynamic.getBool());
    };
    syncCount();
    count.watch(syncCount);
    dynamic.watch(syncCount);

    return ui::page({
        ui::section("General",
                    {ui::toggleRow("Hot Corner", gx::Key(kInterface, "enable-hot-corners"),
                                   "Touch the top-left corner to open the Activities Overview"),
                     ui::toggleRow("Active Screen Edges", gx::Key(kMutter, "edge-tiling"),
                                   "Drag windows against the top, left, and right screen edges to resize them")}),
        ui::section("Workspaces",
                    {ui::pickerRow("Workspaces", dynamic, {{"Dynamic", "true"}, {"Fixed Number", "false"}},
                                   "Dynamic workspaces are removed when empty"),
                     FormRow("Number of Workspaces", countPicker),
                     ui::pickerRow("Multi-Monitor", gx::Key(kMutter, "workspaces-only-on-primary"),
                                   {{"Primary Display Only", "true"}, {"All Displays", "false"}},
                                   "Where workspaces switch")}),
        ui::section("App Switching",
                    {ui::pickerRow("Switch Between", gx::Key("org.gnome.shell.app-switcher", "current-workspace-only"),
                                   {{"Apps on All Workspaces", "false"}, {"Apps on the Current Workspace", "true"}})}),
        ui::section("Windows",
                    {ui::pickerRow("Titlebar Buttons", gx::Key(kWm, "button-layout"),
                                   {{"Close", "appmenu:close"},
                                    {"Minimize, Close", "appmenu:minimize,close"},
                                    {"Minimize, Maximize, Close", "appmenu:minimize,maximize,close"},
                                    {"Close on the Left", "close:appmenu"},
                                    {"All on the Left", "close,minimize,maximize:appmenu"}}),
                     ui::pickerRow("Double-Click Titlebar", gx::Key(kWm, "action-double-click-titlebar"),
                                   {{"Maximize", "toggle-maximize"}, {"Minimize", "minimize"}, {"Lower", "lower"},
                                    {"Menu", "menu"}, {"Nothing", "none"}}),
                     ui::pickerRow("Window Focus", gx::Key(kWm, "focus-mode"),
                                   {{"Click to Focus", "click"}, {"Focus on Hover", "sloppy"},
                                    {"Focus Follows Mouse", "mouse"}}),
                     ui::toggleRow("Center New Windows", gx::Key(kMutter, "center-new-windows")),
                     ui::toggleRow("Attach Modal Dialogs", gx::Key(kMutter, "attach-modal-dialogs"),
                                   "Dialogs move with their parent window")}),
    });
}

// Notifications --------------------------------------------------------------------------------------------

namespace {

constexpr const char* kNotifications = "org.gnome.desktop.notifications";
constexpr const char* kAppNotifications = "org.gnome.desktop.notifications.application";

std::string appPath(const std::string& child) { return "/org/gnome/desktop/notifications/application/" + child + "/"; }

}  // namespace

Element notificationsPanel(Context& ctx) {
    if (desk::kde()) return kde::notificationsPanel(ctx);
    gx::Key children(kNotifications, "application-children");
    auto apps = std::make_shared<ui::DynamicSection>("App Notifications", "No apps have sent notifications yet.");
    auto rebuild = [children, apps] {
        struct Entry {
            std::string name;
            std::string child;
        };
        std::vector<Entry> entries;
        for (const auto& child : children.getStrv()) {
            gx::Key id(kAppNotifications, "application-id", appPath(child));
            std::string name = gx::appName(id.getString());
            if (name.empty()) continue;  // uninstalled apps
            entries.push_back({name, child});
        }
        std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return ui::lower(a.name) < ui::lower(b.name); });
        std::vector<Element> rows;
        for (const auto& e : entries) {
            const std::string path = appPath(e.child);
            gx::Key enable(kAppNotifications, "enable", path);
            auto toggle = Toggle("", enable.getBool(true)).onChange([enable](bool on) { enable.set(on); });
            enable.watch([enable, toggle]() mutable { toggle.setOn(enable.getBool(true)); });
            auto row = ui::ClickRow({ui::appTile(e.name), Label(e.name), Spacer(), toggle});
            row.onClick([anchor = ui::Anchor(row), path, name = e.name] {
                auto details = ui::section(name, {
                    ui::toggleRow("Sound Alerts", gx::Key(kAppNotifications, "enable-sound-alerts", path)),
                    ui::toggleRow("Notification Popups", gx::Key(kAppNotifications, "show-banners", path)),
                    ui::toggleRow("Lock Screen Notifications", gx::Key(kAppNotifications, "show-in-lock-screen", path)),
                    ui::toggleRow("Show Message Content on Lock Screen",
                                  gx::Key(kAppNotifications, "details-in-lock-screen", path)),
                });
                Popover(VStack({details}).width(380)).show(anchor);
            });
            rows.push_back(row);
        }
        apps->setRows(rows);
    };
    rebuild();
    children.watch(rebuild);

    return ui::page({
        ui::section({}, {ui::toggleRow("Do Not Disturb", gx::Key(kNotifications, "show-banners"),
                                       "Notification popups are hidden; they still appear in the message tray", true),
                         ui::toggleRow("Lock Screen Notifications", gx::Key(kNotifications, "show-in-lock-screen"))}),
        apps->element(),
    });
}

// Search -----------------------------------------------------------------------------------------------------

Element searchPanel(Context& ctx) {
    if (desk::kde()) return kde::searchPanel(ctx);
    constexpr const char* kProviders = "org.gnome.desktop.search-providers";
    gx::Key disableExternal(kProviders, "disable-external");
    gx::Key disabled(kProviders, "disabled");
    gx::Key enabled(kProviders, "enabled");

    struct Provider {
        std::string id;
        std::string name;
        bool defaultDisabled = false;
    };
    std::vector<Provider> providers;
    std::set<std::string> seen;
    for (const auto& dir : dataDirs()) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(fs::path(dir) / "gnome-shell" / "search-providers", ec)) {
            GKeyFile* kf = g_key_file_new();
            if (g_key_file_load_from_file(kf, e.path().c_str(), G_KEY_FILE_NONE, nullptr)) {
                const char* group = "Shell Search Provider";
                char* id = g_key_file_get_string(kf, group, "DesktopId", nullptr);
                if (id && seen.insert(id).second) {
                    std::string name = gx::appName(id);
                    if (!name.empty())
                        providers.push_back({id, name, g_key_file_get_boolean(kf, group, "DefaultDisabled", nullptr) != FALSE});
                }
                g_free(id);
            }
            g_key_file_free(kf);
        }
    }
    std::sort(providers.begin(), providers.end(), [](const Provider& a, const Provider& b) { return a.name < b.name; });

    std::vector<Element> rows;
    auto isOn = [disabled, enabled](const Provider& p) {
        auto has = [](const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); };
        return p.defaultDisabled ? has(enabled.getStrv(), p.id) : !has(disabled.getStrv(), p.id);
    };
    for (const auto& p : providers) {
        auto t = Toggle("", isOn(p)).onChange([p, disabled, enabled](bool on) {
            // Default-on providers are listed in "disabled" when off, default-off ones in "enabled" when on.
            const gx::Key& list = p.defaultDisabled ? enabled : disabled;
            auto v = list.getStrv();
            v.erase(std::remove(v.begin(), v.end(), p.id), v.end());
            if (on == p.defaultDisabled) v.push_back(p.id);
            list.setStrv(v);
        });
        rows.push_back(ui::ClickRow({ui::appTile(p.name), Label(p.name), Spacer(), t}));
        auto sync = [p, t, isOn]() mutable { t.setOn(isOn(p)); };
        disabled.watch(sync);
        enabled.watch(sync);
        auto syncEnabled = [t, disableExternal]() mutable { t.setDisabled(disableExternal.getBool()); };
        syncEnabled();
        disableExternal.watch(syncEnabled);
    }

    auto sayriKey = [](std::string groupKey, std::string fallback = "", std::string type = "s") {
        auto b = std::make_shared<gx::KeyBackend>();
        b->type = type;
        b->fallback = fallback;
        b->read = [groupKey, fallback, type]() -> std::optional<std::string> {
            auto res = gx::runSync({"sayri-config", "get", groupKey});
            if (res.status == 0) {
                auto pos = res.out.find('=');
                if (pos != std::string::npos) {
                    std::string val = ui::trim(res.out.substr(pos + 1));
                    if (type == "b") return (val == "True" || val == "true" || val == "1") ? "true" : "false";
                    return val;
                }
            }
            return fallback;
        };
        b->write = [groupKey, type](const std::optional<std::string>& val, gx::WriteDone done) {
            if (!val) {
                if (done) done(gx::WriteResult::failure("No value"));
                return gx::WriteResult::failure("No value");
            }
            std::string v = *val;
            if (type == "b") v = (v == "true" || v == "1") ? "true" : "false";
            auto res = gx::runSync({"sayri-config", "set", groupKey, v});
            gx::WriteResult r = res.status == 0 ? gx::WriteResult{} : gx::WriteResult::failure(res.err);
            if (done) done(r);
            return r;
        };
        return gx::Key(b);
    };

    auto launchSayri = Button(uikit::uiText("Open Sayri")).style(ButtonStyle::Prominent).onClick([] {
        gx::background([] { (void)gx::runSync({"sayri", "--launch-ui"}); });
    });
    auto testSayriVoice = Button(uikit::uiText("Test Voice")).onClick([] {
        gx::background([] { (void)gx::runSync({"sayri", "--speak", "Hola, soy Sayri en Pulsar OS."}); });
    });
    auto restartSayriDaemon = Button(uikit::uiText("Restart Daemon")).onClick([] {
        gx::background([] {
            (void)gx::runSync({"sayri", "daemon", "stop"});
            (void)gx::runSync({"sayri", "daemon", "start"});
        });
    });

    std::vector<Element> sayriActions{
        FormRow(HStack({
            Label("Sayri").font(TextStyle::Headline),
            Spacer(),
            restartSayriDaemon,
            testSayriVoice,
            launchSayri
        }).spacing(8).align(Alignment::Center))
    };

    auto downloadWhisperBtn = Button(uikit::uiText("Install")).onClick([] {
        gx::background([] {
            auto res = gx::runSync({"sayri", "downloads", "whisper"});
            std::string msg = res.status == 0 ? "Whisper CLI instalado correctamente." : ("Error: " + res.err);
            (void)gx::runSync({"zenity", "--info", "--title=Descargas Sayri", "--text=" + msg});
        });
    });
    auto downloadPiperBtn = Button(uikit::uiText("Install")).onClick([] {
        gx::background([] {
            auto res = gx::runSync({"sayri", "downloads", "piper"});
            std::string msg = res.status == 0 ? "Piper TTS instalado correctamente." : ("Error: " + res.err);
            (void)gx::runSync({"zenity", "--info", "--title=Descargas Sayri", "--text=" + msg});
        });
    });
    auto downloadBaseModelBtn = Button(uikit::uiText("Download")).onClick([] {
        gx::background([] {
            auto res = gx::runSync({"sayri", "downloads", "model", "base", "es"});
            std::string msg = res.status == 0 ? "Modelo Whisper Base (Español) descargado." : ("Error: " + res.err);
            (void)gx::runSync({"zenity", "--info", "--title=Descargas Sayri", "--text=" + msg});
        });
    });
    auto downloadVoiceBtn = Button(uikit::uiText("Download")).onClick([] {
        gx::background([] {
            auto res = gx::runSync({"sayri", "downloads", "voice", "es", "sharvard"});
            std::string msg = res.status == 0 ? "Voz Sharvard (Español) descargada." : ("Error: " + res.err);
            (void)gx::runSync({"zenity", "--info", "--title=Descargas Sayri", "--text=" + msg});
        });
    });
    auto checkDownloadsStatusBtn = Button(uikit::uiText("Check Status")).onClick([] {
        gx::background([] {
            auto res = gx::runSync({"sayri", "downloads", "status"});
            std::string msg = res.out.empty() ? (res.err.empty() ? "Sin datos" : res.err) : res.out;
            (void)gx::runSync({"zenity", "--info", "--title=Estado de Componentes Sayri", "--text=" + msg, "--width=450"});
        });
    });

    std::vector<Element> sayriDownloadsRows{
        FormRow("Whisper CLI (STT Binary)", downloadWhisperBtn, "Speech-to-text offline engine"),
        FormRow("Piper TTS (TTS Binary)", downloadPiperBtn, "Neural voice synthesis offline engine"),
        FormRow("Speech Model (STT)", downloadBaseModelBtn, "Whisper Base Spanish (~142 MB)"),
        FormRow("Neural Voice (TTS)", downloadVoiceBtn, "Piper Sharvard Spanish voice"),
        FormRow("Component Status", checkDownloadsStatusBtn, "Verify installed models and local binaries")
    };

    auto generatePinBtn = Button(uikit::uiText("Generate PIN")).style(ButtonStyle::Prominent).onClick([] {
        gx::background([] {
            auto res = gx::runSync({"sayri", "gateway", "pin"});
            std::string pin = ui::trim(res.out);
            if (pin.empty() && !res.err.empty()) pin = res.err;
            std::string text = "Código PIN de emparejamiento para conectar Sayri con dispositivos móviles o pasarelas:\n\n" +
                               pin + "\n\nIntroduce este código en la aplicación cliente antes de que caduque.";
            (void)gx::runSync({"zenity", "--info", "--title=PIN de Emparejamiento Sayri", "--text=" + text, "--width=420"});
        });
    });
    auto gatewayStatusBtn = Button(uikit::uiText("View Status")).onClick([] {
        gx::background([] {
            auto res = gx::runSync({"sayri", "gateway", "status"});
            std::string msg = res.out.empty() ? (res.err.empty() ? "No hay pasarelas activas" : res.err) : res.out;
            (void)gx::runSync({"zenity", "--info", "--title=Estado de Gateways Sayri", "--text=" + msg, "--width=450"});
        });
    });

    std::vector<Element> sayriGatewayRows{
        ui::toggleRow("Enable Remote API Server", sayriKey("api.enabled", "true", "b"),
                      "REST API server for mobile clients and smart home integrations"),
        ui::textRow("API Port", sayriKey("api.port", "8765"), "Network listening port"),
        ui::toggleRow("Gateway Host Mode", sayriKey("security.gateway_owner_host_mode", "true", "b"),
                      "Permits authorized mobile devices and local gateways to connect"),
        FormRow("Mobile Pairing (OTP)", generatePinBtn, "Connect Sayri companion apps"),
        FormRow("Gateways Overview", gatewayStatusBtn, "Active local and remote gateway connections")
    };

    std::vector<Element> sayriVoiceRows{
        ui::toggleRow("Enable Sayri Voice Assistant", sayriKey("tts.enabled", "true", "b"),
                      "Voice interaction and intelligent assistant capabilities"),
        ui::pickerRow("Listening Mode", sayriKey("stt.mode", "wakeword"),
                      {{"Wakeword (Hey Sayri)", "wakeword"},
                       {"Always Listening", "always"},
                       {"Manual (Push-to-Talk)", "manual"},
                       {"Disabled", "disabled"}},
                      "How Sayri listens for voice input"),
        ui::textRow("Wake Word", sayriKey("stt.wake_word", "hey sayri"), "Phrase to trigger Sayri"),
        ui::toggleRow("Live Transcript", sayriKey("stt.live_transcript", "true", "b"),
                      "Show spoken words in real time while speaking"),
        ui::pickerRow("Assistant Voice", sayriKey("tts.voice", "sharvard"),
                      {{"Spanish — Sharvard", "sharvard"},
                       {"Spanish — DaveFX", "davefx"},
                       {"Spanish — Carlfm", "carlfm"},
                       {"Spanish (Mexico) — Claude", "claude"},
                       {"Spanish (Mexico) — Ald", "ald"},
                       {"Catalan — Ona", "upc_ona"},
                       {"English — Amy", "amy"},
                       {"English — Ryan", "ryan"}},
                      "Text-to-speech voice model"),
        ui::pickerRow("Voice Quality", sayriKey("tts.quality", "medium"),
                      {{"Medium (Balanced)", "medium"},
                       {"High (Maximum fidelity)", "high"},
                       {"Low (Fastest)", "low"}}),
        ui::pickerRow("Speech Speed", sayriKey("tts.speed", "1.0"),
                      {{"0.8× (Slower)", "0.8"},
                       {"1.0× (Normal)", "1.0"},
                       {"1.2× (Faster)", "1.2"},
                       {"1.5× (Fast)", "1.5"}}),
        ui::pickerRow("Recognition Model (STT)", sayriKey("stt.model_size", "base"),
                      {{"tiny — Fastest (~75 MB)", "tiny"},
                       {"base — Balanced (~142 MB)", "base"},
                       {"small — Precise (~466 MB)", "small"},
                       {"medium — High Accuracy (~1.5 GB)", "medium"},
                       {"large-v3 — Best Quality (~3.1 GB)", "large-v3"}},
                      "Whisper speech recognition model size"),
        ui::pickerRow("Recognition Language", sayriKey("stt.language", "es"),
                      {{"Spanish (es)", "es"},
                       {"English (en)", "en"},
                       {"Auto-detect", "auto"},
                       {"Catalan (ca)", "ca"},
                       {"Galego (gl)", "gl"},
                       {"Basque (eu)", "eu"},
                       {"French (fr)", "fr"},
                       {"German (de)", "de"},
                       {"Italian (it)", "it"}},
                      "Spoken language for speech-to-text"),
    };

    std::vector<Element> sayriLlmRows{
        ui::textRow("AI Model", sayriKey("provider.model", "qwen3.5:9b"), "Model name (e.g. qwen3.5:9b, gpt-4o, llama3.2)"),
        ui::textRow("API Base URL", sayriKey("provider.base_url", "http://127.0.0.1:52625/v1"), "OpenAI-compatible server URL"),
        ui::textRow("API Key", sayriKey("provider.api_key", ""), "Leave blank for local servers"),
        ui::toggleRow("Agent & System Tools", sayriKey("provider.agent_mode", "true", "b"),
                      "Allows Sayri to control apps, settings, and run system tasks"),
        ui::textRow("Temperature", sayriKey("provider.temperature", "0.7"), "Creativity level (0.0 to 1.0)"),
        ui::textRow("Max Tokens", sayriKey("provider.max_tokens", "512"), "Maximum length of assistant response"),
        ui::textRow("Filter Thoughts", sayriKey("provider.strip_patterns", "<thought>.*?</thought>"),
                    "Regex patterns to hide internal reasoning blocks"),
    };

    std::vector<Element> sayriUiRows{
        ui::pickerRow("Interface Style", sayriKey("ui.default_ui", "desktop"),
                      {{"Liquid Glass (macOS / iOS 27)", "desktop"},
                       {"Floating Cajita", "cajita"},
                       {"Floating Orb", "orb"}},
                      "Visual interface overlay style"),
        ui::pickerRow("Startup Behavior", sayriKey("ui.autostart_mode", "ui"),
                      {{"Start Liquid Glass UI & Daemon at login", "ui"},
                       {"Start background daemon only", "daemon"},
                       {"Do not start automatically", "off"}},
                      "When Sayri automatically launches"),
        ui::toggleRow("Always on Top", sayriKey("ui.always_on_top", "true", "b"),
                      "Keep Sayri assistant floating above other windows"),
        ui::toggleRow("Dismiss on Click Outside", sayriKey("ui.close_on_click_outside", "true", "b"),
                      "Automatically close Sayri when clicking elsewhere")
    };

    std::vector<Element> sections{
        ui::section({}, sayriActions),
        ui::section("Sayri Gateways & Connect", sayriGatewayRows),
        ui::section("Sayri Downloads & Models", sayriDownloadsRows),
        ui::section("Sayri Voice & Interaction", sayriVoiceRows),
        ui::section("Language Model (LLM Provider)", sayriLlmRows),
        ui::section("Interface & Behavior", sayriUiRows),
    };
    (void)disableExternal;
    (void)rows;
    return ui::page(sections);
}

// Apps ---------------------------------------------------------------------------------------------------------

namespace {

struct DefaultCategory {
    const char* title;
    const char* mime;
    std::vector<const char*> related;  ///< also claimed when the chosen app handles them
};

const DefaultCategory kDefaults[] = {
    {"Web", "x-scheme-handler/http", {"x-scheme-handler/https", "text/html", "application/xhtml+xml"}},
    {"Mail", "x-scheme-handler/mailto", {}},
    {"Calendar", "text/calendar", {}},
    {"Music", "audio/x-vorbis+ogg", {"audio/mpeg", "audio/flac", "audio/x-wav", "audio/mp4", "audio/ogg"}},
    {"Video", "video/x-ogm+ogg", {"video/mp4", "video/x-matroska", "video/webm", "video/quicktime"}},
    {"Photos", "image/jpeg", {"image/png", "image/gif", "image/webp", "image/jxl", "image/avif"}},
    {"Files", "inode/directory", {}},
    {"Text Editor", "text/plain", {}},
    {"Documents", "application/pdf", {}},
};

struct AppChoice {
    std::string id;
    std::string name;
};

std::vector<AppChoice> appsFor(const char* mime) {
    std::vector<AppChoice> out;
    GList* all = g_app_info_get_all_for_type(mime);
    for (GList* l = all; l; l = l->next) {
        auto* info = G_APP_INFO(l->data);
        const char* id = g_app_info_get_id(info);
        if (!id || std::any_of(out.begin(), out.end(), [&](const AppChoice& a) { return a.id == id; })) continue;
        out.push_back({id, g_app_info_get_display_name(info)});
    }
    g_list_free_full(all, g_object_unref);
    return out;
}

std::string defaultFor(const char* mime) {
    gx::Object<GAppInfo> info(g_app_info_get_default_for_type(mime, FALSE));
    const char* id = info ? g_app_info_get_id(info.get()) : nullptr;
    return id ? id : "";
}

void setDefault(const DefaultCategory& cat, const std::string& id, const Element& anchor) {
    if (gx::readOnly()) return;
    gx::Object<GDesktopAppInfo> info(g_desktop_app_info_new(id.c_str()));
    if (!info) return;
    GError* err = nullptr;
    if (!g_app_info_set_as_default_for_type(G_APP_INFO(info.get()), cat.mime, &err)) {
        ui::message(anchor, "Couldn't change the default app", err ? err->message : "");
        g_clear_error(&err);
        return;
    }
    for (const char* mime : cat.related) {
        auto handlers = appsFor(mime);
        if (std::any_of(handlers.begin(), handlers.end(), [&](const AppChoice& a) { return a.id == id; }))
            g_app_info_set_as_default_for_type(G_APP_INFO(info.get()), mime, nullptr);
    }
}

void onAppsChanged(GAppInfoMonitor* /*m*/, gpointer data) {
    auto* fn = static_cast<std::function<void()>*>(data);
    gx::toUi([fn] { (*fn)(); });
}

}  // namespace

Element appsPanel(Context& ctx) {
    auto card = std::make_shared<ui::DynamicSection>("Default Apps", "No apps are installed.");
    auto rebuild = std::make_shared<std::function<void()>>();
    *rebuild = [card, anchor = ctx.anchor] {
        std::vector<Element> rows;
        for (const auto& cat : kDefaults) {
            auto apps = appsFor(cat.mime);
            std::vector<std::string> names;
            int sel = -1;
            const std::string current = defaultFor(cat.mime);
            for (size_t i = 0; i < apps.size(); ++i) {
                names.push_back(apps[i].name);
                if (apps[i].id == current) sel = static_cast<int>(i);
            }
            if (sel < 0) {
                names.insert(names.begin(), "None");
                apps.insert(apps.begin(), AppChoice{});
                sel = 0;
            }
            auto picker = Picker(names, sel);
            picker.onChange([&cat, apps, anchor](int i) {
                if (!apps[static_cast<size_t>(i)].id.empty()) setDefault(cat, apps[static_cast<size_t>(i)].id, anchor);
            });
            if (apps.size() <= 1 && apps[0].id.empty()) picker.disabled();
            rows.push_back(FormRow(cat.title, picker));
        }
        card->setRows(rows);
    };
    (*rebuild)();
    // Installing or removing apps, or another program changing mimeapps.list, refreshes the pickers.
    g_signal_connect(g_app_info_monitor_get(), "changed", G_CALLBACK(onAppsChanged), new std::function<void()>(*rebuild));

    return ui::page({
        card->element(),
        desk::kde() ? kde::removableMediaSection()
                    : ui::section("Removable Media",
                                  {ui::toggleRow("Automatically Open Media", gx::Key("org.gnome.desktop.media-handling", "autorun-never"),
                                                 "Ask what to do when a disc or camera is connected", true),
                                   ui::toggleRow("Mount Drives Automatically", gx::Key("org.gnome.desktop.media-handling", "automount"))}),
    });
}

// Locations ------------------------------------------------------------------------------------------------

namespace {

/// The keys ~/.config/user-dirs.dirs can hold, in the order GNOME and Plasma list them. `fallback` is the
/// folder xdg-user-dirs creates by default (in English; the tool localises it on a fresh install).
struct UserDir {
    const char* key;
    const char* title;
    const char* fallback;
    Icon icon;
};

const UserDir kUserDirs[] = {
    {"XDG_DESKTOP_DIR", "Desktop", "Desktop", Icon::Display},
    {"XDG_DOCUMENTS_DIR", "Documents", "Documents", Icon::Document},
    {"XDG_DOWNLOAD_DIR", "Downloads", "Downloads", Icon::ArrowDownCircle},
    {"XDG_MUSIC_DIR", "Music", "Music", Icon::MusicNote},
    {"XDG_PICTURES_DIR", "Pictures", "Pictures", Icon::Photo},
    {"XDG_VIDEOS_DIR", "Videos", "Videos", Icon::Film},
    {"XDG_PUBLICSHARE_DIR", "Public", "Public", Icon::Share},
    {"XDG_TEMPLATES_DIR", "Templates", "Templates", Icon::DocOnDoc},
};

std::string userDirsFile() { return std::string(g_get_user_config_dir()) + "/user-dirs.dirs"; }

/// `$HOME/Desktop` is how xdg-user-dirs writes the value; expand it to a real path for display.
std::string expandDir(std::string v) {
    const std::string home = g_get_home_dir();
    for (size_t pos; (pos = v.find("$HOME")) != std::string::npos;) v.replace(pos, 5, home);
    return v;
}

std::string storedDir(const std::string& key) {
    std::ifstream in(userDirsFile());
    if (!in) return {};
    for (std::string line; std::getline(in, line);) {
        const std::string t = ui::trim(line);
        if (t.rfind(key + "=", 0) != 0) continue;
        std::string v = ui::trim(t.substr(key.size() + 1));
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        return expandDir(v);
    }
    return {};
}

/// Rewrites one line of user-dirs.dirs, keeping the comment header and the other keys.
void storeDir(const std::string& key, const std::string& path) {
    if (gx::readOnly()) return;
    std::vector<std::string> lines;
    bool replaced = false;
    {
        std::ifstream in(userDirsFile());
        for (std::string line; std::getline(in, line);) {
            if (ui::trim(line).rfind(key + "=", 0) == 0) {
                lines.push_back(key + "=\"" + path + "\"");
                replaced = true;
            } else {
                lines.push_back(line);
            }
        }
    }
    if (!replaced) lines.push_back(key + "=\"" + path + "\"");
    std::ofstream out(userDirsFile(), std::ios::trunc);
    for (const auto& l : lines) out << l << '\n';
}

}  // namespace

Element locationsPanel(Context& ctx) {
    auto card = std::make_shared<ui::DynamicSection>("Personal Folders", "No folders are configured.",
                                                    "Applications use these folders for documents, music and pictures.");
    auto rebuild = std::make_shared<std::function<void()>>();
    *rebuild = [card, rebuild, &app = ctx.app, &window = ctx.window] {
        std::vector<Element> rows;
        for (const auto& d : kUserDirs) {
            const std::string path = storedDir(d.key);
            const std::string fallback = std::string(g_get_home_dir()) + "/" + d.fallback;
            const bool custom = !path.empty() && path != fallback;
            auto value = Label(path.empty() ? "Not set" : path).secondary().font(TextStyle::Callout).lineLimit(1).maxWidth(220);
            auto choose = Button("Choose…").controlSize(ControlSize::Small);
            choose.onClick([&app, &window, key = std::string(d.key), rebuild] {
                app.openFolder([key, rebuild](std::vector<std::string> paths) {
                    if (paths.empty()) return;
                    storeDir(key, paths[0]);
                    (*rebuild)();
                }, &window);
            });
            auto reset = Button("Reset").style(ButtonStyle::Borderless).tooltip("Use the default folder").controlSize(ControlSize::Small);
            reset.onClick([key = std::string(d.key), fallback, rebuild] {
                storeDir(key, fallback);
                (*rebuild)();
            });
            reset.setHidden(!custom);
            rows.push_back(FormRow(HStack({ui::glyph(d.icon, 18, false), Label(d.title), Spacer(), value, reset, choose})
                                       .spacing(10)
                                       .align(Alignment::Center)));
        }
        card->setRows(rows);
    };
    (*rebuild)();
    return ui::page({card->element()});
}
