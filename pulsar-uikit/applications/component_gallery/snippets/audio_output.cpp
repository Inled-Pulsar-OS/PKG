#include <uikit/uikit.hpp>
#include <cmath>
using namespace uikit;

// AudioOutput takes interleaved float samples; write() is thread-safe, so a decoder thread can feed it.
Element demo() {
    auto out = std::make_shared<AudioOutput>(48000, 2);
    auto status = Label(out->isOpen() ? "Audio device ready" : "No audio device").verbatim().secondary();
    auto volume = std::make_shared<float>(0.3f);
    auto tone = [=](float hz) {
        std::vector<float> samples(48000 / 2 * 2);  // half a second, stereo
        for (size_t i = 0; i < samples.size() / 2; ++i) {
            const float s = *volume * std::sin(2.0f * 3.14159265f * hz * static_cast<float>(i) / 48000.0f);
            samples[i * 2] = samples[i * 2 + 1] = s;
        }
        out->write(samples);
    };
    return VStack({HStack({Button("Play A4 (440 Hz)").onClick([=] { tone(440); }),
                           Button("Play A5 (880 Hz)").onClick([=] { tone(880); })})
                       .spacing(8),
                   HStack({Label("Volume"), Slider(0.3f).width(180).onChange([volume](float v) { *volume = v; })}).spacing(10),
                   status})
        .spacing(12);
}
