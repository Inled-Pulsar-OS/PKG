#include "spinner.hpp"

#include <cmath>

namespace finder {

void drawSpinner(uikit::Painter& p, uikit::Point center, float radius, const uikit::Color& color, double time) {
    constexpr int kSpokes = 12;
    constexpr float kPi = 3.14159265358979f;
    const int head = static_cast<int>(std::floor(time * 12.0)) % kSpokes;
    const float inner = radius * 0.5f;
    const float width = std::max(1.5f, radius * 0.16f);
    for (int i = 0; i < kSpokes; ++i) {
        // How many steps behind the head this spoke is: the head is opaque, the tail fades out.
        const int behind = ((head - i) % kSpokes + kSpokes) % kSpokes;
        const float alpha = 1.0f - 0.9f * (static_cast<float>(behind) / static_cast<float>(kSpokes - 1));
        const float a = static_cast<float>(i) * 2.0f * kPi / kSpokes;
        const float dx = std::sin(a), dy = -std::cos(a);
        p.drawLine({center.x + dx * inner, center.y + dy * inner}, {center.x + dx * radius, center.y + dy * radius},
                   color.multipliedAlpha(alpha), width);
    }
}

}  // namespace finder
