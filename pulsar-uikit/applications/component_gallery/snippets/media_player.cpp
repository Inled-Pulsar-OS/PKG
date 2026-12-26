#include <uikit/media_player.hpp>  // needs `target_link_libraries(app PRIVATE uikit::media)`
#include <uikit/uikit.hpp>
using namespace uikit;

// MediaPlayer decodes; you draw the frames. Choose a file, press play.
class VideoSurface : public Widget {
public:
    MediaPlayer player;
    std::string message = "Choose a video or audio file";
    Size measureContent(Size) override { return {480, 270}; }
    [[nodiscard]] bool expandsContent(Axis a) const override { return a == Axis::Horizontal; }
    void draw(Painter& p) override {
        const Rect r = contentRect();
        p.fillRoundedRect(r, 12, Color::black());
        if (!player.isOpen()) {
            p.drawText(message, r, theme().font(TextStyle::Body), Color::white(0.8f), TextAlign::Center);
            return;
        }
        MediaPlayer::Frame f;
        if (player.takeFrame(f)) {  // the frame due at the current clock, if it is new
            if (!m_texture) m_texture = VideoTexture::create();
            if (f.uploadTo(*m_texture)) m_shown = std::move(f);
            else player.disableZeroCopy();
        }
        if (m_texture && !m_texture->isEmpty()) {
            float w = r.width, h = w / static_cast<float>(player.aspect());
            if (h > r.height) { h = r.height; w = h * static_cast<float>(player.aspect()); }
            p.drawVideo({r.center().x - w / 2, r.center().y - h / 2, w, h}, *m_texture, 12);
        }
        if (player.isPlaying() || player.isSeeking()) requestAnimationFrame();  // frames only while playing
    }

private:
    std::shared_ptr<VideoTexture> m_texture;
    MediaPlayer::Frame m_shown;
};

Element demo() {
    auto surface = std::make_shared<Custom<VideoSurface>>();
    auto open = Button(Icon::Film, "Open…").onClick([surface] {
        App::current().openFiles({{"Media", "mp4;mkv;webm;mov;mp3;flac;ogg;wav"}}, false, [surface](std::vector<std::string> paths) {
            if (paths.empty()) return;
            auto& v = *(*surface).node();
            std::string error;
            if (v.player.open(paths.front(), error)) v.player.play();
            else v.message = error;
            v.invalidate();
        });
    });
    auto play = Button(Icon::Play).tooltip("Play or pause").onClick([surface] {
        auto& p = (*surface)->player;
        if (p.isPlaying()) p.pause(); else p.play();
        (*surface)->invalidate();
    });
    return VStack({*surface, HStack({open, play}).spacing(8)}).spacing(10);
}
