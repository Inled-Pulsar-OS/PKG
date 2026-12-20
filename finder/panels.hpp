#pragma once

// Floating panels: Quick Look (Space), alerts (confirmations, errors), and file operations progress.

#include <uikit/uikit.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "browser.hpp"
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
    void setEntry(const FileEntry& e);
    [[nodiscard]] const FileEntry& entry() const { return m_entry; }

    uikit::Size measureContent(uikit::Size available) override;
    [[nodiscard]] bool acceptsFocus() const override { return true; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    bool onKeyDown(const uikit::KeyEvent& e) override;
    bool onPointerDown(const uikit::PointerEvent& e) override;
    void onPointerUp(const uikit::PointerEvent& e) override;
    void onPointerMove(const uikit::PointerEvent& e) override;
    void onPointerLeave() override;
    bool onScroll(const uikit::ScrollEvent& e) override;

    void draw(uikit::Painter& p) override;

protected:
    void willDismiss() override;
    void drawPanel(uikit::Painter& p) override;

private:
    void updateVideoFrame();
    [[nodiscard]] uikit::Rect closeRect() const;
    [[nodiscard]] uikit::Rect openRect() const;
    [[nodiscard]] uikit::Rect body() const;

    std::shared_ptr<Browser> m_browser;
    FileEntry m_entry;
    std::shared_ptr<uikit::ImageData> m_image;
    std::vector<std::string> m_lines;  // text preview
    bool m_isText = false;
    size_t m_childCount = 0;
    float m_scroll = 0;  // follows m_physics
    uikit::ScrollPhysics m_physics;
    int m_hover = -1;  // 0 close, 1 open
    uikit::Point m_pointerPos{-1, -1};

    bool m_isPdf = false;
    std::vector<std::shared_ptr<uikit::ImageData>> m_pdfPages;
    std::string m_pdfTempDir;

    bool m_isVideo = false;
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
