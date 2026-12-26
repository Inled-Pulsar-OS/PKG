#include <uikit/uikit.hpp>
using namespace uikit;

// A determinate bar you update, and indeterminate ones you only show while working.
Element demo() {
    auto bar = ProgressBar(0.35f);
    auto progress = std::make_shared<float>(0.35f);
    auto running = std::make_shared<VStack>(VStack({ProgressBar(), ProgressSpinner()}).spacing(12));
    running->setHidden(true);  // an indeterminate bar animates for as long as it is visible
    return VStack({bar,
                   HStack({Button("Advance").onClick([=]() mutable {
                               *progress = std::min(1.0f, *progress + 0.15f);
                               bar.setValue(*progress);
                           }),
                           Button("Reset").onClick([=]() mutable {
                               *progress = 0;
                               bar.setValue(0.0f);
                           }),
                           Toggle("Working", false).onChange([running](bool on) { running->setHidden(!on); })})
                       .spacing(10),
                   *running})
        .spacing(14);
}
