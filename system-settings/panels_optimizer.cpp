// Performance: the Pulsar OS Optimizer (pulsaros-optimizer, a root systemd service) made visible. The panel reads
// the kernel's own numbers (/proc, /sys) and the daemon's habit database, switches the service through systemd
// (polkit asks) and asks the daemon's own command line for the privileged actions.
#include <glib.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

#include "glib_support.hpp"
#include "optimizer_model.hpp"
#include "panels.hpp"
#include "privileged.hpp"
#include "ui.hpp"

using namespace uikit;
namespace fs = std::filesystem;

namespace {

const std::string kTool = ss::tool("PULSAROS_OPTIMIZER_BIN", "/usr/bin/pulsaros-optimizer");
constexpr const char* kUnit = "pulsaros-optimizer.service";

std::string slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string fixed(double v, int digits = 1) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.*f", digits, v);
    return buf;
}

Color levelColor(opt::Level l) {
    const auto& c = theme().colors;
    return l == opt::Level::Critical ? c.red : l == opt::Level::Warning ? c.orange : c.green;
}

/// A thin bar that turns orange and red as the load grows.
struct Gauge {
    Canvas canvas;
    std::shared_ptr<double> value;
    std::shared_ptr<opt::Level> level;
    Gauge()
        : canvas([](Painter&, const Rect&) {}), value(std::make_shared<double>(0)), level(std::make_shared<opt::Level>(opt::Level::Normal)) {
        canvas = Canvas([v = value, l = level](Painter& p, const Rect& r) {
            const float h = 8;
            const Rect track{r.x, r.y + (r.height - h) / 2, r.width, h};
            p.fillRoundedRect(track, CornerRadii(h / 2), theme().colors.quaternaryLabel);
            const float w = std::max(h, static_cast<float>(std::clamp(*v, 0.0, 1.0)) * r.width);
            if (*v > 0) p.fillRoundedRect(Rect{track.x, track.y, std::min(w, r.width), h}, CornerRadii(h / 2), levelColor(*l));
        });
        canvas.height(14);
    }
    void set(double fraction, opt::Level lvl) {
        *value = fraction;
        *level = lvl;
        canvas.redraw();
    }
};

Label small(const std::string& text) { return Label(text).font(TextStyle::Subheadline).secondary(); }

/// One gauge row: title and value on one line, the bar, a caption.
struct GaugeRow {
    Label value{""};
    Label caption{""};
    Gauge gauge;
    Element element;
    explicit GaugeRow(const std::string& title) {
        value.font(TextStyle::Headline).lineLimit(1);
        caption.font(TextStyle::Subheadline).secondary();
        element = FormRow(VStack({HStack({Label(title).font(TextStyle::Headline), Spacer(), value}).align(Alignment::Center),
                                  gauge.canvas, caption})
                              .spacing(5));
    }
};

Element statColumn(const std::string& name, Label& value) {
    value.font(TextStyle::Title3).textAlign(TextAlign::Center);
    return VStack({value, Label(name).font(TextStyle::Caption).secondary().textAlign(TextAlign::Center)})
        .spacing(2)
        .align(Alignment::Center)
        .fillWidth();
}

/// Row with verbatim title and subtitle (process and app names must not go through the translator).
FormRow verbatimRow(const std::string& title, const std::string& subtitle, const std::vector<Element>& controls, Label* subLabel = nullptr) {
    auto sub = Label(subtitle).verbatim().font(TextStyle::Subheadline).secondary().lineLimit(1);
    if (subLabel) *subLabel = sub;
    std::vector<Element> line{VStack({Label(title).verbatim().lineLimit(1), sub}).spacing(1), Spacer()};
    for (const auto& c : controls) line.push_back(c);
    return FormRow(HStack(line).spacing(8).align(Alignment::Center));
}

struct Model : std::enable_shared_from_this<Model> {
    App* app = nullptr;
    Element anchor;
    std::weak_ptr<Widget> pageWidget;

    // metrics
    GaugeRow cpu{uikit::i18n::tr("CPU Processor Usage")};
    GaugeRow ram{uikit::i18n::tr("Physical Memory Usage")};
    GaugeRow zram{uikit::i18n::tr("zRAM In-Memory Compression")};
    Label swappiness{"–"}, cachePressure{"–"}, pageCluster{"–"};
    std::optional<opt::CpuSample> prevCpu;

    // service
    Toggle service{"", false};
    bool syncing = false;
    bool serviceBusy = false;

    // habits and processes
    ui::DynamicSection habits{uikit::i18n::tr("Learned Usage (informational)"), uikit::i18n::tr("No learned profiles yet."),
                              uikit::i18n::tr("Records how much you use each app so you can review or forget the history. It does not "
                                              "change scheduling: only the essentials and the focused window are boosted.")};
    Label focusStatus{""};
    Label habitCount{""};
    ui::DynamicSection procs{"", uikit::i18n::tr("No matching processes found."),
                             uikit::i18n::tr("Adjust and pin scheduling priorities. Habit learning is informational only and never "
                                             "outranks the essentials or the focused window.")};
    std::string filter;
    std::vector<opt::Process> allProcs;
    opt::HabitDb db;
    std::string procSignature;
    std::map<int, Label> procSubtitles;
    bool scanning = false;

    Model() {
        service.onChange([this](bool on) {
            if (syncing) return;
            setService(on);
        });
        focusStatus.font(TextStyle::Subheadline).lineLimit(2);
        habitCount.font(TextStyle::Subheadline).secondary();
    }

    // Service ---------------------------------------------------------------------------------------------

    void setService(bool on) {
        serviceBusy = true;
        gx::perform(gx::systemBus(), "org.freedesktop.systemd1", "/org/freedesktop/systemd1", "org.freedesktop.systemd1.Manager",
                    on ? "StartUnit" : "StopUnit", g_variant_new("(ss)", kUnit, "replace"), [this, on](gx::Variant, const std::string& error) {
                        serviceBusy = false;
                        if (!error.empty()) {
                            syncing = true;
                            service.setOn(!on);
                            syncing = false;
                            ui::message(anchor, uikit::i18n::tr("Couldn't change the optimizer"),
                                        error.find("Not authorized") != std::string::npos || error.find("nteractive authentication") != std::string::npos
                                            ? uikit::i18n::tr("Authentication is required to change the service state.")
                                            : error);
                        }
                        refreshService();
                    });
    }

    void refreshService() {
        gx::run({"systemctl", "is-active", kUnit}, [this](const gx::ProcessResult& r) {
            if (serviceBusy) return;
            const bool active = ui::trim(r.out) == "active";
            syncing = true;
            service.setOn(active);
            syncing = false;
        }, false);
    }

    // Metrics ---------------------------------------------------------------------------------------------

    void updateMetrics() {
        if (auto now = opt::parseCpuStat(slurp("/proc/stat"))) {
            const double pct = prevCpu ? opt::cpuUsage(*prevCpu, *now) : 0;
            prevCpu = now;
            cpu.value.setText(fixed(pct, 0) + "%");
            cpu.gauge.set(pct / 100.0, opt::usageLevel(pct / 100.0));
            cpu.caption.setText(i18n::message("Active load across {n} CPU core(s)", {{"n", std::to_string(std::max(1u, std::thread::hardware_concurrency()))}}));
        }
        const auto mem = opt::parseMeminfo(slurp("/proc/meminfo"));
        const double gb = 1024.0 * 1024.0;
        ram.value.setText(i18n::message("{used} / {total} GB ({pct}%)",
                                        {{"used", fixed(mem.usedKb() / gb)}, {"total", fixed(mem.totalKb / gb)}, {"pct", fixed(mem.fraction() * 100, 0)}}));
        ram.gauge.set(mem.fraction(), opt::usageLevel(mem.fraction()));
        ram.caption.setText(i18n::message("{avail} GB available  •  {used} GB in use", {{"avail", fixed(mem.availKb / gb)}, {"used", fixed(mem.usedKb() / gb)}}));

        const auto z = opt::parseZram(slurp("/proc/swaps"), slurp("/sys/block/zram0/disksize"), slurp("/sys/block/zram0/mm_stat"),
                                      slurp("/sys/block/zram0/comp_algorithm"));
        if (z.active) {
            zram.value.setText(i18n::message("{ratio}:1 Ratio", {{"ratio", fixed(z.ratio, 2)}}));
            zram.gauge.set(z.usedFraction(), opt::usageLevel(z.usedFraction()));
            zram.caption.setText(i18n::message("{orig} MB in RAM  •  {saved} MB saved ({algo})",
                                               {{"orig", fixed(z.origMb)}, {"saved", fixed(z.savedMb)}, {"algo", z.algorithm}}));
        } else {
            zram.value.setText(uikit::i18n::tr("Inactive"));
            zram.gauge.set(0, opt::Level::Normal);
            zram.caption.setText(uikit::i18n::tr("zRAM device not initialized"));
        }
        auto sysctl = [](const char* path) {
            const std::string s = ui::trim(slurp(path));
            return s.empty() ? std::string("–") : s;
        };
        swappiness.setText(sysctl("/proc/sys/vm/swappiness"));
        cachePressure.setText(sysctl("/proc/sys/vm/vfs_cache_pressure"));
        pageCluster.setText(sysctl("/proc/sys/vm/page-cluster"));
    }

    // Habits and processes --------------------------------------------------------------------------------

    void scan() {
        if (scanning) return;
        scanning = true;
        const std::string home = g_get_home_dir() ? g_get_home_dir() : "";
        gx::background([weak = weak_from_this(), home] {
            std::vector<opt::DbFile> files;
            for (const auto& p : opt::habitPaths(home)) {
                std::error_code ec;
                if (!fs::exists(p, ec)) continue;
                const auto t = fs::last_write_time(p, ec);
                files.push_back({static_cast<double>(t.time_since_epoch().count()), slurp(p)});
            }
            auto db = opt::mergeHabitDbs(files);
            auto procs = opt::readProcesses(db);
            std::vector<std::string> focus;
            for (const auto& entry : [] {
                     std::vector<std::string> v;
                     std::error_code ec;
                     for (const auto& d : fs::directory_iterator("/run/user", ec)) v.push_back((d.path() / "pulsaros-focused.json").string());
                     return v;
                 }()) {
                const std::string s = slurp(entry);
                if (!s.empty()) focus.push_back(s);
            }
            gx::toUi([weak, db = std::move(db), procs = std::move(procs), focus = std::move(focus)]() mutable {
                if (auto m = weak.lock()) {
                    m->scanning = false;
                    m->db = std::move(db);
                    m->allProcs = std::move(procs);
                    m->showHabits(focus);
                    m->showProcesses();
                }
            });
        });
    }

    void showHabits(const std::vector<std::string>& focusReports) {
        const auto fs = opt::focusStatus(focusReports, static_cast<double>(g_get_real_time()) / 1e6);
        if (fs.kind == opt::FocusStatus::Active)
            focusStatus.setText(i18n::message("Focus channel active (pulsaros-focus extension) — focused PID {pid}, report age {age}s",
                                              {{"pid", std::to_string(fs.pid)}, {"age", std::to_string(fs.ageSeconds)}}));
        else if (fs.kind == opt::FocusStatus::Stale)
            focusStatus.setText(uikit::i18n::tr("Focus report stale — log out and back in to reload the pulsaros-focus extension"));
        else
            focusStatus.setText(uikit::i18n::tr("Focus channel inactive — enable pulsaros-focus and log out/in (GNOME blocks Eval)"));
        focusStatus.color(fs.active ? LabelColor::Primary : LabelColor::Destructive);
        habitCount.setText(i18n::message("{profiles} learned profiles  •  {pins} manual pins",
                                         {{"profiles", std::to_string(db.habits.size())}, {"pins", std::to_string(db.overrides.size())}}));

        std::vector<Element> rows;
        const auto ranked = opt::rankedHabits(db);
        for (size_t i = 0; i < ranked.size() && i < 12; ++i) {
            const auto& h = ranked[i];
            const bool pinned = db.overrides.count(h.name) > 0;
            std::string badge;
            if (pinned)
                badge = i18n::message("Pinned: {priority}", {{"priority", uikit::i18n::tr(opt::priorityName(db.overrides.at(h.name)))}});
            else if (h.score >= 0.60)
                badge = i18n::message("Used often ({pct}%)", {{"pct", fixed(h.score * 100, 0)}});
            else
                badge = i18n::message("Used ({pct}%)", {{"pct", fixed(h.score * 100, 0)}});
            auto trash = Button(Icon::Trash).style(ButtonStyle::Borderless).tooltip(i18n::message("Delete the learned profile of “{name}”", {{"name", h.name}}));
            trash.onClick([this, name = h.name] { forget(name); });
            rows.push_back(verbatimRow(h.name,
                                       i18n::message("Focused: {time} ({count} active sessions)", {{"time", opt::focusTime(h.focusSeconds)}, {"count", std::to_string(h.focusCount)}}),
                                       {Label(badge).verbatim().font(TextStyle::Subheadline).secondary(), trash}));
        }
        if (ranked.size() > 12)
            rows.push_back(FormRow(Label(i18n::message("+ {n} more profiles. Erase the database to start learning from scratch.", {{"n", std::to_string(ranked.size() - 12)}})).secondary()));
        habits.setRows(rows);
    }

    void showProcesses() {
        const auto list = opt::visibleProcesses(allProcs, filter);
        std::string sig;
        for (const auto& p : list) sig += std::to_string(p.pid) + ":" + std::to_string(p.priority) + (p.pinned ? "p" : "") + ",";
        if (sig == procSignature) {
            for (const auto& p : list) {
                if (auto it = procSubtitles.find(p.pid); it != procSubtitles.end()) it->second.setText(subtitle(p));
            }
            return;
        }
        procSignature = sig;
        procSubtitles.clear();
        std::vector<Element> rows;
        for (const auto& p : list) {
            auto picker = Picker({uikit::i18n::tr("Turbo (-10)"), uikit::i18n::tr("High (-5)"), uikit::i18n::tr("Normal (0)"), uikit::i18n::tr("Low (+19)")}, p.priority);
            picker.onChange([this, p](int idx) {
                if (idx != p.priority) setPriority(p, idx);
            });
            Label sub;
            std::string title = p.name;
            rows.push_back(verbatimRow(title, subtitle(p), {picker}, &sub));
            procSubtitles[p.pid] = sub;
        }
        procs.setRows(rows);
    }

    static std::string subtitle(const opt::Process& p) {
        std::string s = i18n::message("PID {pid}  •  {ram} MB RAM  •  Nice {nice}", {{"pid", std::to_string(p.pid)}, {"ram", fixed(p.rssMb)}, {"nice", std::to_string(p.nice)}});
        if (p.focusMinutes > 0.5) s += "  •  " + i18n::message("{min}m active", {{"min", fixed(p.focusMinutes)}});
        if (p.pinned) s = uikit::i18n::tr("Pinned") + "  •  " + s;
        return s;
    }

    // Actions ---------------------------------------------------------------------------------------------

    void setPriority(const opt::Process& p, int idx) {
        // The pin is the lasting part (the daemon applies it itself within about a minute); renice is immediate.
        gx::run({kTool, "--pin", p.name, std::to_string(idx)}, [this, p, idx](const gx::ProcessResult& pin) {
            if (!pin.ok()) {
                procSignature.clear();
                showProcesses();
                ui::message(anchor, uikit::i18n::tr("Couldn't save the priority"), ui::trim(pin.err.empty() ? pin.out : pin.err));
                return;
            }
            gx::run(ss::asRoot({kTool, "--renice", std::to_string(p.pid), std::to_string(idx)}), [this, p](const gx::ProcessResult& r) {
                if (!r.ok())
                    ui::message(anchor, i18n::message("“{name}” is pinned", {{"name", p.name}}),
                                uikit::i18n::tr("The preference is saved and the optimizer will apply it shortly, but it could not be applied right now: ") + ui::trim(r.err));
                scan();
            });
        });
    }

    void forget(const std::string& name) {
        gx::run(ss::asRoot({kTool, "--forget-habit", name}), [this, name](const gx::ProcessResult& r) {
            if (!r.ok()) ui::message(anchor, uikit::i18n::tr("Couldn't delete the profile"), ui::trim(r.err));
            scan();
        });
    }

    void clearHabits() {
        gx::run(ss::asRoot({kTool, "--clear-habits"}), [this](const gx::ProcessResult& r) {
            if (!r.ok()) ui::message(anchor, uikit::i18n::tr("Couldn't erase the habit database"), ui::trim(r.err));
            scan();
        });
    }

    void compactMemory() {
        gx::run(ss::asRoot({kTool, "--compact-memory"}), [this](const gx::ProcessResult& r) {
            updateMetrics();
            if (r.ok())
                ui::message(anchor, uikit::i18n::tr("Memory flushed"), uikit::i18n::tr("Memory caches flushed, dentries freed & memory compacted."));
            else
                ui::message(anchor, uikit::i18n::tr("Couldn't flush the memory caches"), ui::trim(r.err.empty() ? uikit::i18n::tr("Authentication is required.") : r.err));
        });
    }

    void tick() {
        auto w = pageWidget.lock();
        if (!w || !w->host()) return;  // another panel is on screen
        updateMetrics();
        refreshService();
        scan();
    }
};

}  // namespace

Element optimizerPanel(Context& ctx) {
    if (!std::filesystem::exists(kTool))
        return ui::unavailable(Icon::Bolt, "Performance", "The Pulsar OS Optimizer (pulsaros-optimizer) is not installed.");
    auto m = std::make_shared<Model>();
    m->app = &ctx.app;
    m->anchor = ctx.anchor;

    auto flush = Button("Flush Page Cache & Compact Memory").style(ButtonStyle::Prominent);
    flush.onClick([model = m.get()] { model->compactMemory(); });
    auto erase = Button("Erase Habit Database…");
    erase.onClick([model = m.get(), a = ui::Anchor(erase)] {
        ui::confirm(a, uikit::i18n::tr("Erase the habit database?"),
                    uikit::i18n::tr("Every learned profile (focus time, sessions, scores) will be deleted. Manually pinned priorities are kept."),
                    uikit::i18n::tr("Erase"), [model] { model->clearHabits(); });
    });
    auto search = SearchField("Filter by process name or PID…");
    search.onChange([model = m.get()](const std::string& q) {
        model->filter = q;
        model->showProcesses();
    });

    m->updateMetrics();
    m->refreshService();
    m->scan();

    auto loopFn = std::make_shared<std::function<void()>>();
    *loopFn = [weak = std::weak_ptr<Model>(m), loopFn, &app = ctx.app] {
        if (auto model = weak.lock()) {
            model->tick();
            app.after(2.0, *loopFn);
        }
    };
    ctx.app.after(2.0, *loopFn);
    ctx.onShown.emplace("optimizer", [model = m.get()] { model->tick(); });

    auto kernel = FormRow(HStack({statColumn("vm.swappiness", m->swappiness), statColumn("vm.vfs_cache_pressure", m->cachePressure),
                                  statColumn("vm.page-cluster", m->pageCluster)})
                              .spacing(12));
    auto serviceSection = ui::section(
        "", {FormRow(uikit::i18n::tr("Adaptive Governor & Habit Engine"), m->service,
                     uikit::i18n::tr("Zero-lag desktop protection, zRAM compaction, and continuous workflow learning"))});
    auto metrics = ui::section(uikit::i18n::tr("System Resources & Pressure"), {m->cpu.element, m->ram.element, m->zram.element, kernel});
    auto actions = ui::section("", {FormRow(uikit::i18n::tr("Free Up Memory"), flush,
                                           uikit::i18n::tr("Drops the page cache and compacts memory right now"))});
    auto learnedSection = VStack({m->habits.element(),
                                  ui::section("", {FormRow(VStack({m->focusStatus, HStack({m->habitCount, Spacer(), erase}).align(Alignment::Center)}).spacing(6))})})
                              .spacing(8);
    auto procSection = VStack({ui::section(uikit::i18n::tr("All Running Processes & Priority Control"), {FormRow(search)}), m->procs.element()}).spacing(8);
    auto page = ui::page({serviceSection, metrics, actions, learnedSection, procSection}, m);
    m->pageWidget = page.widget();
    return page;
}
