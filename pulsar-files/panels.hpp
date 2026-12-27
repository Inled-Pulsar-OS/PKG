#pragma once

// Floating panels: Quick Look (Space), alerts (confirmations, errors), and file operations progress.

#include <uikit/uikit.hpp>

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "animated_image.hpp"
#include "archive_preview.hpp"
#include "browser.hpp"
#include "doc_view.hpp"
#include <uikit/media_player.hpp>

namespace finder {

/// A popup centred in the window instead of anchored to a widget.
class CenteredPanel : public uikit::PopupView {
public:
    using PopupView::PopupView;
    void present(uikit::WidgetHost& host);
    uikit::Rect placePopup(uikit::Size window, uikit::Size measured) override;
};

struct AlertButton {
    std::string title;
    std::function<void()> action;
    uikit::ButtonStyle style = uikit::ButtonStyle::Default;
};

/// macOS-style alert: icon, bold title, message and a row of buttons. Escape picks the first button,
/// Enter the last one (the default action).
class AlertView : public CenteredPanel {
public:
    AlertView(std::string title, std::string message, std::vector<AlertButton> buttons, bool caution = false);
    bool onKeyDown(const uikit::KeyEvent& e) override;
    void show(uikit::WidgetHost& host);

protected:
    void drawPanel(uikit::Painter& p) override;

private:
    void choose(size_t index);
    std::vector<AlertButton> m_buttons;
};

/// Apple-style floating operation progress sheet (copy, move, compress, extract).
class OperationProgressPanel : public CenteredPanel {
public:
    explicit OperationProgressPanel(std::function<void()> onCancel);
    void setOperation(std::string title, std::string item, double fraction, std::string detail);
    uikit::Size measureContent(uikit::Size available) override;
    [[nodiscard]] bool acceptsFocus() const override { return true; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    bool onPointerDown(const uikit::PointerEvent& e) override;
    void onPointerMove(const uikit::PointerEvent& e) override;
    void cancel();

protected:
    void drawPanel(uikit::Painter& p) override;

private:
    std::string m_title;
    std::string m_item;
    double m_fraction = 0.0;
    std::string m_detail;
    std::function<void()> m_onCancel;
    bool m_hoverCancel = false;
};

class QuickLookView : public CenteredPanel {
public:
    explicit QuickLookView(std::shared_ptr<Browser> browser);
    ~QuickLookView() override;

    std::function<void(uikit::Key)> onArrow;
    std::function<void(const FileEntry&)> onOpen;
    std::function<void(const FileEntry&)> onMaximize;  ///< the Maximize button: open the file in its own viewer window
    void setEntry(const FileEntry& e);
    [[nodiscard]] const FileEntry& entry() const { return m_entry; }

    uikit::Size measureContent(uikit::Size available) override;
    void arrangeContent(const uikit::Rect& content) override;
    [[nodiscard]] bool acceptsFocus() const override { return true; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    bool onKeyDown(const uikit::KeyEvent& e) override;
    bool onPointerDown(const uikit::PointerEvent& e) override;
    void onPointerUp(const uikit::PointerEvent& e) override;
    void onPointerMove(const uikit::PointerEvent& e) override;
    void onPointerLeave() override;
    bool onScroll(const uikit::ScrollEvent& e) override;

    void draw(uikit::Painter& p) override;

    /// Current vertical scroll offset of the PDF / text preview in points (tests and diagnostics).
    [[nodiscard]] float scrollOffset() const { return m_scroll; }

protected:
    void willDismiss() override;
    void drawPanel(uikit::Painter& p) override;

private:
    void updateVideoFrame();
    void updateAnimation();
    void resetLoadState();
    void beginJob();   // a background read starts: the spinner shows
    void finishJob();  // …ends: the spinner stops, and 'unavailable' shows if nothing arrived
    void startAnimation();
    void startArchiveListing();
    void startExtraction();
    struct ArchiveLayout {
        uikit::Rect summary, list, extract, status;
    };
    [[nodiscard]] ArchiveLayout archiveLayout() const;
    [[nodiscard]] float archiveMaxScroll() const;
    // PDF pages stacked in a column: page tops/heights in content coordinates.
    struct PdfLayout {
        std::vector<float> top, height;
        float total = 0;
    };
    [[nodiscard]] PdfLayout pdfLayout() const;
    [[nodiscard]] float pdfMaxScroll(const PdfLayout& l) const;
    [[nodiscard]] int pdfCurrentPage(const PdfLayout& l) const;
    void pdfScrollTo(float offset, bool animated);
    void runScrollTestHook();
    // Audio preview.
    struct AudioLayout {
        uikit::Rect cover, play, elapsed, track, remaining, speaker, volume;
    };
    [[nodiscard]] AudioLayout audioLayout() const;
    void setupAudio(bool playerOpened, const std::string& error);
    void toggleAudioPlayback();
    void seekFromX(float x);
    void volumeFromX(float x);
    [[nodiscard]] uikit::Rect closeRect() const;
    [[nodiscard]] uikit::Rect openRect() const;
    [[nodiscard]] uikit::Rect maximizeRect() const;
    bool startDocument(const FileEntry& e);
    [[nodiscard]] uikit::Rect body() const;

    std::shared_ptr<Browser> m_browser;
    std::shared_ptr<DocumentView> m_doc;  ///< image / PDF preview: the same plugin viewer as the maximized window
    FileEntry m_entry;
    std::shared_ptr<uikit::ImageData> m_image;
    std::vector<std::string> m_lines;  // text preview
    bool m_isText = false;
    size_t m_childCount = 0;
    float m_scroll = 0;  // follows m_physics
    uikit::ScrollPhysics m_physics;
    int m_hover = -1;  // 0 close, 1 open
    uikit::Point m_pointerPos{-1, -1};

    bool m_isAudio = false;
    MediaInfo m_media;
    std::shared_ptr<uikit::ImageData> m_cover;  // embedded picture
    std::string m_mediaError;                   // set when the file can't be decoded or played
    float m_volume = 1.0f;
    bool m_seekDragging = false;
    bool m_volumeDragging = false;
    bool m_testHookDone = false;
    int m_testFrames = 0;
    float m_testStart = 0;
    int m_testNotches = 0;

    bool m_isPdf = false;
    std::vector<std::shared_ptr<uikit::ImageData>> m_pdfPages;
    std::string m_pdfTempDir;

    // Something is being read in the background (image, PDF page, archive listing…): the spinner shows until it lands.
    bool m_loading = false;
    bool m_loadFailed = false;
    int m_pendingJobs = 0;
    std::shared_ptr<std::atomic<bool>> m_cancel = std::make_shared<std::atomic<bool>>(false);

    // Animated picture (GIF, animated WebP, APNG): the frames play on one image whose pixels are replaced.
    std::shared_ptr<AnimatedImage> m_anim;
    std::shared_ptr<uikit::ImageData> m_animImage;
    std::size_t m_animFrame = 0;
    double m_animNext = -1.0;

    // Archive: the contents list and the Extract button.
    enum class ExtractState : std::uint8_t { Idle, Running, Done, Failed };
    bool m_isArchive = false;
    std::shared_ptr<ArchiveListing> m_archive;
    ExtractState m_extractState = ExtractState::Idle;
    std::string m_extractMessage;
    bool m_hoverExtract = false;
    std::vector<std::pair<uikit::Rect, std::string>> m_tips;  ///< tooltip regions painted last frame

    bool m_isVideo = false;
    bool m_videoFinished = false;  // played to the end: the clock stops and the button replays
    bool m_loaded = false;  // the current entry's player/pages exist (cleared by willDismiss)
    bool m_videoPaused = false;
    float m_videoHoverX = -1.0f;
    bool m_videoDragging = false;
    std::unique_ptr<uikit::MediaPlayer> m_player;
    // Two textures, alternated per new frame: a frame is never uploaded over the texture that is on screen.
    std::shared_ptr<uikit::VideoTexture> m_videoTextures[2];
    int m_videoTexIndex = 0;
    std::shared_ptr<uikit::VideoTexture> m_videoTexture;  // the one to draw (points into m_videoTextures)
    uikit::MediaPlayer::Frame m_shownFrame;
    uikit::MediaPlayer::Frame m_prevFrame;  // the frame before: its decoder surface may still be in flight on the GPU
};

}  // namespace finder
