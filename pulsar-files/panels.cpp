#include "panels.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <uikit/app.hpp>
#include <uikit/i18n.hpp>

#include "applications.hpp"
#include "file_icons.hpp"
#include "spinner.hpp"
#include "viewer_tips.hpp"

namespace fs = std::filesystem;
using namespace uikit;
using namespace uikit::i18n;

namespace finder {

// --- CenteredPanel ---------------------------------------------------------------------------------

void CenteredPanel::present(WidgetHost& host) {
    if (m_shown) dismiss();
    m_shown = true;
    m_shownHost = &host;
    m_appear.set(0.0f);
    m_appear.animateTo(1.0f, host.time(), Transition{0.18f, Curve::EaseOut});
    host.showOverlay(shared_from_this());
    host.setFocus(this, false);
}

Rect CenteredPanel::placePopup(Size window, Size measured) {
    const float w = std::min(measured.width, window.width - 32);
    const float h = std::min(measured.height, window.height - 32);
    // Optically centred: a little above the middle.
    return {std::round((window.width - w) * 0.5f), std::round(std::max(16.0f, (window.height - h) * 0.42f)), w, h};
}

// --- AlertView -----------------------------------------------------------------------------------------

AlertView::AlertView(std::string title, std::string message, std::vector<AlertButton> buttons, bool caution)
    : CenteredPanel(Material::Popover), m_buttons(std::move(buttons)) {
    setPadding(Insets(24, 24, 22, 24));
    auto icon = Canvas([caution](Painter& p, const Rect& r) {
        const auto& c = theme().colors;
        if (caution) {
            p.fillTriangle({r.center().x, r.y + 2}, {r.right() - 1, r.bottom() - 3}, {r.x + 1, r.bottom() - 3}, c.yellow, 5);
            p.fillRoundedRect({r.center().x - 2.5f, r.y + r.height * 0.32f, 5, r.height * 0.32f}, 2.5f, Color::black(0.75f));
            p.fillCircle({r.center().x, r.y + r.height * 0.76f}, 2.8f, Color::black(0.75f));
        } else {
            drawFolderIcon(p, r);
        }
    });
    icon.frame(40, 40);
    auto titleLabel = Label(std::move(title)).font(TextStyle::Headline).textAlign(TextAlign::Center).maxWidth(304);
    auto messageLabel = Label(std::move(message)).font(TextStyle::Subheadline).textAlign(TextAlign::Center).maxWidth(304);
    std::vector<Element> row;
    for (size_t i = 0; i < m_buttons.size(); ++i) {
        auto b = Button(m_buttons[i].title).style(m_buttons[i].style).onClick([this, i] { choose(i); });
        b.fillWidth();
        row.emplace_back(b);
    }
    auto buttonRow = VStack(row).spacing(8);
    buttonRow.fillWidth();
    auto stack = VStack({icon, titleLabel, messageLabel, Spacer(4), buttonRow}).spacing(8).align(Alignment::Top);
    stack.width(304);
    addChild(stack.node());
}

void AlertView::show(WidgetHost& host) { present(host); }

void AlertView::choose(size_t index) {
    auto keep = shared_from_this();
    dismiss();
    if (index < m_buttons.size() && m_buttons[index].action) m_buttons[index].action();
}

bool AlertView::onKeyDown(const KeyEvent& e) {
    if (e.key == Key::Escape) {
        choose(0);
        return true;
    }
    if (e.key == Key::Enter) {
        choose(m_buttons.empty() ? 0 : m_buttons.size() - 1);
        return true;
    }
    return false;
}

void AlertView::drawPanel(Painter& p) { paintChildren(p); }

// --- OperationProgressPanel ----------------------------------------------------------------------------

OperationProgressPanel::OperationProgressPanel(std::function<void()> onCancel)
    : CenteredPanel(Material::Glass), m_onCancel(std::move(onCancel)) {}

void OperationProgressPanel::setOperation(std::string title, std::string item, double fraction, std::string detail) {
    m_title = std::move(title);
    m_item = std::move(item);
    m_fraction = std::clamp(fraction, 0.0, 1.0);
    m_detail = std::move(detail);
    invalidate();
}

Size OperationProgressPanel::measureContent(Size /*available*/) {
    return {420.0f, 115.0f};
}

void OperationProgressPanel::cancel() {
    if (m_onCancel) m_onCancel();
    dismiss();
}

bool OperationProgressPanel::onPointerDown(const PointerEvent& e) {
    float barX = frame().x + 60.0f;
    float barY = frame().y + 48.0f;
    float barW = frame().width - 100.0f;
    Rect cancelRect{barX + barW + 10.0f, barY - 7.0f, 20.0f, 20.0f};
    if (cancelRect.contains(e.position)) {
        cancel();
        return true;
    }
    return true;
}

void OperationProgressPanel::onPointerMove(const PointerEvent& e) {
    float barX = frame().x + 60.0f;
    float barY = frame().y + 48.0f;
    float barW = frame().width - 100.0f;
    Rect cancelRect{barX + barW + 10.0f, barY - 7.0f, 20.0f, 20.0f};
    bool hover = cancelRect.contains(e.position);
    if (hover != m_hoverCancel) {
        m_hoverCancel = hover;
        invalidate();
    }
}

void OperationProgressPanel::drawPanel(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const Rect r = frame();

    p.drawMaterial(r, 12.0f, Material::Glass);
    p.drawShadow(r, 12.0f, c.shadow.multipliedAlpha(0.6f), 20.0f, {0, 8});

    Rect iconRect{r.x + 18.0f, r.y + 20.0f, 28.0f, 28.0f};
    p.drawIcon(Icon::DocOnDoc, iconRect, c.accent);

    Font titleFont = t.font(TextStyle::Headline);
    titleFont.weight = FontWeight::Semibold;
    Rect titleRect{r.x + 60.0f, r.y + 18.0f, r.width - 90.0f, 20.0f};
    p.drawText(m_title, titleRect, titleFont, c.label);

    float barX = r.x + 60.0f;
    float barY = r.y + 48.0f;
    float barW = r.width - 100.0f;
    float barH = 6.0f;
    Rect trackRect{barX, barY, barW, barH};
    p.fillRoundedRect(trackRect, 3.0f, c.control);

    if (m_fraction > 0.001) {
        float fillW = std::max(6.0f, static_cast<float>(barW * m_fraction));
        Rect fillRect{barX, barY, fillW, barH};
        p.fillRoundedRect(fillRect, 3.0f, c.accent);
    }

    Rect cancelRect{barX + barW + 10.0f, barY - 7.0f, 20.0f, 20.0f};
    if (m_hoverCancel) p.fillCircle(cancelRect.center(), 9.5f, c.hover);
    p.strokeCircle(cancelRect.center(), 9.0f, c.secondaryLabel.multipliedAlpha(0.4f), 1.0f);
    p.drawIcon(Icon::Xmark, cancelRect.inset(4.5f), c.secondaryLabel, 1.2f);

    Font detailFont = t.font(TextStyle::Subheadline);
    Rect detailRect{barX, barY + 16.0f, barW, 20.0f};
    p.drawText(m_detail.empty() ? m_item : m_detail, detailRect, detailFont, c.secondaryLabel);
}

// --- QuickLookView -------------------------------------------------------------------------------------

namespace {
constexpr float kHeader = 44;
constexpr float kTextLine = 17;

std::string clockText(double seconds) {
    const int total = std::max(0, static_cast<int>(seconds));
    char buf[24];
    if (total >= 3600) std::snprintf(buf, sizeof(buf), "%d:%02d:%02d", total / 3600, (total / 60) % 60, total % 60);
    else std::snprintf(buf, sizeof(buf), "%d:%02d", total / 60, total % 60);
    return buf;
}

static std::string shellEscape(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}
}  // namespace

QuickLookView::QuickLookView(std::shared_ptr<Browser> browser)
    : CenteredPanel(Material::Popover), m_browser(std::move(browser)) {}

void QuickLookView::resetLoadState() {
    m_cancel->store(true);  // background work for the previous file stops; its results are ignored anyway
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    m_loading = m_loadFailed = false;
    m_pendingJobs = 0;
    m_anim.reset();
    m_animImage.reset();
    m_animFrame = 0;
    m_animNext = -1.0;
    m_isArchive = false;
    m_archive.reset();
    m_extractState = ExtractState::Idle;
    m_extractMessage.clear();
    m_hoverExtract = false;
    m_videoFinished = false;
}

void QuickLookView::beginJob() {
    ++m_pendingJobs;
    m_loading = true;
    m_loadFailed = false;
    requestAnimationFrame();
}

void QuickLookView::finishJob() {
    m_pendingJobs = std::max(0, m_pendingJobs - 1);
    m_loading = m_pendingJobs > 0;
    if (!m_loading && !m_image && !m_animImage && m_pdfPages.empty() && !m_archive) m_loadFailed = true;
    invalidateLayout();
    invalidate();
}

void QuickLookView::willDismiss() {
    if (m_doc) { removeChild(m_doc.get()); m_doc.reset(); }
    resetLoadState();
    m_loaded = false;  // reopening the same file must set the player up again (it is torn down below)
    if (m_player) {
        m_player->pause();
        m_player->close();
        m_player.reset();
    }
    m_videoTexture.reset();
    m_videoTextures[0].reset();
    m_videoTextures[1].reset();
    m_shownFrame = {};
    m_prevFrame = {};
    if (!m_pdfTempDir.empty()) {
        std::error_code ec;
        fs::remove_all(m_pdfTempDir, ec);
        m_pdfTempDir.clear();
    }
    m_pdfPages.clear();
}

QuickLookView::~QuickLookView() {
    willDismiss();
}

void QuickLookView::setEntry(const FileEntry& e) {
    const bool same = m_loaded && e.path == m_entry.path && e.modified == m_entry.modified;
    m_entry = e;
    if (same) return;
    m_loaded = true;

    if (m_player) {
        m_player->close();
        m_player.reset();
    }
    m_videoTexture.reset();
    m_videoTextures[0].reset();
    m_videoTextures[1].reset();
    m_shownFrame = {};
    m_prevFrame = {};
    resetLoadState();
    m_isVideo = false;
    m_videoPaused = false;
    m_isAudio = false;
    m_media = {};
    m_cover.reset();
    m_mediaError.clear();
    m_seekDragging = m_volumeDragging = false;

    if (!m_pdfTempDir.empty()) {
        std::error_code ec;
        fs::remove_all(m_pdfTempDir, ec);
        m_pdfTempDir.clear();
    }
    m_pdfPages.clear();
    m_isPdf = false;

    m_image.reset();
    m_lines.clear();
    m_scroll = 0;
    m_physics.setOffset({});
    m_isText = false;
    m_childCount = 0;
    if (m_doc) { removeChild(m_doc.get()); m_doc.reset(); }

    if (startDocument(e)) {
        // Image or PDF: the plugin view does everything.
    } else if (e.isDir) {
        if (m_browser->listing) m_childCount = m_browser->listing(e.path).size();
    } else if (e.kind == FileKind::Video || e.kind == FileKind::Audio) {
        m_videoPaused = false;
        m_player = std::make_unique<MediaPlayer>();
        std::string err;
        const bool opened = m_player->open(e.path, err);
        if (opened && m_player->hasVideo()) {
            m_isVideo = true;
            m_player->play();
        } else {
            // Audio files (and videos with no picture) get the player card; a file that can't be opened gets
            // its error state instead of a frozen black box.
            m_isAudio = true;
            setupAudio(opened, err);
        }
    } else if (e.kind == FileKind::Pdf) {
        m_isPdf = true;
        beginJob();  // the pdftoppm pages
        if (m_browser->previews) {
            std::weak_ptr<Widget> weak = weak_from_this();
            m_browser->previews->loadLarge(e.path, 1600, [this, weak, path = e.path](std::shared_ptr<ImageData> img) {
                if (!weak.lock() || m_entry.path != path) return;
                if (m_pdfPages.empty() && img) {
                    m_pdfPages.push_back(img);
                    invalidateLayout();
                    invalidate();
                }
            });
        }
        std::string pdfPath = e.path;
        char tempPattern[] = "/tmp/pulsar-files_pdf_XXXXXX";
        if (char* d = mkdtemp(tempPattern)) {
            m_pdfTempDir = d;
            std::string tempDir = m_pdfTempDir;
            std::weak_ptr<Widget> weak = weak_from_this();
            std::thread([this, weak, pdfPath, tempDir] {
                std::string escPdf = shellEscape(pdfPath);
                std::string escOut = shellEscape(tempDir + "/p");

                auto loadPages = [&tempDir]() {
                    std::vector<std::pair<int, std::string>> pagesWithNum;
                    std::error_code ec;
                    for (const auto& entry : fs::directory_iterator(tempDir, ec)) {
                        if (entry.is_regular_file(ec)) {
                            std::string fn = entry.path().filename().string();
                            if (fn.rfind("p-", 0) == 0 && fn.ends_with(".png")) {
                                std::string numStr = fn.substr(2, fn.size() - 6);
                                try {
                                    int pNum = std::stoi(numStr);
                                    pagesWithNum.emplace_back(pNum, entry.path().string());
                                } catch (...) {}
                            }
                        }
                    }
                    std::sort(pagesWithNum.begin(), pagesWithNum.end(), [](const auto& a, const auto& b) {
                        return a.first < b.first;
                    });
                    std::vector<std::shared_ptr<ImageData>> loaded;
                    for (const auto& item : pagesWithNum) {
                        if (auto img = ImageData::load(item.second)) {
                            loaded.push_back(img);
                        }
                    }
                    return loaded;
                };

                // Fast initial batch: render first 5 pages immediately
                std::string cmd1 = "pdftoppm -png -r 110 -f 1 -l 5 " + escPdf + " " + escOut + " 2>/dev/null";
                (void)std::system(cmd1.c_str());
                auto initialPages = loadPages();
                if (initialPages.empty()) {
                    // pdftoppm produced nothing (damaged, password protected, or not installed): stop the spinner.
                    App::current().post([this, weak, pdfPath] {
                        if (!weak.lock() || m_entry.path != pdfPath) return;
                        finishJob();
                    });
                } else {
                    App::current().post([this, weak, pages = std::move(initialPages), pdfPath] {
                        if (!weak.lock() || m_entry.path != pdfPath) return;
                        m_pdfPages = std::move(pages);
                        finishJob();
                        invalidateLayout();
                        invalidate();
                    });
                }

                // Batch 2: remaining pages up to 100
                std::string cmd2 = "pdftoppm -png -r 110 -f 6 -l 100 " + escPdf + " " + escOut + " 2>/dev/null";
                (void)std::system(cmd2.c_str());
                auto allPages = loadPages();
                if (allPages.size() > 5) {
                    App::current().post([this, weak, pages = std::move(allPages), pdfPath] {
                        if (!weak.lock() || m_entry.path != pdfPath) return;
                        m_pdfPages = std::move(pages);
                        invalidateLayout();
                        invalidate();
                    });
                }
            }).detach();
        }
    } else if (e.kind == FileKind::Archive) {
        m_isArchive = true;
        startArchiveListing();
    } else if (hasPagePreview(e)) {
        std::weak_ptr<Widget> weak = weak_from_this();
        if (m_browser->previews) {
            beginJob();
            if (e.kind == FileKind::Image && mayBeAnimated(e.path)) startAnimation();
            m_browser->previews->loadLarge(e.path, 2560, [this, weak, path = e.path](std::shared_ptr<ImageData> img) {
                if (!weak.lock() || m_entry.path != path) return;
                if (img) m_image = std::move(img);
                finishJob();
            });
        }
    } else if (isTextLike(e) || e.size < 256 * 1024) {
        m_isText = true;
        std::ifstream file(e.path);
        std::string line;
        int count = 0;
        constexpr int kMaxLines = 300;
        while (count < kMaxLines && std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string expanded;
            for (char ch : line) {
                if (ch == '\t') expanded += "    ";
                else expanded.push_back(ch);
            }
            m_lines.push_back(std::move(expanded));
            ++count;
        }
    }
    invalidateLayout();
}

void QuickLookView::setupAudio(bool playerOpened, const std::string& /*error*/) {
    m_media = probeMedia(m_entry.path, true);
    if (!m_media.cover.empty()) m_cover = ImageData::decode(m_media.cover);
    if (playerOpened) {
        m_player->setVolume(m_volume);
        m_player->play();
    } else {
        m_player.reset();
        if (m_entry.size == 0) m_mediaError = tr("This audio file is empty.");
        else if (m_media.ok) m_mediaError = tr("Playback isn't available on this device.");
        else m_mediaError = tr("This file can't be played. It may be damaged or in an unsupported format.");
    }
}

// --- Animated pictures -------------------------------------------------------------------------------------

void QuickLookView::startAnimation() {
    beginJob();
    std::weak_ptr<Widget> weak = weak_from_this();
    std::thread([this, weak, path = m_entry.path, cancel = m_cancel] {
        std::shared_ptr<AnimatedImage> anim = decodeAnimation(path, *cancel);
        App::current().post([this, weak, path, anim = std::move(anim)]() mutable {
            if (!weak.lock() || m_entry.path != path) return;
            if (anim) {
                m_animImage = ImageData::create(anim->width, anim->height);
                m_animImage->update(anim->frames[0]);
                if (!m_image) m_image = m_animImage;  // lays the panel out for the picture
                m_anim = std::move(anim);
                m_animFrame = 0;
                m_animNext = -1.0;
            }
            finishJob();
        });
    }).detach();
}

// Advances to the frame due now. The host is woken for the next change instead of redrawing at the display rate.
void QuickLookView::updateAnimation() {
    if (!m_anim || !m_animImage || m_anim->frames.size() < 2) return;
    const double t = now();
    if (m_animNext < 0) m_animNext = t + m_anim->delays[0];
    bool changed = false;
    int guard = 0;
    while (t >= m_animNext && guard++ < 64) {
        m_animFrame = (m_animFrame + 1) % m_anim->frames.size();
        m_animNext += m_anim->delays[m_animFrame];
        changed = true;
    }
    if (t >= m_animNext) m_animNext = t + m_anim->delays[m_animFrame];  // fell far behind (window hidden): resync
    if (changed) m_animImage->update(m_anim->frames[m_animFrame]);
    if (host()) host()->scheduleFrame(m_animNext);
}

// --- Archives ----------------------------------------------------------------------------------------------

namespace {
constexpr float kArchiveRow = 24;
constexpr std::size_t kArchiveMaxItems = 4000;
}  // namespace

void QuickLookView::startArchiveListing() {
    beginJob();
    std::weak_ptr<Widget> weak = weak_from_this();
    std::thread([this, weak, path = m_entry.path, cancel = m_cancel] {
        auto listing = std::make_shared<ArchiveListing>(listArchive(path, kArchiveMaxItems, *cancel));
        App::current().post([this, weak, path, listing] {
            if (!weak.lock() || m_entry.path != path) return;
            m_archive = listing;
            m_scroll = 0;
            m_physics.setOffset({});
            finishJob();
        });
    }).detach();
}

void QuickLookView::startExtraction() {
    if (m_extractState == ExtractState::Running || !m_archive || !m_archive->ok) return;
    m_extractState = ExtractState::Running;
    m_extractMessage.clear();
    requestAnimationFrame();
    std::weak_ptr<Widget> weak = weak_from_this();
    std::thread([this, weak, path = m_entry.path, cancel = m_cancel] {
        const ExtractResult r = extractArchive(path, *cancel);
        App::current().post([this, weak, path, r] {
            if (!weak.lock() || m_entry.path != path) return;
            m_extractState = r.ok ? ExtractState::Done : ExtractState::Failed;
            if (r.ok) {
                std::string name = fs::path(r.destination).filename().string();
                m_extractMessage = tr("Extracted to “%1”");
                if (auto at = m_extractMessage.find("%1"); at != std::string::npos) m_extractMessage.replace(at, 2, name);
            } else {
                m_extractMessage = r.error == "cancelled" ? std::string() : r.error;
                if (m_extractMessage.empty() && r.error != "cancelled") m_extractMessage = tr("Couldn't extract this archive.");
            }
            invalidate();
        });
    }).detach();
}

QuickLookView::ArchiveLayout QuickLookView::archiveLayout() const {
    const Rect b = body();
    ArchiveLayout l;
    l.summary = {b.x + 20, b.y + 10, b.width - 40, 20};
    const float footer = 56;
    l.list = {b.x, b.y + 40, b.width, std::max(40.0f, b.height - 40 - footer)};
    const float btnW = 132;
    l.extract = {b.right() - 20 - btnW, b.bottom() - footer + 14, btnW, 30};
    l.status = {b.x + 20, b.bottom() - footer + 14, std::max(40.0f, b.width - btnW - 60), 30};
    return l;
}

float QuickLookView::archiveMaxScroll() const {
    const std::size_t rows = m_archive ? m_archive->items.size() + (m_archive->totalCount > m_archive->items.size() ? 1 : 0) : 0;
    return std::max(0.0f, static_cast<float>(rows) * kArchiveRow + 8 - archiveLayout().list.height);
}

QuickLookView::AudioLayout QuickLookView::audioLayout() const {
    const Rect b = body();
    AudioLayout l;
    const float side = std::clamp(std::min(b.height - 190.0f, b.width - 120.0f), 96.0f, 200.0f);
    l.cover = {b.center().x - side * 0.5f, b.y + 22.0f, side, side};
    const float barW = std::min(b.width - 48.0f, 440.0f);
    const float barX = b.center().x - barW * 0.5f;
    const float rowY = b.bottom() - 54.0f;
    l.play = {barX, rowY - 4.0f, 40.0f, 40.0f};
    l.elapsed = {l.play.right() + 8.0f, rowY + 8.0f, 44.0f, 16.0f};
    const float volW = 70.0f;
    l.volume = {barX + barW - volW, rowY + 8.0f, volW, 16.0f};
    l.speaker = {l.volume.x - 22.0f, rowY + 8.0f, 16.0f, 16.0f};
    l.remaining = {l.speaker.x - 54.0f, rowY + 8.0f, 48.0f, 16.0f};
    l.track = {l.elapsed.right() + 4.0f, rowY + 6.0f, l.remaining.x - l.elapsed.right() - 8.0f, 20.0f};
    return l;
}

void QuickLookView::toggleAudioPlayback() {
    if (!m_player) return;
    if (m_player->isPlaying() && !m_player->ended()) m_player->pause();
    else m_player->play();  // restarts from the beginning once it has ended
    requestAnimationFrame();
    invalidate();
}

void QuickLookView::seekFromX(float x) {
    if (!m_player || m_player->duration() <= 0) return;
    const Rect t = audioLayout().track;
    m_player->seek(std::clamp((x - t.x) / t.width, 0.0f, 1.0f) * static_cast<float>(m_player->duration()));
    requestAnimationFrame();
    invalidate();
}

void QuickLookView::volumeFromX(float x) {
    const Rect v = audioLayout().volume;
    m_volume = std::clamp((x - v.x) / v.width, 0.0f, 1.0f);
    if (m_player) m_player->setVolume(m_volume);
    invalidate();
}

Size QuickLookView::measureContent(Size /*available*/) {
    Size window = host() ? host()->windowSize() : Size{1000, 700};
    const float maxW = std::max(320.0f, window.width * 0.82f);
    const float maxH = std::max(260.0f, window.height * 0.84f);
    if (m_doc) {
        const float pw = m_doc->naturalWidth(), ph = m_doc->naturalHeight();
        if (m_doc->isPaged() || pw <= 0) return {std::min(maxW, 760.0f), std::min(maxH, 680.0f)};
        const float k = std::min({maxW / pw, (maxH - kHeader) / ph, 1.0f});
        return {std::max(420.0f, pw * k), std::max(300.0f, ph * k + kHeader)};
    }
    if (m_isVideo) {
        float aspect = (m_player && m_player->isOpen() && m_player->aspect() > 0.1) ? static_cast<float>(m_player->aspect()) : (16.0f / 9.0f);
        float w = std::min(maxW, 800.0f);
        float h = w / aspect + kHeader;
        if (h > maxH) {
            h = maxH;
            w = (h - kHeader) * aspect;
        }
        return {std::max(360.0f, w), std::max(260.0f, h)};
    }
    if (m_isAudio) return {std::min(maxW, 520.0f), std::min(maxH, 470.0f)};
    if (m_isPdf) {
        return {std::min(maxW, 760.0f), std::min(maxH, 680.0f)};
    }
    if (m_image && m_image->width() > 0) {
        const float iw = static_cast<float>(m_image->originalWidth());
        const float ih = static_cast<float>(m_image->originalHeight());
        const float k = std::min({maxW / iw, (maxH - kHeader) / ih, 1.0f});
        return {std::max(360.0f, iw * k), std::max(240.0f, ih * k + kHeader)};
    }
    if (m_isText) return {std::min(maxW, 760.0f), std::min(maxH, 640.0f)};
    if (m_isArchive) return {std::min(maxW, 620.0f), std::min(maxH, 520.0f)};
    return {std::min(maxW, 520.0f), std::min(maxH, 400.0f)};
}

Rect QuickLookView::closeRect() const { return {frame().x + 14, frame().y + kHeader * 0.5f - 7, 14, 14}; }

Rect QuickLookView::openRect() const {
    return {frame().right() - 120, frame().y + (kHeader - 26) * 0.5f, 108, 26};
}

Rect QuickLookView::maximizeRect() const {
    return {frame().right() - 120 - 38, frame().y + (kHeader - 26) * 0.5f, 30, 26};
}

void QuickLookView::arrangeContent(const Rect& content) {
    Widget::arrangeContent(content);
    if (m_doc) m_doc->arrange(body());
}

bool QuickLookView::startDocument(const FileEntry& e) {
    if (e.isDir) return false;
    static const char* const kStatic[] = {"png", "jpg", "jpeg", "bmp", "tga", "pdf"};
    if (std::none_of(std::begin(kStatic), std::end(kStatic), [&](const char* x) { return e.ext == x; })) return false;
    const PluginInfo* plugin = PluginRegistry::instance().find(mimeTypeFor(e.path), e.ext, "preview");
    if (!plugin) return false;
    m_doc = std::make_shared<DocumentView>(DocumentView::Mode::Preview, *plugin);
    m_doc->onLoaded = [this] { invalidateLayout(); };
    addChild(m_doc);
    m_doc->open(e.path);
    return true;
}

Rect QuickLookView::body() const { return Rect::fromLTRB(frame().x, frame().y + kHeader, frame().right(), frame().bottom()); }

// Like the Player app, take the next decoded frame and upload it at the very start of the frame, before the
// panel's glass material (and the window's) blur the scene: those passes split the render pass, and uploading the
// video in the middle of that is what made the preview show a stale frame.
void QuickLookView::updateVideoFrame() {
    if (!m_isVideo || !m_player || !m_player->isOpen()) return;
    MediaPlayer::Frame f;
    if (!m_player->takeFrame(f)) return;
    const int next = 1 - m_videoTexIndex;
    if (!m_videoTextures[next]) m_videoTextures[next] = VideoTexture::create();
    if (f.uploadTo(*m_videoTextures[next])) {
        m_videoTexIndex = next;
        m_videoTexture = m_videoTextures[next];
        m_prevFrame = std::move(m_shownFrame);
        m_shownFrame = std::move(f);
    } else {
        m_player->disableZeroCopy();
    }
}

// Test-only (documented in NOTES.md): FINDER_TEST_WHEEL=<n> sends n wheel notches (40 pt each, like the window
// produces) to a PDF preview once its pages are loaded and prints the resulting scroll distance to stderr.
void QuickLookView::runScrollTestHook() {
    static const char* env = std::getenv("FINDER_TEST_WHEEL");
    if (!env || m_testHookDone || !m_isPdf || m_pdfPages.size() < 2) return;
    if (m_testNotches == 0) {
        if (++m_testFrames < 40) {
            requestAnimationFrame();
            return;
        }
        m_testNotches = std::max(1, std::atoi(env));
        m_testStart = m_scroll;
        for (int i = 0; i < m_testNotches; ++i) onScroll({.position = frame().center(), .delta = {0, 40.0f}, .precise = false});
        requestAnimationFrame();
        return;
    }
    if (m_physics.isAnimating()) {
        requestAnimationFrame();
        return;
    }
    const PdfLayout lay = pdfLayout();
    std::fprintf(stderr, "FINDER_TEST wheel notches=%d moved=%.1f px (%.1f per notch) pages=%zu pageH=%.0f viewH=%.0f page=%d\n", m_testNotches,
                 m_scroll - m_testStart, (m_scroll - m_testStart) / m_testNotches, m_pdfPages.size(), lay.height.empty() ? 0.0f : lay.height[0],
                 body().height, pdfCurrentPage(lay));
    m_testHookDone = true;
}

void QuickLookView::draw(Painter& p) {
    runScrollTestHook();
    // Test-only (documented in NOTES.md): FINDER_TEST_EXTRACT=1 presses "Extract" once the archive listing is shown.
    static const bool testExtract = std::getenv("FINDER_TEST_EXTRACT") != nullptr;
    if (testExtract && m_isArchive && m_archive && m_archive->ok && m_extractState == ExtractState::Idle) startExtraction();
    updateVideoFrame();
    updateAnimation();
    CenteredPanel::draw(p);
}

void QuickLookView::drawPanel(Painter& p) {
    const Theme& t = theme();
    const auto& c = t.colors;
    const Rect r = frame();
    const float px = 1.0f / p.scale();

    // Header: close button, title, "Open" button.
    m_tips.clear();
    const Rect close = closeRect();
    m_tips.push_back({close, tipText(Tip::PreviewClose)});
    p.fillCircle(close.center(), 7, m_hover == 0 ? c.red : c.fill);
    p.drawIcon(Icon::Xmark, close.inset(3.5f), m_hover == 0 ? Color::black(0.6f) : c.secondaryLabel, 1.4f);
    const Font titleFont = t.font(TextStyle::Headline);
    const Rect titleArea{r.x + 130, r.y, r.width - 260, kHeader};
    p.drawText(truncateMiddle(p, m_entry.name, titleFont, titleArea.width), titleArea, titleFont, c.label, TextAlign::Center);
    if (m_doc) {
        const Rect mx = maximizeRect();
        m_tips.push_back({mx, tipText(Tip::PreviewMaximize)});
        if (m_hover == 2) p.fillRoundedRect(mx, mx.height * 0.5f, c.hover);
        p.drawIcon(Icon::Expand, mx.inset(6.0f), c.label);
    }
    const Rect open = openRect();
    m_tips.push_back({open, tipText(Tip::PreviewOpen)});
    if (m_hover == 1) p.fillRoundedRect(open, open.height * 0.5f, c.hover);
    p.drawIcon(Icon::ArrowUpRight, {open.x + 10, open.center().y - 7, 14, 14}, c.label);
    p.drawText(tr("Open"), {open.x + 30, open.y, open.width - 30, open.height}, t.font(TextStyle::Body), c.label);
    p.fillRect({r.x, p.snap(r.y + kHeader) - px, r.width, px}, c.separator);

    const Rect b = body();
    p.pushClip(b);

    if (m_doc) {
        m_doc->paint(p);
    } else if (m_isVideo) {
        // The frame was already taken and uploaded by draw() before the panel's blur passes (see there).
        p.fillRect(b, Color::black());
        if (m_videoTexture && !m_videoTexture->isEmpty()) {
            float aspect = (m_player && m_player->aspect() > 0.1) ? static_cast<float>(m_player->aspect()) : (16.0f / 9.0f);
            float vw = b.width;
            float vh = vw / aspect;
            if (vh > b.height) {
                vh = b.height;
                vw = vh * aspect;
            }
            Rect videoRect{b.center().x - vw * 0.5f, b.center().y - vh * 0.5f, vw, vh};
            p.drawVideo(videoRect, *m_videoTexture, 0.0f, 1.0f);
        } else if (m_image && m_image->width() > 0) {
            const float iw = static_cast<float>(m_image->width());
            const float ih = static_cast<float>(m_image->height());
            const float k = std::min(b.width / iw, b.height / ih);
            Rect pic{b.center().x - iw * k * 0.5f, b.center().y - ih * k * 0.5f, iw * k, ih * k};
            p.drawImage(pic, *m_image);
        } else {
            drawSpinner(p, b.center(), 16.0f, Color::white(0.8f), now());
            requestAnimationFrame();
        }

        // Floating Liquid Glass video HUD controls (Player design)
        const float hudW = 420.0f;
        const float hudH = 50.0f;
        const float hudR = 25.0f;
        Rect hudRect{b.center().x - hudW * 0.5f, b.bottom() - 56.0f, hudW, hudH};
        p.drawShadow(hudRect, hudR, Color::black(0.45f), 24.0f, {0, 8});
        // Flat translucent fill instead of a Material: a Material blurs the framebuffer behind it, and doing
        // that over a video that changes every frame makes the preview flicker. The cheap fill is stable.
        p.fillRoundedRect(hudRect, hudR, Color::white(0.14f));
        p.fillRoundedRect(hudRect.inset(1.0f), hudR - 1.0f, Color::rgb8(28, 28, 32, 0.78f));

        double pos = m_player ? m_player->position() : 0;
        const double dur = m_player ? m_player->duration() : 0;
        // Reached the end: freeze the clock (a silent video's wall clock would keep counting past the duration),
        // show the full bar and let the play button start it over.
        if (m_player && !m_videoFinished && (m_player->ended() || (dur > 0 && pos >= dur - 0.05))) {
            m_videoFinished = true;
            m_videoPaused = true;
            m_player->pause();
        }
        if (dur > 0) pos = m_videoFinished ? dur : std::min(pos, dur);

        // Skip back (-10s) button
        Rect backBtn{hudRect.x + 16.0f, hudRect.center().y - 14.0f, 28.0f, 28.0f};
        m_tips.push_back({backBtn, tipText(Tip::VideoBack)});
        if (backBtn.contains(m_pointerPos)) p.fillCircle(backBtn.center(), 14.0f, Color::white(0.12f));
        p.drawIcon(Icon::SkipBack, {backBtn.center().x - 9.0f, backBtn.center().y - 9.0f, 18.0f, 18.0f}, Color::white(0.95f), 1.15f);

        // Play / Pause button
        Icon playIcon = m_videoPaused ? Icon::Play : Icon::Pause;
        Rect playBtn{hudRect.x + 52.0f, hudRect.center().y - 16.0f, 32.0f, 32.0f};
        m_tips.push_back({playBtn, tipText(m_videoPaused ? Tip::Play : Tip::Pause)});
        if (playBtn.contains(m_pointerPos)) p.fillCircle(playBtn.center(), 16.0f, Color::white(0.14f));
        p.drawIcon(playIcon, {playBtn.center().x - 11.0f, playBtn.center().y - 11.0f, 22.0f, 22.0f}, Color::white(), 1.15f);

        // Skip forward (+10s) button
        Rect fwdBtn{hudRect.x + 92.0f, hudRect.center().y - 14.0f, 28.0f, 28.0f};
        m_tips.push_back({fwdBtn, tipText(Tip::VideoForward)});
        if (fwdBtn.contains(m_pointerPos)) p.fillCircle(fwdBtn.center(), 14.0f, Color::white(0.12f));
        p.drawIcon(Icon::SkipForward, {fwdBtn.center().x - 9.0f, fwdBtn.center().y - 9.0f, 18.0f, 18.0f}, Color::white(0.95f), 1.15f);

        // Elapsed time
        int pMin = static_cast<int>(pos) / 60, pSec = static_cast<int>(pos) % 60;
        char elapsedBuf[16];
        std::snprintf(elapsedBuf, sizeof(elapsedBuf), "%d:%02d", pMin, pSec);
        Rect elapsedRect{hudRect.x + 128.0f, hudRect.center().y - 8.0f, 40.0f, 16.0f};
        p.drawText(elapsedBuf, elapsedRect, t.font(TextStyle::Caption), Color::white(0.85f), TextAlign::Center);

        // TrackBar timeline
        Rect track{hudRect.x + 174.0f, hudRect.center().y - 2.5f, 180.0f, 5.0f};
        float th = (track.contains(m_pointerPos) || m_videoDragging) ? 7.0f : 4.0f;
        Rect trackBar{track.x, track.center().y - th * 0.5f, track.width, th};
        p.fillRoundedRect(trackBar, th * 0.5f, Color::white(0.22f));
        if (dur > 0) {
            float progress = static_cast<float>(pos / dur);
            Rect filled{trackBar.x, trackBar.y, trackBar.width * std::clamp(progress, 0.0f, 1.0f), trackBar.height};
            p.fillRoundedRect(filled, th * 0.5f, Color::white(0.95f));
            Point knob{filled.right(), track.center().y};
            p.fillCircle(knob, (th > 5.0f) ? 6.0f : 4.5f, Color::white());
        }

        // Time bubble tooltip over timeline on hover
        if (m_videoHoverX >= track.x && m_videoHoverX <= track.right() && dur > 0) {
            float f = std::clamp((m_videoHoverX - track.x) / track.width, 0.0f, 1.0f);
            int bSec = static_cast<int>(f * dur);
            char bBuf[16];
            std::snprintf(bBuf, sizeof(bBuf), "%d:%02d", bSec / 60, bSec % 60);
            Font bFont = t.font(TextStyle::Caption);
            bFont.weight = FontWeight::Medium;
            float bw = p.measureText(bBuf, bFont) + 16.0f;
            Rect bRect{std::clamp(m_videoHoverX - bw * 0.5f, hudRect.x, hudRect.right() - bw), hudRect.y - 28.0f, bw, 22.0f};
            p.drawShadow(bRect, 6.0f, Color::black(0.4f), 8.0f, {0, 2});
            p.fillRoundedRect(bRect, 6.0f, Color::rgb8(36, 36, 40, 0.95f));
            p.drawText(bBuf, bRect, bFont, Color::white(), TextAlign::Center);
        }

        // Remaining time
        int remSec = std::max(0, static_cast<int>(dur - pos));
        int rMin = remSec / 60, rSec = remSec % 60;
        char remBuf[16];
        std::snprintf(remBuf, sizeof(remBuf), "-%d:%02d", rMin, rSec);
        Rect remRect{hudRect.right() - 56.0f, hudRect.center().y - 8.0f, 44.0f, 16.0f};
        p.drawText(remBuf, remRect, t.font(TextStyle::Caption), Color::white(0.85f), TextAlign::Leading);

        if (m_player && ((m_player->isPlaying() && !m_videoFinished) || m_player->isSeeking())) {
            requestAnimationFrame();
        }
    } else if (m_isAudio) {
        const AudioLayout l = audioLayout();
        p.fillRect(b, c.contentBackground);
        // Artwork: the embedded cover, else the large music tile.
        if (m_cover && m_cover->width() > 0) {
            const float iw = static_cast<float>(m_cover->width()), ih = static_cast<float>(m_cover->height());
            const float k = std::min(l.cover.width / iw, l.cover.height / ih);
            Rect pic{l.cover.center().x - iw * k * 0.5f, l.cover.center().y - ih * k * 0.5f, iw * k, ih * k};
            p.drawShadow(pic, 8, Color::black(t.isDark() ? 0.5f : 0.25f), 18, {0, 6});
            p.drawImage(pic, *m_cover, 8);
        } else {
            FileEntry tile = m_entry;
            tile.kind = FileKind::Audio;  // an audio-only .mp4/.webm gets the music tile, not the film one
            drawFileIcon(p, l.cover, tile);
        }
        // Title, artist - album, format.
        float y = l.cover.bottom() + 16.0f;
        const float textW = b.width - 48.0f;
        const std::string title = m_media.title.empty() ? m_entry.name : m_media.title;
        const Font titleFont = t.font(TextStyle::Title3).withWeight(FontWeight::Semibold);
        p.drawText(truncateEnd(p, title, titleFont, textW), {b.x + 24, y, textW, 26}, titleFont, c.label, TextAlign::Center);
        y += 28.0f;
        const Font small = t.font(TextStyle::Subheadline);
        std::string sub = m_media.artist;
        if (!m_media.album.empty()) sub += (sub.empty() ? "" : " \xE2\x80\x94 ") + m_media.album;
        if (!sub.empty()) {
            p.drawText(truncateEnd(p, sub, small, textW), {b.x + 24, y, textW, 18}, small, c.secondaryLabel, TextAlign::Center);
            y += 20.0f;
        }
        std::string fmt = m_media.codec;
        if (m_media.sampleRate > 0) {
            char rate[24];
            std::snprintf(rate, sizeof(rate), "%.1f kHz", m_media.sampleRate / 1000.0);
            fmt += (fmt.empty() ? "" : " · ") + std::string(rate);
        }
        if (m_media.channels > 0) fmt += (fmt.empty() ? "" : " · ") + (m_media.channels == 1 ? tr("Mono") : m_media.channels == 2 ? tr("Stereo") : std::to_string(m_media.channels) + " " + tr("channels"));
        if (!fmt.empty() && y + 18 < l.play.y) {
            p.drawText(truncateEnd(p, fmt, small, textW), {b.x + 24, y, textW, 18}, small, c.tertiaryLabel, TextAlign::Center);
        }

        if (!m_mediaError.empty()) {
            p.drawText(truncateEnd(p, m_mediaError, small, b.width - 40.0f), {b.x + 20, l.play.y + 10.0f, b.width - 40.0f, 20}, small,
                       c.red, TextAlign::Center);
        } else if (m_player) {
            const double pos = m_player->position();
            const double dur = m_player->duration();
            const bool playing = m_player->isPlaying() && !m_player->ended();
            if (playing || m_player->isSeeking() || m_seekDragging) requestAnimationFrame();
            // Play / pause.
            m_tips.push_back({l.play, tipText(playing ? Tip::Pause : Tip::Play)});
            m_tips.push_back({l.track, tipText(Tip::Seek)});
            m_tips.push_back({l.speaker, tipText(Tip::Volume)});
            m_tips.push_back({l.volume, tipText(Tip::Volume)});
            if (l.play.contains(m_pointerPos)) p.fillCircle(l.play.center(), 20.0f, c.hover);
            p.drawIcon(playing ? Icon::Pause : Icon::Play, l.play.inset(9.0f), c.label, 1.15f);
            // Elapsed, seek bar, remaining.
            const Font cap = t.font(TextStyle::Caption);
            p.drawText(clockText(pos), l.elapsed, cap, c.secondaryLabel, TextAlign::Trailing);
            const bool hot = l.track.contains(m_pointerPos) || m_seekDragging;
            const float th = hot ? 6.0f : 4.0f;
            const Rect bar{l.track.x, l.track.center().y - th * 0.5f, l.track.width, th};
            p.fillRoundedRect(bar, th * 0.5f, c.fill);
            if (dur > 0) {
                const float f = std::clamp(static_cast<float>(pos / dur), 0.0f, 1.0f);
                p.fillRoundedRect({bar.x, bar.y, std::max(th, bar.width * f), th}, th * 0.5f, c.label.multipliedAlpha(0.85f));
                if (hot) p.fillCircle({bar.x + bar.width * f, bar.center().y}, 6.0f, c.label);
            }
            p.drawText(dur > 0 ? "-" + clockText(dur - pos) : std::string("--:--"), l.remaining, cap, c.secondaryLabel);
            // Volume.
            p.drawIcon(m_volume <= 0.001f ? Icon::SpeakerSlash : Icon::Speaker, l.speaker, c.secondaryLabel, 1.1f);
            const Rect vb{l.volume.x, l.volume.center().y - 2.0f, l.volume.width, 4.0f};
            p.fillRoundedRect(vb, 2.0f, c.fill);
            p.fillRoundedRect({vb.x, vb.y, vb.width * m_volume, 4.0f}, 2.0f, c.secondaryLabel);
            p.fillCircle({vb.x + vb.width * m_volume, vb.center().y}, m_volumeDragging ? 6.0f : 5.0f, c.label);
        }
    } else if (m_isPdf) {
        p.fillRect(b, c.contentBackground);

        if (!m_pdfPages.empty()) {
            if (m_physics.isAnimating()) {
                if (m_physics.step(now())) requestAnimationFrame();
                else if (host() && m_physics.deadline() >= 0) host()->scheduleFrame(m_physics.deadline());
                m_scroll = m_physics.offset().y;
            }
            const PdfLayout lay = pdfLayout();
            const float availableW = b.width - 40.0f;
            for (size_t i = 0; i < m_pdfPages.size(); ++i) {
                const auto& pageImg = m_pdfPages[i];
                if (!pageImg || lay.height[i] <= 0) continue;
                const float scale = std::min(availableW / static_cast<float>(pageImg->width()), 1.0f);
                const float renderW = static_cast<float>(pageImg->width()) * scale;
                Rect pageRect{b.center().x - renderW * 0.5f, b.y + lay.top[i] - m_scroll, renderW, lay.height[i]};
                if (pageRect.bottom() >= b.y && pageRect.y <= b.bottom()) {
                    p.drawShadow(pageRect, 4.0f, Color::black(0.12f), 8.0f, {0, 2});
                    p.fillRoundedRect(pageRect, 4.0f, Color::white());
                    p.drawImage(pageRect, *pageImg);
                }
            }

            // Floating page indicator pill
            std::string pagePill = tr("Page %1 of %2");
            auto fill = [&](const char* key, int v) {
                if (auto at = pagePill.find(key); at != std::string::npos) pagePill.replace(at, 2, std::to_string(v));
            };
            fill("%1", pdfCurrentPage(lay));
            fill("%2", static_cast<int>(m_pdfPages.size()));
            Font pillFont = t.font(TextStyle::Caption);
            pillFont.weight = FontWeight::Medium;
            float pillW = p.measureText(pagePill, pillFont) + 20.0f;
            Rect pillRect{b.center().x - pillW * 0.5f, b.bottom() - 32.0f, pillW, 22.0f};
            p.fillRoundedRect(pillRect, 11.0f, Color::black(0.6f));
            p.drawText(pagePill, pillRect, pillFont, Color::white(), TextAlign::Center);

            // Sleek vertical scrollbar
            const float maxScroll = pdfMaxScroll(lay);
            if (maxScroll > 0) {
                float viewH = b.height;
                float thumbH = std::clamp(viewH * (viewH / lay.total), 36.0f, viewH - 20.0f);
                float thumbY = b.y + (std::clamp(m_scroll, 0.0f, maxScroll) / maxScroll) * (viewH - thumbH);
                Rect scrollbarRect{b.right() - 8.0f, thumbY, 4.0f, thumbH};
                p.fillRoundedRect(scrollbarRect, 2.0f, Color::white(0.40f));
            }
        } else if (m_image) {
            const float iw = static_cast<float>(m_image->originalWidth());
            const float ih = static_cast<float>(m_image->originalHeight());
            const float k = std::min({(b.width - 40) / iw, (b.height - 40) / ih, 1.0f});
            Rect pic{b.center().x - iw * k * 0.5f, b.center().y - ih * k * 0.5f, iw * k, ih * k};
            p.drawShadow(pic, 4.0f, Color::black(0.12f), 8.0f, {0, 2});
            p.fillRoundedRect(pic, 4.0f, Color::white());
            p.drawImage(pic, *m_image);
        } else if (m_loading) {
            drawSpinner(p, b.center(), 16.0f, c.secondaryLabel, now());
            requestAnimationFrame();
        } else if (m_loadFailed) {
            p.drawText(tr("This PDF can't be previewed."), {b.x + 20, b.center().y - 10, b.width - 40, 20}, t.font(TextStyle::Subheadline),
                       c.secondaryLabel, TextAlign::Center);
        }
    } else if (m_image && m_image->width() > 0) {
        const float iw = static_cast<float>(m_image->originalWidth());
        const float ih = static_cast<float>(m_image->originalHeight());
        const float k = std::min(b.width / iw, b.height / ih);
        Rect pic{b.center().x - iw * k * 0.5f, b.center().y - ih * k * 0.5f, iw * k, ih * k};
        p.drawImage(pic, m_animImage ? *m_animImage : *m_image);
    } else if (m_isArchive) {
        const ArchiveLayout l = archiveLayout();
        p.fillRect(b, c.contentBackground);
        if (m_loading) {
            drawSpinner(p, b.center(), 16.0f, c.secondaryLabel, now());
            requestAnimationFrame();
        } else if (!m_archive || !m_archive->ok) {
            const std::string msg = tr("This archive can't be read.");
            p.drawText(msg, {b.x + 20, b.center().y - 24, b.width - 40, 20}, t.font(TextStyle::Headline), c.label, TextAlign::Center);
            if (m_archive && !m_archive->error.empty() && m_archive->error != "cancelled") {
                const Font small = t.font(TextStyle::Subheadline);
                p.drawText(truncateEnd(p, m_archive->error, small, b.width - 40), {b.x + 20, b.center().y, b.width - 40, 18}, small,
                           c.secondaryLabel, TextAlign::Center);
            }
        } else {
            // Summary.
            std::string summary = std::to_string(m_archive->totalCount) + " " + tr("items") + " · " + formatSize(m_archive->totalSize);
            const Font sumFont = t.font(TextStyle::Subheadline);
            p.drawText(summary, l.summary, sumFont, c.secondaryLabel);
            // Contents.
            if (m_physics.isAnimating()) {
                if (m_physics.step(now())) requestAnimationFrame();
                else if (host() && m_physics.deadline() >= 0) host()->scheduleFrame(m_physics.deadline());
                m_scroll = m_physics.offset().y;
            }
            p.fillRect({l.list.x, l.list.y - 1.0f, l.list.width, px}, c.separator);
            p.pushClip(l.list);
            const Font rowFont = t.font(TextStyle::Callout);
            const float sizeW = 78;
            const float iconX = l.list.x + 20;
            const float nameX = iconX + 24;
            const float nameW = std::max(40.0f, l.list.width - 40 - 24 - sizeW - 8);
            const std::size_t shown = m_archive->items.size();
            for (std::size_t i = 0; i < shown; ++i) {
                const float y = l.list.y + 4 + static_cast<float>(i) * kArchiveRow - m_scroll;
                if (y + kArchiveRow < l.list.y || y > l.list.bottom()) continue;
                const ArchiveItem& it = m_archive->items[i];
                const Rect icon{iconX, y + 4, 16, 16};
                if (it.isDir) drawFolderIcon(p, icon);
                else p.drawIcon(Icon::Document, icon, c.secondaryLabel);
                p.drawText(truncateMiddle(p, it.path, rowFont, nameW), {nameX, y, nameW, kArchiveRow}, rowFont, c.label);
                if (!it.isDir)
                    p.drawText(formatSize(it.size), {l.list.right() - 20 - sizeW, y, sizeW, kArchiveRow}, rowFont, c.secondaryLabel, TextAlign::Trailing);
            }
            if (m_archive->totalCount > shown) {
                const float y = l.list.y + 4 + static_cast<float>(shown) * kArchiveRow - m_scroll;
                std::string more = tr("%1 more items");
                if (auto at = more.find("%1"); at != std::string::npos) more.replace(at, 2, std::to_string(m_archive->totalCount - shown));
                p.drawText(more, {nameX, y, nameW, kArchiveRow}, rowFont, c.secondaryLabel);
            }
            p.popClip();
            // Footer: extraction state and the button.
            p.fillRect({b.x, l.list.bottom(), b.width, px}, c.separator);
            const Font small = t.font(TextStyle::Subheadline);
            std::string status = m_extractMessage;
            Color statusColor = m_extractState == ExtractState::Failed ? c.red : c.secondaryLabel;
            if (m_extractState == ExtractState::Running) status = tr("Extracting…");
            else if (status.empty() && m_archive->encrypted) status = tr("This archive is password protected.");
            if (!status.empty()) p.drawText(truncateEnd(p, status, small, l.status.width), l.status, small, statusColor);
            const bool running = m_extractState == ExtractState::Running;
            const Color fill = running ? c.accent.multipliedAlpha(0.45f) : (m_hoverExtract ? c.accent.multipliedAlpha(0.85f) : c.accent);
            p.fillRoundedRect(l.extract, l.extract.height * 0.5f, fill);
            if (running) {
                drawSpinner(p, {l.extract.x + 20, l.extract.center().y}, 8.0f, Color::white(0.9f), now());
                requestAnimationFrame();
                p.drawText(tr("Extracting…"), {l.extract.x + 34, l.extract.y, l.extract.width - 40, l.extract.height}, t.font(TextStyle::Body),
                           Color::white(), TextAlign::Center);
            } else {
                p.drawText(tr("Extract"), l.extract, t.font(TextStyle::Body), Color::white(), TextAlign::Center);
            }
        }
    } else if (m_isText) {
        if (m_physics.isAnimating()) {
            if (m_physics.step(now())) requestAnimationFrame();
            else if (host() && m_physics.deadline() >= 0) host()->scheduleFrame(m_physics.deadline());
            m_scroll = m_physics.offset().y;
        }
        const Font f = t.font(TextStyle::Callout);
        const float pad = 16;
        float y = b.y + pad - m_scroll;
        for (const auto& line : m_lines) {
            if (y + kTextLine >= b.y && y <= b.bottom()) {
                p.drawText(line, {b.x + pad, y, b.width - pad * 2, kTextLine}, f, c.label);
            }
            y += kTextLine;
        }
    } else {
        float y = b.center().y - 60;
        Rect ic{b.center().x - 32, y, 64, 64};
        if (m_loading) {
            drawSpinner(p, ic.center(), 16.0f, c.secondaryLabel, now());
            requestAnimationFrame();
        } else if (m_entry.isDir) drawFolderIcon(p, ic);
        else p.drawIcon(Icon::Document, ic, c.secondaryLabel);
        y += 74;
        const Font sub = t.font(TextStyle::Headline);
        p.drawText(m_entry.name, {b.x + 20, y, b.width - 40, 22}, sub, c.label, TextAlign::Center);
        y += 24;
        std::string detail;
        if (m_entry.isDir) {
            detail = std::to_string(m_childCount) + " " + tr("items");
        } else {
            detail = formatSize(m_entry.size);
            detail += " · " + kindDescription(m_entry);
        }
        const Font small = t.font(TextStyle::Subheadline);
        p.drawText(detail, {b.x + 20, y, b.width - 40, 18}, small, c.secondaryLabel, TextAlign::Center);
        if (m_loadFailed) p.drawText(tr("This file can't be previewed."), {b.x + 20, y + 22, b.width - 40, 18}, small, c.tertiaryLabel, TextAlign::Center);
    }
    p.popClip();
}

bool QuickLookView::onKeyDown(const KeyEvent& e) {
    if (e.key == Key::Space || e.key == Key::Escape) {
        dismiss();
        return true;
    }
    if (m_doc && e.key != Key::Left && e.key != Key::Right && e.key != Key::Enter) {
        if (m_doc->onKeyDown(e)) return true;
    }
    if (m_isPdf && !m_pdfPages.empty()) {
        const PdfLayout lay = pdfLayout();
        const float page = std::max(40.0f, body().height - 40.0f);
        float target = m_scroll;
        bool handled = true;
        switch (e.key) {
            case Key::Up: target -= 80.0f; break;
            case Key::Down: target += 80.0f; break;
            case Key::PageUp: target -= page; break;
            case Key::PageDown: target += page; break;
            case Key::Home: target = 0; break;
            case Key::End: target = pdfMaxScroll(lay); break;
            default: handled = false; break;
        }
        if (handled) {
            pdfScrollTo(target, e.key != Key::Home && e.key != Key::End);
            return true;
        }
    }
    if (e.key == Key::Left || e.key == Key::Right || e.key == Key::Up || e.key == Key::Down) {
        if (onArrow) onArrow(e.key);
        return true;
    }
    if (e.key == Key::Enter) {
        if (onOpen) onOpen(m_entry);
        return true;
    }
    return false;
}

bool QuickLookView::onPointerDown(const PointerEvent& e) {
    if (e.button != MouseButton::Left) return false;
    if (closeRect().contains(e.position)) {
        dismiss();
        return true;
    }
    if (m_doc && maximizeRect().contains(e.position)) {
        if (onMaximize) onMaximize(m_entry);
        return true;
    }
    if (openRect().contains(e.position)) {
        if (onOpen) onOpen(m_entry);
        return true;
    }
    if (m_isArchive && m_archive && m_archive->ok && archiveLayout().extract.contains(e.position)) {
        startExtraction();
        invalidate();
        return true;
    }
    if (m_isAudio && m_player && m_mediaError.empty()) {
        const AudioLayout l = audioLayout();
        if (l.play.contains(e.position)) {
            toggleAudioPlayback();
        } else if (l.track.inset(Insets(-4, -4, -4, -4)).contains(e.position) && m_player->duration() > 0) {
            m_seekDragging = true;
            seekFromX(e.position.x);
        } else if (l.volume.inset(Insets(-4, -6, -4, -6)).contains(e.position)) {
            m_volumeDragging = true;
            volumeFromX(e.position.x);
        } else if (l.speaker.contains(e.position)) {
            m_volume = m_volume > 0.001f ? 0.0f : 1.0f;
            m_player->setVolume(m_volume);
            invalidate();
        }
        return true;
    }
    if (m_isVideo) {
        const float hudW = 420.0f;
        const float hudH = 50.0f;
        Rect hudRect{body().center().x - hudW * 0.5f, body().bottom() - 56.0f, hudW, hudH};
        if (hudRect.contains(e.position)) {
            Rect backBtn{hudRect.x + 16.0f, hudRect.center().y - 14.0f, 28.0f, 28.0f};
            Rect playBtn{hudRect.x + 52.0f, hudRect.center().y - 16.0f, 32.0f, 32.0f};
            Rect fwdBtn{hudRect.x + 92.0f, hudRect.center().y - 14.0f, 28.0f, 28.0f};
            Rect track{hudRect.x + 174.0f, hudRect.center().y - 10.0f, 180.0f, 20.0f};

            if (playBtn.contains(e.position)) {
                if (m_player && m_videoFinished) {
                    // Played to the end: the button replays from the start.
                    m_player->seek(0);
                    m_player->play();
                    m_videoFinished = false;
                    m_videoPaused = false;
                } else {
                    m_videoPaused = !m_videoPaused;
                    if (m_player) {
                        if (m_videoPaused) m_player->pause();
                        else m_player->play();
                    }
                }
                requestAnimationFrame();
            } else if (backBtn.contains(e.position)) {
                if (m_player) {
                    m_player->seek(std::max(0.0, m_player->position() - 10.0));
                    m_videoFinished = false;
                    requestAnimationFrame();
                }
            } else if (fwdBtn.contains(e.position)) {
                if (m_player) {
                    m_player->seek(std::min(m_player->duration(), m_player->position() + 10.0));
                    m_videoFinished = false;
                    requestAnimationFrame();
                }
            } else if (track.contains(e.position)) {
                if (m_player && m_player->duration() > 0) {
                    m_videoDragging = true;
                    float frac = std::clamp((e.position.x - track.x) / track.width, 0.0f, 1.0f);
                    m_player->seek(frac * m_player->duration());
                    m_videoFinished = false;
                    requestAnimationFrame();
                }
            }
            invalidate();
            return true;
        }
    }
    return true;
}

void QuickLookView::onPointerUp(const PointerEvent& e) {
    if (m_seekDragging || m_volumeDragging) {
        m_seekDragging = m_volumeDragging = false;
        invalidate();
    }
    if (m_videoDragging) {
        m_videoDragging = false;
        invalidate();
    }
}

void QuickLookView::onPointerMove(const PointerEvent& e) {
    m_pointerPos = e.position;
    m_videoHoverX = e.position.x;
    if (m_isAudio) {
        if (m_seekDragging) seekFromX(e.position.x);
        if (m_volumeDragging) volumeFromX(e.position.x);
    }
    if (m_videoDragging && m_isVideo && m_player && m_player->duration() > 0) {
        const float hudW = 420.0f;
        Rect hudRect{body().center().x - hudW * 0.5f, body().bottom() - 56.0f, hudW, 50.0f};
        Rect track{hudRect.x + 174.0f, hudRect.center().y - 10.0f, 180.0f, 20.0f};
        float frac = std::clamp((e.position.x - track.x) / track.width, 0.0f, 1.0f);
        m_player->seek(frac * m_player->duration());
        m_videoFinished = false;
        requestAnimationFrame();
    }
    m_hoverExtract = m_isArchive && m_archive && m_archive->ok && archiveLayout().extract.contains(e.position);
    {
        std::string tip;
        for (const auto& t : m_tips) if (t.first.contains(e.position)) tip = t.second;
        if (tip != tooltip()) setTooltip(tip);
    }
    int next = closeRect().contains(e.position) ? 0 : openRect().contains(e.position) ? 1 : (m_doc && maximizeRect().contains(e.position)) ? 2 : -1;
    if (next != m_hover) {
        m_hover = next;
    }
    invalidate();
}

void QuickLookView::onPointerLeave() {
    m_pointerPos = {-1, -1};
    m_videoHoverX = -1.0f;
    m_videoDragging = false;
    m_seekDragging = m_volumeDragging = false;
    m_hover = -1;
    m_hoverExtract = false;
    setTooltip("");
    invalidate();
}

QuickLookView::PdfLayout QuickLookView::pdfLayout() const {
    PdfLayout l;
    const float availableW = std::max(100.0f, body().width - 40.0f);
    float y = 20.0f;
    for (const auto& img : m_pdfPages) {
        float h = 0;
        if (img && img->width() > 0 && img->height() > 0) {
            h = static_cast<float>(img->height()) * std::min(availableW / static_cast<float>(img->width()), 1.0f);
        }
        l.top.push_back(y);
        l.height.push_back(h);
        y += h + 20.0f;
    }
    l.total = y;
    return l;
}

float QuickLookView::pdfMaxScroll(const PdfLayout& l) const { return std::max(0.0f, l.total - body().height); }

// The page that fills most of the viewport (not simply the last one that touches it).
int QuickLookView::pdfCurrentPage(const PdfLayout& l) const {
    const float top = std::clamp(m_scroll, 0.0f, pdfMaxScroll(l)), bottom = top + body().height;
    int best = 1;
    float bestVisible = -1;
    for (size_t i = 0; i < l.top.size(); ++i) {
        const float visible = std::min(bottom, l.top[i] + l.height[i]) - std::max(top, l.top[i]);
        if (visible > bestVisible + 0.5f) {
            bestVisible = visible;
            best = static_cast<int>(i) + 1;
        }
    }
    return best;
}

void QuickLookView::pdfScrollTo(float offset, bool animated) {
    const PdfLayout lay = pdfLayout();
    const float maxScroll = pdfMaxScroll(lay);
    m_physics.setLimits({0, maxScroll}, body().size());
    m_physics.scrollTo({0, std::clamp(offset, 0.0f, maxScroll)}, animated, now());
    m_scroll = m_physics.offset().y;
    if (m_physics.isAnimating()) requestAnimationFrame();
    invalidate();
}

bool QuickLookView::onScroll(const ScrollEvent& e) {
    if (m_isPdf) {
        // Same feel as ScrollView (uikit::ScrollPhysics): a wheel notch is one fixed step that glides, a
        // touchpad follows the fingers 1:1 and coasts. The window already turned notches / touchpad units
        // into points, so the event delta is used as is (no private multiplier).
        m_physics.setLimits({0, pdfMaxScroll(pdfLayout())}, body().size());
        if (!m_physics.handle(e, now())) return true;
        m_scroll = m_physics.offset().y;
        if (m_physics.isAnimating()) requestAnimationFrame();
        if (host() && m_physics.deadline() >= 0) host()->scheduleFrame(m_physics.deadline());
        invalidate();
        return true;
    }
    if (m_isArchive) {
        if (!m_archive || !m_archive->ok) return false;
        m_physics.setLimits({0, archiveMaxScroll()}, archiveLayout().list.size());
        if (!m_physics.handle(e, now())) return true;
        m_scroll = m_physics.offset().y;
        if (m_physics.isAnimating()) requestAnimationFrame();
        if (host() && m_physics.deadline() >= 0) host()->scheduleFrame(m_physics.deadline());
        invalidate();
        return true;
    }
    if (!m_isText) return false;
    const float contentH = static_cast<float>(m_lines.size()) * kTextLine + 32;
    const float maxScroll = std::max(0.0f, contentH - body().height);
    m_physics.setLimits({0, maxScroll}, body().size());
    if (!m_physics.handle(e, now())) return true;
    m_scroll = m_physics.offset().y;
    if (m_physics.isAnimating()) requestAnimationFrame();
    if (host() && m_physics.deadline() >= 0) host()->scheduleFrame(m_physics.deadline());
    invalidate();
    return true;
}

}  // namespace finder
