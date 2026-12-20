// The library gallery: titled sections of video cards (thumbnail, duration, resume progress) that fill the
// width, with hover, keyboard selection and a context menu hook.
#pragma once

#include <uikit/uikit.hpp>

#include <functional>
#include <string>
#include <vector>

#include "library.hpp"

std::string formatTime(double seconds);

struct GallerySection {
    std::string title;
    std::vector<VideoPtr> items;
};

class VideoGridView : public uikit::Widget {
public:
    std::function<void(const VideoPtr&)> onOpen;
    std::function<void(const VideoPtr&, uikit::Point)> onContextMenu;
    /// Saved position as a fraction of the duration, or a negative value when there is none.
    std::function<double(const VideoPtr&)> progress;

    void setScroller(uikit::ScrollViewView* s) { m_scroller = s; }
    void setSections(std::vector<GallerySection> sections);
    [[nodiscard]] bool isEmpty() const { return m_cards.empty(); }

    [[nodiscard]] bool acceptsFocus() const override { return true; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    [[nodiscard]] bool expandsContent(uikit::Axis axis) const override { return axis == uikit::Axis::Horizontal; }
    uikit::Size measureContent(uikit::Size available) override;
    void arrangeContent(const uikit::Rect& content) override;
    void draw(uikit::Painter& p) override;
    bool onPointerDown(const uikit::PointerEvent& e) override;
    void onPointerMove(const uikit::PointerEvent& e) override;
    void onPointerLeave() override;
    bool onKeyDown(const uikit::KeyEvent& e) override;

private:
    struct Card {
        VideoPtr item;
        uikit::Rect rect;  // relative to the content origin
    };
    struct Header {
        std::string title;
        float y;
    };
    float layout(float width);
    [[nodiscard]] int cardAt(uikit::Point p) const;
    [[nodiscard]] uikit::Rect cardRect(int i) const;
    void drawCard(uikit::Painter& p, int i);
    void select(int i);
    void ensureVisible(int i);

    std::vector<GallerySection> m_sections;
    std::vector<Card> m_cards;
    std::vector<Header> m_headers;
    float m_layoutWidth = -1;
    float m_height = 0;
    float m_thumbHeight = 0;
    int m_hover = -1;
    int m_selected = -1;
    uikit::ScrollViewView* m_scroller = nullptr;
};

/// Library content for the split view's detail: the scrolling grid, or a message when it's empty.
class LibraryPage : public uikit::Widget {
public:
    std::shared_ptr<uikit::ScrollViewView> scroll;
    std::shared_ptr<uikit::Widget> empty;

    [[nodiscard]] bool extendsIntoTitleBar() const override { return true; }
    [[nodiscard]] bool expandsContent(uikit::Axis /*axis*/) const override { return true; }
    void arrangeContent(const uikit::Rect& c) override;
};
