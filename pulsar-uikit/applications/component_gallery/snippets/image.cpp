#include <uikit/uikit.hpp>
#include <vector>
using namespace uikit;

// Builds a gradient in memory. For files use Image("/path/photo.jpg") or ImageData::load(path, maxDimension).
static std::shared_ptr<ImageData> gradient() {
    std::vector<std::uint8_t> px(96 * 64 * 4);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 96; ++x) {
            auto* p = &px[static_cast<size_t>(y * 96 + x) * 4];
            p[0] = static_cast<std::uint8_t>(x * 2 + 40);
            p[1] = static_cast<std::uint8_t>(y * 3 + 30);
            p[2] = static_cast<std::uint8_t>(220 - x);
            p[3] = 255;
            if (x > 38 && x < 58 && y > 22 && y < 42) p[0] = p[1] = p[2] = 255;  // a marker, to see what Fill crops
        }
    return ImageData::fromPixels(96, 64, px);
}

Element demo() {
    auto data = gradient();
    auto mode = [&](const char* name, ContentMode m) {
        return VStack({Image(data).contentMode(m).frame(130, 60).cornerRadius(10), Label(name).verbatim().secondary()}).spacing(6);
    };
    return HStack({mode("Fit", ContentMode::Fit), mode("Fill", ContentMode::Fill), mode("Stretch", ContentMode::Stretch)}).spacing(18);
}
