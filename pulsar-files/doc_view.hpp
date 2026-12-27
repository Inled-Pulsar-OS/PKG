#pragma once

// DocumentView: the one widget behind the image and PDF viewers, in both modes (docs/files-plugins.md section 6).
// Preview mode is the light version Quick Look embeds; Viewer mode fills its own window and adds zoom, tools and the
// toolbar actions. Pages come as pixels from a sandboxed helper (DocumentSession); text comes from the PDF or from OCR
// as a TextLayer, so selecting and copying work the same on both.

#include <uikit/uikit.hpp>
#include <uikit/scroll_physics.hpp>
#include <uikit/widgets/menu.hpp>
#include <uikit/widgets/text_field.hpp>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ocr.hpp"
#include "ocr_fx.hpp"
#include "plugin.hpp"
#include "text_layer.hpp"

namespace finder {

/// A toolbar glyph the built-in icon set does not have, drawn by the window with the Painter (so it follows the
/// theme colour like the rest). `None` means `icon` is used.
enum class Glyph { None, Flip, Eraser, ColorDot, Undo, Redo, RotateRight };

struct DocAction {
    std::string id, label, tooltip, group;
    uikit::Icon icon = uikit::Icon::None;
    bool enabled = true, toggled = false;
    Glyph glyph = Glyph::None;
    std::string glyphColor;  ///< Glyph::ColorDot: the current highlight colour ("#rrggbb")
};

class DocumentView : public uikit::Widget {
public:
    enum class Mode { Preview, Viewer };
    enum class Fit { Width, Height, Page, Actual, Custom };

    DocumentView(Mode mode, PluginInfo plugin);
    ~DocumentView() override;

    void open(const std::string& path);
    [[nodiscard]] const std::string& path() const { return m_path; }
    [[nodiscard]] Mode mode() const { return m_mode; }

    /// Toolbar actions for the window (viewer mode); `perform` runs one by id. `onActionsChanged` fires when
    /// enabled/toggled states change so the window can refresh its buttons.
    [[nodiscard]] std::vector<DocAction> actions() const;
    void perform(const std::string& id, uikit::Widget* anchor = nullptr);
    std::function<void()> onActionsChanged;
    std::function<void(const std::string&)> onTitleChanged;
    std::function<void(bool)> onFullscreenRequested;
    std::function<void()> onCloseRequested;  ///< the viewer asks its window to close (after saving, Esc in slides)
    std::function<void()> onMaximize;        ///< preview: the Maximize button
    std::function<void()> onOpenExternally;
    std::function<void()> onLoaded;          ///< the first page's size is known (Quick Look re-measures)
    [[nodiscard]] float naturalWidth() const { return m_pages.empty() ? 0.0f : m_pages[0].w; }
    [[nodiscard]] float naturalHeight() const { return m_pages.empty() ? 0.0f : m_pages[0].h; }
    [[nodiscard]] bool isPaged() const { return m_pages.size() > 1 || m_isPdf; }

    [[nodiscard]] bool hasUnsavedChanges() const;
    /// True when closing now must first ask the user.
    void requestClose(std::function<void()> proceed);
    /// Runs a scripted step (`FILES_VIEWER_DEMO`): zoom:<x>, fit:<width|height|page>, page:<n>, select:<word>[:<n>], selectall,
    /// highlight, undo, redo, rotate, ocr, search:<q>, info, crop, slideshow, hlpick:<page>:<n> (select the n-th highlight of
    /// a page), hlremove, hlclear:<page|doc>, eraser, state (prints the edit state to stderr), quit, wait.
    void demoStep(const std::string& step);
    /// Tooltip texts of everything the view draws itself (pills, panel buttons); the strings the tests check.
    [[nodiscard]] static std::vector<std::string> tooltipTexts();

    // Widget
    uikit::Size measureContent(uikit::Size available) override;
    void arrangeContent(const uikit::Rect& content) override;
    void draw(uikit::Painter& p) override;
    [[nodiscard]] bool acceptsFocus() const override { return true; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    [[nodiscard]] bool focusOnClick() const override { return true; }
    bool onPointerDown(const uikit::PointerEvent& e) override;
    void onPointerMove(const uikit::PointerEvent& e) override;
    void onPointerUp(const uikit::PointerEvent& e) override;
    void onPointerLeave() override;
    bool onScroll(const uikit::ScrollEvent& e) override;
    bool onMagnify(const uikit::MagnifyEvent& e) override;
    bool onKeyDown(const uikit::KeyEvent& e) override;

    /// The area pages are drawn in (the whole widget in Preview, minus the status bar in Viewer).
    [[nodiscard]] uikit::Rect viewport() const;

private:
    struct Highlight { std::vector<NormRect> rects; std::string text, color; int uid = 0; };
    /// A highlight annotation that is already in the file (any reader's); `removed` is pending until saved.
    struct FileHighlight { int index = 0; std::vector<NormRect> rects; std::string text, color; bool removed = false; };
    struct Page {
        float w = 612, h = 792;  ///< natural size (points for PDF, pixels for images)
        int rot = 0;             ///< view rotation (degrees clockwise), pending until saved
        std::shared_ptr<uikit::ImageData> img;
        float imgScale = 0;      ///< render scale of `img` (view points -> pixels)
        int imgKey = -1;         ///< transform the image was rendered for
        bool failed = false, inflight = false, textRequested = false, hasLayer = false, fromOcr = false, ocrRunning = false;
        TextLayer text;
        std::vector<Highlight> highlights;  ///< pending, not yet in the file
        std::vector<FileHighlight> fileHl;  ///< in the file already
        double ocrStart = 0;
        OcrEffect fx;        ///< the recognising animation (ocr_fx.hpp)
        std::string ocrNote;
    };
    struct Xf { int rot; bool fh, fv; };
    struct Hit { int page = -1; float u = 0, v = 0; bool inside = false; };  ///< u,v in the page's natural space
    struct Button { uikit::Rect rect; std::string label; std::function<void()> fn; bool prominent = false; std::string tip; };
    /// One step of the undo and redo stacks.
    struct Edit {
        enum class Kind { AddHighlight, RemovePending, RemoveFile, Rotate, Flip, Group } kind = Kind::Group;
        int page = 0, pos = 0, id = 0, degrees = 0;
        bool horizontal = true;
        Highlight hl;
        std::vector<Edit> group;
    };
    /// Which highlight is selected: a pending one by uid, or one of the file by its /Annots index.
    struct HlRef { int page = -1; bool file = false; int id = -1; [[nodiscard]] bool valid() const { return page >= 0; } };

    // Document state
    void applyOpenInfo(const DocumentSession::OpenInfo& info);
    void fetchPage(int i);
    void fetchText(int i);
    void evict();
    void runOcr(int page);
    void ocrAll();
    void showBanner(std::string message, std::vector<Button> buttons = {}, bool error = false);
    void clearBanner();
    // Geometry
    [[nodiscard]] float unit() const { return m_isPdf ? 4.0f / 3.0f : 1.0f; }
    [[nodiscard]] uikit::Size pageViewSize(int i) const;  ///< in content points at the current zoom
    void relayout();
    void applyFit();
    void setZoom(float z, uikit::Point anchorView, bool fromUser = true);
    void zoomBy(float factor);
    void goToPage(int i, bool animated = true);
    [[nodiscard]] int currentPage() const;
    [[nodiscard]] uikit::Rect pageRect(int i) const;  ///< window coordinates
    [[nodiscard]] Xf xf(int i) const;
    static void toView(const Xf& x, float u, float v, float* a, float* b);
    static void toBase(const Xf& x, float a, float b, float* u, float* v);
    [[nodiscard]] NormRect viewRect(const Xf& x, const NormRect& r) const;
    [[nodiscard]] Hit hitAt(uikit::Point p) const;
    [[nodiscard]] float scrollY() const { return m_physics.offset().y; }
    void scrollTo(uikit::Vec2 offset, bool animated);
    void stepPhysics();
    // Editing
    void rotatePage(int dir);
    void flip(bool horizontal);
    void addHighlightFromSelection();
    void undo();
    void redo();
    void pushEdit(Edit e);
    void applyEdit(const Edit& e, bool forward);
    // Highlights: select, remove, erase (docs/viewer-user-guide.md)
    [[nodiscard]] bool canRemoveHighlights() const;
    [[nodiscard]] int highlightCount(int page = -1) const;  ///< pending plus the file's that are not removed; -1 = document
    [[nodiscard]] HlRef highlightAt(int page, float u, float v) const;
    [[nodiscard]] std::vector<NormRect> highlightRects(const HlRef& r) const;
    [[nodiscard]] std::vector<HlRef> highlightsUnderSelection() const;
    bool removeHighlight(const HlRef& r, std::vector<Edit>* into = nullptr);
    void removeSelectedHighlights();
    void clearHighlights(int page);  ///< -1 = the whole document
    void confirmClearHighlights(int page);
    void showRemoveMenu(uikit::Widget* anchor);
    void setEraser(bool on);
    void fetchFileHighlights();
    void syncViewEdits();
    void startViewEdit();
    void save(bool asCopy, std::function<void(bool)> done = {});
    void saveFinished(bool ok, const std::string& dest, const std::string& message);
    void startCrop();
    void applyCrop(bool replaceOriginal);
    void printDialog();
    void doPrint();
    void toggleSearch();
    void runSearch(const std::string& q);
    void stepMatch(int dir);
    void startSlideshow();
    void endSlideshow();
    void showContextMenu(uikit::Point at);
    void buildOps(json::Value* ops, bool withCrop);
    void reopenKeepingView();
    void startOcrNext();
    void copySelection();
    void showFitMenu(uikit::Widget* anchor);
    void showHighlightColors(uikit::Widget* anchor);
    void notifyActions() { if (onActionsChanged) onActionsChanged(); }
    // Drawing helpers
    void drawPage(uikit::Painter& p, int i, const uikit::Rect& r);
    [[nodiscard]] double fxNow(const Page& pg) const;  ///< the effect's clock (real time; frozen for screenshots)
    [[nodiscard]] std::vector<NormRect> lineBoxes(int page) const;  ///< one box per line of text, in view orientation
    void drawHighlightSelection(uikit::Painter& p, int page, const uikit::Rect& r);
    void tipRegion(const uikit::Rect& r, std::string text) { m_tips.push_back({r, std::move(text)}); }
    void drawChrome(uikit::Painter& p);
    void drawInfoPanel(uikit::Painter& p);
    void drawPrintPanel(uikit::Painter& p);
    void drawCrop(uikit::Painter& p);

    Mode m_mode;
    PluginInfo m_plugin;
    std::shared_ptr<DocumentSession> m_session;
    std::string m_path, m_name;
    bool m_isPdf = false, m_canEdit = false, m_canOcr = false, m_hasText = false;
    bool m_loading = true, m_failed = false;
    std::string m_error;
    std::vector<Page> m_pages;
    json::Value m_meta;
    std::vector<std::string> m_saveOps;
    int m_generation = 0;
    std::shared_ptr<std::atomic<bool>> m_cancel = std::make_shared<std::atomic<bool>>(false);

    // View
    Fit m_fit = Fit::Width;
    float m_zoom = 1.0f;
    bool m_flipH = false, m_flipV = false;  // images only
    uikit::ScrollPhysics m_physics;
    std::vector<float> m_top;
    std::vector<float> m_left;  // offsets of the page rects in content space
    uikit::Size m_content{0, 0};
    float m_devScale = 1.0f;
    double m_zoomDebounce = -1;
    bool m_panning = false;
    uikit::Point m_panLast{};
    uikit::Point m_pointer{-1, -1};

    // Text, selection, search
    int m_selPage = -1;
    bool m_selecting = false;
    int m_clickCount = 0;
    uikit::Point m_downPos{};
    HlRef m_downHl;  // a press that started on a highlight: a click without dragging selects it
    bool m_highlightTool = false;
    int m_colorIndex = 0;
    std::shared_ptr<uikit::TextFieldView> m_searchField, m_gotoField;
    bool m_searchOpen = false;
    struct Match { int page, first, last; };
    std::vector<Match> m_matches;
    int m_matchIndex = -1;
    std::string m_query;
    std::vector<Edit> m_undo, m_redo;
    int m_nextUid = 1;
    HlRef m_hlSel;
    bool m_eraser = false, m_erasing = false, m_canRemove = false;
    std::vector<Edit> m_eraseStroke;
    int m_viewGen = 0;            ///< bumped when the helper's rendered copy changes: older renders are dropped
    bool m_applying = false, m_syncWanted = false;
    std::vector<std::pair<uikit::Rect, std::string>> m_tips;  ///< tooltip regions of what draw() painted last

    // Chrome
    std::vector<Button> m_banner;
    std::string m_bannerText;
    bool m_bannerError = false;
    std::vector<Button> m_buttons;  ///< hit areas drawn each frame (preview pills, banner, pill)
    std::string m_status;
    bool m_infoOpen = false, m_showLocation = false;
    bool m_gotoOpen = false;
    bool m_slides = false;
    int m_slideIndex = 0;
    std::vector<int> m_ocrQueue;
    struct Restore { bool valid = false; Fit fit = Fit::Width; float zoom = 1; uikit::Vec2 off{}; } m_restore;
    Fit m_slidesFit = Fit::Width;
    float m_slidesZoom = 1;
    double m_zoomChanged = -10;
    bool m_savedOnce = false;
    std::string m_savedDest;

    // Crop (images)
    bool m_cropping = false;
    NormRect m_crop{0.1f, 0.1f, 0.8f, 0.8f};
    int m_cropDrag = -1;  // 0..7 handles, 8 move
    uikit::Point m_cropStart{};
    NormRect m_cropStartRect{};

    // Print
    struct PrintState { bool open = false; std::vector<std::string> printers; int printer = 0; int copies = 1; bool duplex = false; std::string range; std::string error; } m_print;
    std::shared_ptr<uikit::TextFieldView> m_rangeField;
};

/// Opens `path` in a plugin viewer window of its own (this process becomes the viewer). Returns the exit code.
int runViewerProcess(const std::string& path);
/// Starts `pulsar-files --viewer <path>` detached (the Maximize button).
bool launchViewerWindow(const std::string& path, std::string* error);

}  // namespace finder
