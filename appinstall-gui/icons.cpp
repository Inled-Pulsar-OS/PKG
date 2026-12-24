#include "icons.hpp"

#include "jsonw.hpp"

#include <uikit/app_icons.hpp>

namespace ai {

uikit::Element Icons::make(const std::string& spec, const std::string& id, const std::string& name, float size) {
    using namespace uikit;
    // State shared between the canvas and the async load.
    auto state = std::make_shared<std::shared_ptr<ImageData>>();
    auto themed = std::make_shared<std::shared_ptr<ImageData>>(appIconForName(spec.empty() ? name : spec));
    auto canvas = std::make_shared<Canvas>(Canvas([state, themed, name](Painter& p, const Rect& r) {
        if (*state) {
            p.drawImage(r, **state, r.width * 0.22f);
        } else if (*themed) {
            p.drawImage(r, **themed);
        } else {
            std::uint32_t h = 2166136261u;
            for (unsigned char ch : name) h = (h ^ ch) * 16777619u;
            const auto& col = theme().colors;
            const Color palette[] = {col.blue, col.purple, col.pink, col.red, col.orange, col.green, col.teal, col.indigo};
            const Color base = palette[h % 8];
            p.fillVerticalGradient(r, r.width * 0.26f, base.mix(Color::white(), 0.15f), base);
            std::string letter = name.empty() ? "?" : name.substr(0, 1);
            if (!letter.empty() && static_cast<unsigned char>(letter[0]) < 0x80)
                letter[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(letter[0])));
            p.drawText(letter, r, theme().font(TextStyle::Callout).withWeight(FontWeight::Semibold).withSize(r.height * 0.5f),
                       Color::white(), TextAlign::Center);
        }
    }));
    canvas->frame(size, size);
    std::weak_ptr<Widget> weak = canvas->node();

    auto apply = [state, weak, size](const std::string& path) {
        if (path.empty()) return;
        if (auto img = ImageData::load(path, static_cast<int>(size * 2))) {
            *state = img;
            if (auto w = weak.lock()) w->invalidate();
        }
    };
    const bool remote = spec.rfind("http", 0) == 0;
    const bool file = !spec.empty() && spec[0] == '/';
    if (file) {
        apply(spec);
    } else if (remote) {
        if (auto it = m_cache.find(spec); it != m_cache.end()) {
            apply(it->second);
        } else {
            m_queue.push_back({spec, id, apply});
            pump();
        }
    }
    return *canvas;
}

void Icons::pump() {
    while (m_running < 4 && !m_queue.empty()) {
        Request r = std::move(m_queue.front());
        m_queue.pop_front();
        ++m_running;
        m_ctx.backend->call("icon", Obj().s("icon", r.spec).s("id", r.id).str(),
                            [this, r](bool ok, const Json& data, const std::string&) {
                                --m_running;
                                const std::string path = ok ? data["path"].str() : std::string();
                                m_cache[r.spec] = path;
                                r.done(path);
                                pump();
                            });
    }
}

}  // namespace ai
