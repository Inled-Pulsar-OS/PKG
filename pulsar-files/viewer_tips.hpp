#pragma once

// The tooltip of every icon in the viewers and in Quick Look: what it does, and its shortcut in parentheses. They live in
// one place so that a test can check that every one has a translation (tests/tips_test.cpp) and so that the toolbar, the
// preview and the docs say the same thing. tr() is applied here; the callers pass the result to `.tooltip()` / setTooltip,
// which leaves an already translated text alone.

#include <string>

#include <uikit/i18n.hpp>

namespace finder {

enum class Tip {
    ZoomOut, ZoomIn, Fit, Rotate, PrevPage, NextPage, Flip, Search, SearchRecognised, Recognise, Highlight, HighlightColour,
    RemoveHighlight, Crop, Info, SlideShow, Print, Save, Undo, Redo, GoToPage,
    // Quick Look
    PreviewClose, PreviewMaximize, PreviewOpen, VideoBack, VideoForward, Play, Pause, Seek, Volume,
    Count
};

/// The tooltip in the active language (the tests run it once in English and once in Spanish and compare).
inline std::string tipText(Tip t) {
    using uikit::i18n::tr;
    switch (t) {
        case Tip::ZoomOut: return tr("Zoom Out") + " (Ctrl+-)";
        case Tip::ZoomIn: return tr("Zoom In") + " (Ctrl++)";
        case Tip::Fit: return tr("Fit to Window: Width (Ctrl+2), Height (Ctrl+3), Page (Ctrl+1)");
        case Tip::Rotate: return tr("Rotate Right (Ctrl+R), Left (Ctrl+L)");
        case Tip::PrevPage: return tr("Previous Page") + " (Page Up)";
        case Tip::NextPage: return tr("Next Page") + " (Page Down)";
        case Tip::Flip: return tr("Flip Horizontally");
        case Tip::Search: return tr("Search in the Document") + " (Ctrl+F)";
        case Tip::SearchRecognised: return tr("Search the Recognised Text") + " (Ctrl+F)";
        case Tip::Recognise: return tr("Recognise Text in this Page");
        case Tip::Highlight: return tr("Highlight the Selected Text");
        case Tip::HighlightColour: return tr("Highlight Colour");
        case Tip::RemoveHighlight: return tr("Remove Highlight (Del). With nothing selected: eraser and remove all");
        case Tip::Crop: return tr("Crop the Image");
        case Tip::Info: return tr("Show Information");
        case Tip::SlideShow: return tr("Start Slide Show") + " (F5)";
        case Tip::Print: return tr("Print") + " (Ctrl+P)";
        case Tip::Save: return tr("Save the Changes") + " (Ctrl+S)";
        case Tip::Undo: return tr("Undo") + " (Ctrl+Z)";
        case Tip::Redo: return tr("Redo") + " (Ctrl+Shift+Z)";
        case Tip::GoToPage: return tr("Go to a Page");
        case Tip::PreviewClose: return tr("Close the Preview") + " (Esc)";
        case Tip::PreviewMaximize: return tr("Open in a Viewer Window");
        case Tip::PreviewOpen: return tr("Open with the Default Application");
        case Tip::VideoBack: return tr("Back 10 Seconds");
        case Tip::VideoForward: return tr("Forward 10 Seconds");
        case Tip::Play: return tr("Play") + " (" + tr("Space") + ")";
        case Tip::Pause: return tr("Pause") + " (" + tr("Space") + ")";
        case Tip::Seek: return tr("Click or drag to move in time");
        case Tip::Volume: return tr("Volume");
        case Tip::Count: break;
    }
    return {};
}

}  // namespace finder
