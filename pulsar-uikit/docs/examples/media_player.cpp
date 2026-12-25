#include <uikit/media_player.hpp>   // needs `target_link_libraries(app PRIVATE uikit::media)`
#include <uikit/uikit.hpp>
using namespace uikit;

// A minimal video view: takes a file from argv[1], plays it, click toggles pause.
class VideoSurface : public Widget {
public:
    explicit VideoSurface(const std::string& path) {
        std::string error;
        if (!m_player.open(path, error)) m_message = error;
        else m_player.play();
    }
    [[nodiscard]] bool expandsContent(Axis) const override { return true; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    bool onPointerDown(const PointerEvent&) override {
        if (m_player.isPlaying()) m_player.pause(); else m_player.play();
        return true;
    }
    void draw(Painter& p) override {
        const Rect r = frame();
        p.fillRect(r, Color::black());
        if (!m_player.isOpen()) {
            p.drawText(m_message.empty() ? "Usage: example-media_player <video file>" : m_message, r,
                       theme().font(TextStyle::Body), Color::white(), TextAlign::Center);
            return;
        }
        MediaPlayer::Frame f;
        if (m_player.takeFrame(f)) {                                   // the frame due at the current clock, if new
            if (!m_texture) m_texture = VideoTexture::create();
            if (f.uploadTo(*m_texture)) m_shown = std::move(f);       // keep it alive while it is on screen
            else m_player.disableZeroCopy();                           // dma-buf import failed: use system memory
        }
        if (m_texture && !m_texture->isEmpty()) {
            float w = r.width, h = w / static_cast<float>(m_player.aspect());
            if (h > r.height) { h = r.height; w = h * static_cast<float>(m_player.aspect()); }
            p.drawVideo({r.center().x - w / 2, r.center().y - h / 2, w, h}, *m_texture);
        }
        if (m_player.isPlaying() || m_player.isSeeking()) requestAnimationFrame();   // keep frames coming
    }

private:
    MediaPlayer m_player;
    std::shared_ptr<VideoTexture> m_texture;
    MediaPlayer::Frame m_shown;
    std::string m_message;
};

int main(int argc, char** argv) {
    App app("example-media", "es.example.Media");
    app.setDefaultAppearanceMode(AppearanceMode::Dark);
    auto& window = app.createWindow({.title = "Media player", .width = 640, .height = 400});
    window.setContent(Custom<VideoSurface>(argc > 1 ? argv[1] : ""));
    return app.run();
}
