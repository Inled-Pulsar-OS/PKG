# `image`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/image-dark.png"><img alt="image in the UIKit Gallery" src="../images/components/image.png"></picture>

Header: `#include <uikit/widgets/image.hpp>`

## `ImageData` (the builder you use in application code)

Decoded RGBA pixels plus a lazily created GPU texture. Share it between Image widgets freely.

```cpp
static std::shared_ptr<ImageData> load(const std::string& path, int maxDimension = 0)
static std::shared_ptr<ImageData> decode(std::span<const std::uint8_t> encoded)
static std::shared_ptr<ImageData> fromPixels(int width, int height, std::span<const std::uint8_t> rgba)
static std::shared_ptr<ImageData> create(int width, int height)
void update(std::vector<std::uint8_t> rgba, bool premultiplied = false)
~ImageData()
ImageData(const ImageData&) = delete
ImageData& operator=(const ImageData&) = delete
[[nodiscard]] int width() const
[[nodiscard]] int height() const
[[nodiscard]] int originalWidth() const
[[nodiscard]] int originalHeight() const
[[nodiscard]] std::shared_ptr<ImageData> scaledToFit(int maxDimension) const
void setRetainPixels(bool retain)
[[nodiscard]] Impl& impl() const
```

- `load` — PNG / JPEG / GIF (first frame) / BMP / TGA from disk; nullptr on failure. JPEG EXIF orientation is applied. With `maxDimension > 0` the image is downscaled to fit (thumbnails). Pure CPU work, so it is safe to call from a worker thread; the GPU texture is created on first draw.
- `fromPixels` — Straight-alpha RGBA8, row-major, top row first.
- `create` — A blank image whose pixels are replaced with update() (video frames, live previews).
- `update` — Replaces the pixels (RGBA8, width*height*4 bytes, top row first). Takes ownership to avoid a copy. `premultiplied` = true skips the alpha conversion (opaque video frames). The texture is re-uploaded on the next draw. UI thread only.
- `originalWidth` — Size before any downscaling in load()/scaledToFit().
- `scaledToFit` — A downscaled copy fitting in maxDimension x maxDimension (CPU). Needs the CPU pixels: call it before the first draw, or keep them with setRetainPixels(true).
- `setRetainPixels` — Static images free their CPU copy once the GPU texture is uploaded (it would double their memory). Pass true to keep it, e.g. to call scaledToFit() later. Images from create() always keep theirs.

## `ContentMode`

| Value | Meaning |
|---|---|
| `Fit` | scale to fit inside, keep aspect ratio |
| `Fill` | scale to cover, keep aspect ratio, crop the overflow |
| `Stretch` | ignore aspect ratio |

## `ImageView` (the node)

## `Image` (the builder you use in application code)

Displays a bitmap. Without a frame it uses the image's natural size.

```cpp
explicit Image(const std::string& path)
explicit Image(std::shared_ptr<ImageData> data)
Image& contentMode(ContentMode m)
Image& sourceScale(float s)
void setData(std::shared_ptr<ImageData> data)
```


## Example

![image example](../examples/screenshots/image.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/image.cpp`](../examples/image.cpp)

```cpp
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
```
