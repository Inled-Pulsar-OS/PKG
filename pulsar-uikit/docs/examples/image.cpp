#include <uikit/uikit.hpp>
#include <vector>
using namespace uikit;

// Builds a 64x64 gradient in memory. In a real app use Image("/path/photo.jpg") or ImageData::load().
static std::shared_ptr<ImageData> gradient() {
    std::vector<std::uint8_t> px(64 * 64 * 4);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            auto* p = &px[(y * 64 + x) * 4];
            p[0] = static_cast<std::uint8_t>(x * 4);
            p[1] = static_cast<std::uint8_t>(y * 4);
            p[2] = 200;
            p[3] = 255;
        }
    return ImageData::fromPixels(64, 64, px);
}

int main() {
    App app("example-image", "es.example.Image");
    auto& window = app.createWindow({.title = "Image", .width = 460, .height = 240});
    auto data = gradient();
    window.setContent(HStack({VStack({Label("Fit"), Image(data).contentMode(ContentMode::Fit).frame(120, 80)}),
                              VStack({Label("Fill"), Image(data).contentMode(ContentMode::Fill).frame(120, 80)}),
                              VStack({Label("Stretch"), Image(data).contentMode(ContentMode::Stretch).frame(120, 80)})})
                          .spacing(16)
                          .padding(24));
    return app.run();
}
