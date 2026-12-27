#pragma once

// The "reading the text" effect of the viewers: while text recognition runs, a soft light travels over the page and its
// edge glows; when the result arrives a last sweep lights each line of text as it passes and leaves a thin outline,
// and a small pill counts the words (or shakes when there are none). Everything is a few gradient quads and rounded
// rectangles, drawn at 30 frames a second only while it moves and not at all at rest. With "reduce motion" the light
// does not travel: the glow and the outlines just fade in and out.
//
// The class holds the timeline and draws; it knows nothing about documents. Times are seconds on one clock the caller
// chooses (the real one, or a frozen one for the screenshots of docs/viewer-user-guide.md).

#include <string>
#include <vector>

#include <uikit/uikit.hpp>

#include "text_layer.hpp"

namespace finder {

class OcrEffect {
public:
    /// Called when recognition starts.
    void start(double now);
    /// Called when it ends. `lines` are one box per line of text, page-normalised and already in the view's orientation,
    /// top to bottom; empty means nothing was found. The result is shown no earlier than a moment after start().
    void finish(double now, std::vector<NormRect> lines, int words);
    /// The user clicked the page: the outlines fade away.
    void dismiss(double now);

    /// True while frames are needed (the glow, the sweeps, the fades); false at rest, even with outlines on screen.
    [[nodiscard]] bool animating(double now) const;
    /// True while anything is drawn (includes the resting outlines).
    [[nodiscard]] bool active() const { return m_phase != Phase::Idle; }
    [[nodiscard]] bool scanning() const { return m_phase == Phase::Scanning; }
    void reset() { m_phase = Phase::Idle; m_lines.clear(); }

    /// Draws over the page rectangle `r`. `reduced` = reduce motion.
    void draw(uikit::Painter& p, const uikit::Rect& r, double now, bool reduced) const;

    /// The timeline's constants, for the tests.
    static constexpr double kMinScan = 0.9, kRevealSweep = 0.8, kFlash = 0.7, kPillHold = 2.4, kFadeOut = 0.4;
    /// Time (relative to the start of the reveal sweep) at which the sweep front reaches normalised height `v`.
    [[nodiscard]] static double sweepTimeFor(double v);

private:
    enum class Phase { Idle, Scanning, Revealing, Settled };
    Phase m_phase = Phase::Idle;
    double m_start = 0, m_finish = 0, m_dismiss = -1;
    std::vector<NormRect> m_lines;
    int m_words = 0;
};

}  // namespace finder
