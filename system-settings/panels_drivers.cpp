// Drivers: the hardware of this computer that has, or could use, a driver or firmware (pulsaros-drivers).
// The assistant installs free drivers and firmware by itself; here the user sees what it found and installs the
// rest (a proprietary driver, a download from the manufacturer) with one button.
#include <cstdlib>
#include <filesystem>
#include <sstream>

#include "glib_support.hpp"
#include "panels.hpp"
#include "ui.hpp"

using namespace uikit;

namespace {

// UIKIT_DEMO runs (screenshots) point this at a wrapper that reads a fixture instead of the real hardware.
const std::string kTool = std::getenv("PULSAROS_DRIVERS_BIN") ? std::getenv("PULSAROS_DRIVERS_BIN") : "/usr/bin/pulsaros-drivers";

struct Item {
    std::string id, status, install, license, category, desc, note;
    bool consent = false;
    int sizeMb = 0;
};

std::vector<Item> parse(const std::string& tsv) {
    std::vector<Item> out;
    std::istringstream in(tsv);
    std::string line;
    while (std::getline(in, line)) {
        const auto f = ui::split(line, '\t');
        if (f.size() < 9) continue;
        Item it;
        it.id = f[0];
        it.status = f[1];
        it.install = f[2];
        it.consent = f[3] == "1";
        it.sizeMb = std::atoi(f[4].c_str());
        it.license = f[5];
        it.category = f[6];
        it.desc = f[7];
        it.note = f[8];
        out.push_back(std::move(it));
    }
    return out;
}

struct Model {
    ui::DynamicSection list{"This computer", uikit::i18n::tr("This computer needs no extra drivers."),
                            uikit::i18n::tr("Free drivers and firmware are installed automatically when there is a network connection. "
                                            "Proprietary drivers and downloads from the manufacturer wait for your approval.")};
    std::vector<Item> items;
    std::string busy;
    Element anchor;

    void refresh() {
        gx::run({kTool, "--tsv", "status"},
                [this](const gx::ProcessResult& r) {
                    items = parse(r.out);
                    rebuild();
                },
                false);
    }

    std::string sizeText(const Item& it) const {
        return it.sizeMb > 0 ? ui::formatBytes(it.sizeMb * 1024.0 * 1024.0) : std::string();
    }

    void start(const Item& it) {
        busy = it.id;
        rebuild();
        gx::run({"pkexec", kTool, "install", it.id, "--accept"},
                [this, title = it.desc](const gx::ProcessResult& r) {
                    busy.clear();
                    if (!r.ok()) ui::message(anchor, "Couldn't install " + title, ui::trim(r.err.empty() ? r.out : r.err));
                    refresh();
                });
    }

    void rebuild() {
        std::vector<Element> rows;
        for (const auto& it : items) {
            std::string subtitle = it.note;
            if (it.status == "available" && it.sizeMb > 0)
                subtitle = (subtitle.empty() ? "" : subtitle + " ") + uikit::i18n::tr("Download: ") + sizeText(it) + ".";
            Element control;
            if (busy == it.id) {
                control = Label(uikit::i18n::tr("Installing…")).secondary();
            } else if (it.status == "ok") {
                control = Label(uikit::i18n::tr("Working")).secondary();
            } else if (it.status == "native") {
                control = Label(uikit::i18n::tr("Built in")).secondary();
            } else if (it.status == "community") {
                control = Label(uikit::i18n::tr("Not available yet")).secondary();
            } else {
                auto button = Button(uikit::i18n::tr("Install"));
                button.onClick([this, it, a = ui::Anchor(button)] {
                    if (!busy.empty()) return;
                    if (it.consent)
                        ui::confirm(a, "Install " + it.desc + "?", it.note.empty() ? "It will be downloaded to this computer." : it.note,
                                    "Install", [this, it] { start(it); }, false);
                    else
                        start(it);
                });
                control = button;
            }
            rows.push_back(FormRow(it.desc, control, subtitle));
        }
        list.setRows(rows);
    }
};

}  // namespace

Element driversPanel(Context& ctx) {
    auto model = std::make_shared<Model>();
    model->anchor = ctx.anchor;
    if (!std::filesystem::exists(kTool))
        return ui::unavailable(Icon::Info, "Drivers", "The hardware assistant (pulsaros-drivers) is not installed.");
    ctx.onShown.emplace("drivers", [m = model.get()] { m->refresh(); });
    model->refresh();
    return ui::page({model->list.element()}, model);
}
