// Privacy & Security > Ad Blocker: system-wide blocking of ads, trackers and malicious domains through /etc/hosts
// (hblock). The panel edits a working copy of the configuration (lists, allow and block exceptions) and applies it in
// one go; protection on/off and "update now" act at once. Everything goes through the backend's own command line
// (`pulsaros-hblock`, JSON), which asks polkit for the privileged part.
#include <glib.h>
#include <glib/gstdio.h>

#include <algorithm>
#include <ctime>
#include <filesystem>

#include "adblock_model.hpp"
#include "glib_support.hpp"
#include "panels.hpp"
#include "ui.hpp"

using namespace uikit;

namespace {

const std::string kCli = [] {
    const char* v = std::getenv("PULSAROS_HBLOCK_CLI");
    return std::string(v && *v ? v : "/usr/bin/pulsaros-hblock");
}();

std::string defaultName(const std::string& url) {
    std::string s = url;
    if (auto p = s.find("://"); p != std::string::npos) s = s.substr(p + 3);
    const auto slash = s.find('/');
    const std::string host = s.substr(0, slash);
    std::string tail = slash == std::string::npos ? "" : s.substr(slash + 1);
    while (!tail.empty() && tail.back() == '/') tail.pop_back();
    if (auto q = tail.find_first_of("?#"); q != std::string::npos) tail.resize(q);
    if (auto l = tail.rfind('/'); l != std::string::npos) tail = tail.substr(l + 1);
    return tail.empty() ? host : host + "/" + tail;
}

std::string trimmed(const std::string& s) { return ui::trim(s); }

std::string count(std::int64_t n) {
    std::string digits = std::to_string(n), out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0) out += ' ';  // thin grouping, no locale dependence
        out += digits[i];
    }
    return out;
}

struct Model {
    App* app = nullptr;
    Element anchor;
    adb::Config saved, edited;
    adb::Overview ov;
    bool busy = false;
    bool loaded = false;
    int pendingLoads = 0;
    std::string pendingConfig, pendingOverview;

    // widgets
    Toggle protection{"", false};
    Button update{"Update now"};
    bool syncing = false;
    Label status{""};
    Label note{""};
    Element noteRow;
    VStack dirtyBar{{}};
    Label dirtyLabel{""};
    Button discard{"Discard"};
    Button apply{"Apply"};
    ProgressBar spinner = ProgressSpinner();
    Element busyRow;
    Label busyLabel{""};
    ui::DynamicSection custom{uikit::i18n::tr("Blocklists"), uikit::i18n::tr("No lists of your own yet. Add one below.")};
    TextField addUrl{"Add a list (URL)"};
    Button addUrlButton{"Add"};
    Label addMsg{""};
    ui::DynamicSection builtin{"", uikit::i18n::tr("No default lists.")};
    Button builtinToggle{Icon::ChevronRight, ""};
    bool builtinOpen = false;
    TextField ruleField{"example.com"};
    Picker ruleKind{{uikit::i18n::tr("Allow"), uikit::i18n::tr("Block")}, 0};
    Button ruleAdd{"Add"};
    Label ruleMsg{""};
    ui::DynamicSection rules{uikit::i18n::tr("Exceptions"), uikit::i18n::tr("No exceptions.")};
    TextField checkField{"example.com"};
    Button checkButton{"Check"};
    Label checkResult{""};

    Model() {
        status.font(TextStyle::Subheadline).secondary();
        note.font(TextStyle::Subheadline);
        addMsg.font(TextStyle::Subheadline).color(LabelColor::Destructive);
        ruleMsg.font(TextStyle::Subheadline).color(LabelColor::Destructive);
        checkResult.font(TextStyle::Subheadline);
        addMsg.setHidden(true);
        ruleMsg.setHidden(true);
        checkResult.setHidden(true);
        busyLabel.font(TextStyle::Subheadline).secondary();
        spinner.frame(18, 18);
        busyRow = HStack({spinner, busyLabel, Spacer()}).spacing(8).align(Alignment::Center).padding(Insets(0, 4));
        busyRow.widget()->setHidden(true);
        noteRow = Element(note);
        note.setHidden(true);
        protection.onChange([this](bool on) {
            if (!syncing) setProtection(on);
        });
        update.onClick([this] { runAction("update", {}, uikit::i18n::tr("Updating lists...")); });
        discard.onClick([this] {
            edited = saved;
            rebuild();
        });
        apply.style(ButtonStyle::Prominent).onClick([this] { applyChanges(); });
        addUrlButton.onClick([this] { addList(); });
        addUrl.onSubmit([this](const std::string&) { addList(); });
        ruleAdd.onClick([this] { addRule(); });
        ruleField.onSubmit([this](const std::string&) { addRule(); });
        checkButton.onClick([this] { checkDomain(); });
        checkField.onSubmit([this](const std::string&) { checkDomain(); });
        builtinToggle.style(ButtonStyle::Borderless).onClick([this] {
            builtinOpen = !builtinOpen;
            builtin.setHidden(!builtinOpen);
            builtinToggle.icon(builtinOpen ? Icon::ChevronDown : Icon::ChevronRight);
        });
        builtin.setHidden(true);
        dirtyLabel.font(TextStyle::Headline);
    }

    // Loading ---------------------------------------------------------------------------------------------

    void refresh() {
        if (pendingLoads) return;
        pendingLoads = 2;
        gx::run({kCli, "overview"}, [this](const gx::ProcessResult& r) {
            pendingOverview = r.out;
            if (r.status == -1) pendingOverview.clear();
            if (--pendingLoads == 0) finishLoad();
        }, false);
        gx::run({kCli, "config"}, [this](const gx::ProcessResult& r) {
            pendingConfig = r.out;
            if (--pendingLoads == 0) finishLoad();
        }, false);
    }

    void finishLoad() {
        ov = adb::parseOverview(pendingOverview);
        saved = adb::parseConfig(pendingConfig);
        // A refresh never throws away what the user is editing; it only replaces the baseline.
        if (!loaded) edited = saved;
        loaded = true;
        rebuild();
    }

    // Status ----------------------------------------------------------------------------------------------

    void setNote(const std::string& text, bool error) {
        note.setText(text);
        note.color(error ? LabelColor::Destructive : LabelColor::Secondary);
        note.setHidden(text.empty());
    }

    void setBusy(bool on, const std::string& text = {}) {
        busy = on;
        busyLabel.setText(text);
        busyRow.widget()->setHidden(!on);
        protection.setDisabled(on || !ov.installed);
        update.setDisabled(on || !ov.enabled);
        apply.setDisabled(on);
        discard.setDisabled(on);
    }

    void rebuildStatus() {
        syncing = true;
        protection.setOn(ov.enabled);
        syncing = false;
        protection.setDisabled(busy || !ov.installed);
        update.setDisabled(busy || !ov.enabled);
        if (!ov.valid) {
            status.setText(uikit::i18n::tr("The ad blocker could not be read."));
        } else if (!ov.installed) {
            status.setText(uikit::i18n::tr("hblock is not installed."));
        } else if (ov.enabled) {
            const std::int64_t when = ov.hasState && ov.stateUpdated ? ov.stateUpdated : ov.hostsMtime;
            status.setText(i18n::message("{count} domains blocked · updated {when}",
                                         {{"count", count(ov.blocked)}, {"when", adb::ago(std::max<std::int64_t>(0, std::time(nullptr) - when))}}));
        } else {
            status.setText(uikit::i18n::tr("Protection is off"));
        }
    }

    // Rows ------------------------------------------------------------------------------------------------

    std::string listStatus(const adb::BlockList& edit) const {
        auto it = std::find_if(saved.lists.begin(), saved.lists.end(), [&](const adb::BlockList& s) { return s.url == edit.url; });
        if (it == saved.lists.end()) return uikit::i18n::tr("Not applied yet");
        const adb::BlockList& l = *it;
        if (!l.status.known) return "";
        if (l.status.stale) return uikit::i18n::tr("Using the last good copy") + " · " + adb::errorText(l.status.error);
        if (!l.status.ok) return adb::errorText(l.status.error);
        return i18n::message("{count} domains", {{"count", count(l.status.count)}});
    }

    Element listRow(size_t index) {
        const auto& l = edited.lists[index];
        auto toggle = Toggle("", l.enabled).onChange([this, url = l.url](bool on) {
            for (auto& e : edited.lists)
                if (e.url == url) e.enabled = on;
            updateDirty();
        });
        toggle.tooltip(l.name);
        std::vector<Element> controls;
        std::string sub = listStatus(l);
        if (!l.builtin) {
            auto remove = Button(Icon::Trash).style(ButtonStyle::Borderless).tooltip("Remove");
            remove.onClick([this, url = l.url] {
                edited.lists.erase(std::remove_if(edited.lists.begin(), edited.lists.end(), [&](const adb::BlockList& e) { return e.url == url; }),
                                   edited.lists.end());
                rebuild();
            });
            controls.push_back(remove);
            sub = sub.empty() ? l.url : l.url + " · " + sub;
        }
        controls.push_back(toggle);
        std::vector<Element> line{VStack({Label(l.name).verbatim().lineLimit(1), Label(sub).verbatim().font(TextStyle::Subheadline).secondary().lineLimit(1)}).spacing(1), Spacer()};
        for (auto& c : controls) line.push_back(c);
        return FormRow(HStack(line).spacing(8).align(Alignment::Center));
    }

    void rebuild() {
        rebuildStatus();
        std::vector<Element> mine, defaults;
        int builtinCount = 0;
        for (size_t i = 0; i < edited.lists.size(); ++i) {
            (edited.lists[i].builtin ? defaults : mine).push_back(listRow(i));
            builtinCount += edited.lists[i].builtin ? 1 : 0;
        }
        custom.setRows(mine);
        builtin.setRows(defaults);
        builtinToggle.setTitle(i18n::message("Default lists ({count})", {{"count", std::to_string(builtinCount)}}));

        std::vector<Element> ruleRows;
        auto addRows = [&](const std::vector<std::string>& v, bool allow) {
            for (const auto& d : v) {
                auto remove = Button(Icon::Trash).style(ButtonStyle::Borderless).tooltip("Remove");
                remove.onClick([this, d, allow] {
                    auto& vec = allow ? edited.allow : edited.deny;
                    vec.erase(std::remove(vec.begin(), vec.end(), d), vec.end());
                    rebuild();
                });
                ruleRows.push_back(FormRow(HStack({Label(d).verbatim().lineLimit(1), Spacer(),
                                                   Label(allow ? uikit::i18n::tr("Allow") : uikit::i18n::tr("Block")).font(TextStyle::Subheadline).secondary(), remove})
                                               .spacing(8)
                                               .align(Alignment::Center)));
            }
        };
        addRows(edited.allow, true);
        addRows(edited.deny, false);
        rules.setRows(ruleRows);
        rules.setTitle(ruleRows.empty() ? uikit::i18n::tr("Exceptions") : i18n::message("Exceptions ({count})", {{"count", std::to_string(ruleRows.size())}}));
        updateDirty();
    }

    void updateDirty() {
        const int n = adb::changeCount(saved, edited);
        dirtyBar.setHidden(n == 0);
        dirtyLabel.setText(i18n::message("{count} unapplied changes", {{"count", std::to_string(n)}}));
    }

    // Actions ---------------------------------------------------------------------------------------------

    void setProtection(bool on) {
        runAction(on ? "enable" : "disable", {}, on ? uikit::i18n::tr("The first update downloads about 50 lists and can take a minute.") : uikit::i18n::tr("Working..."), [this, on](const adb::Action& a) {
            if (!a.ok) {
                syncing = true;
                protection.setOn(!on);
                syncing = false;
                return;
            }
            if (on)
                setNote(i18n::message("Protection turned on: {total} domains blocked.", {{"total", count(a.total)}}), false);
            else
                setNote(uikit::i18n::tr("Protection turned off."), false);
        });
    }

    void runAction(const std::string& what, std::vector<std::string> extra, const std::string& busyText,
                   std::function<void(const adb::Action&)> done = {}) {
        if (busy) return;
        setBusy(true, busyText);
        setNote("", false);
        std::vector<std::string> argv{kCli, "action", what};
        for (auto& e : extra) argv.push_back(e);
        gx::run(argv, [this, what, done](const gx::ProcessResult& r) {
            setBusy(false);
            auto a = adb::parseAction(r.out);
            if (r.status == -1) a = {false, "no_helper"};
            if (!a.ok) {
                std::string code = a.code == "validation" && !a.rawErrors.empty() ? a.rawErrors : a.code;
                // pkexec: 126 = not authorised, 127 = the user dismissed the dialog
                if (a.code == "internal" && (r.status == 126 || r.status == 127)) code = "auth_cancelled";
                setNote(adb::errorText(code, a.detail), true);
            } else if (what == "update") {
                std::string t = i18n::message("Updated: {total} domains from {lists} lists.", {{"total", count(a.total)}, {"lists", count(a.lists)}});
                if (a.failed > 0) t += " " + i18n::message("{failed} lists could not be downloaded.", {{"failed", count(a.failed)}});
                setNote(t, a.failed > 0);
            }
            if (done) done(a);
            refresh();
        });
    }

    void applyChanges() {
        if (busy) return;
        const std::string dir = g_get_user_runtime_dir() ? g_get_user_runtime_dir() : g_get_tmp_dir();
        char* path = g_build_filename(dir.c_str(), "pulsaros-hblock-apply.json", nullptr);
        const std::string json = adb::configJson(edited);
        GError* err = nullptr;
        if (!g_file_set_contents(path, json.c_str(), static_cast<gssize>(json.size()), &err)) {
            setNote(adb::errorText("internal", err ? err->message : ""), true);
            if (err) g_error_free(err);
            g_free(path);
            return;
        }
        g_chmod(path, 0600);
        const std::string file = path;
        g_free(path);
        runAction("apply", {"--file", file}, uikit::i18n::tr("Updating lists..."), [this, file](const adb::Action& a) {
            g_remove(file.c_str());
            if (!a.ok) return;
            saved = edited;  // until the refresh brings the helper's own view
            if (a.updated) {
                setNote(i18n::message("Applied. {count} domains are blocked.", {{"count", count(a.total)}}), false);
                if (a.failed > 0) setNote(note.text() + " " + i18n::message("{failed} lists could not be downloaded.", {{"failed", count(a.failed)}}), true);
            } else {
                setNote(uikit::i18n::tr("Saved. The changes will be used the next time protection is turned on."), false);
            }
            loaded = false;  // take the helper's view as the new baseline
        });
    }

    void showAddMessage(Label& label, const std::string& text, bool error) {
        label.setText(text);
        label.color(error ? LabelColor::Destructive : LabelColor::Secondary);
        label.setHidden(text.empty());
    }

    void addList() {
        const std::string url = trimmed(addUrl.value());
        if (auto e = adb::checkUrlShape(url); !e.empty()) return showAddMessage(addMsg, adb::errorText(e), true);
        if (std::any_of(edited.lists.begin(), edited.lists.end(), [&](const adb::BlockList& l) { return l.url == url; }))
            return showAddMessage(addMsg, adb::errorText("dup"), true);
        addUrlButton.setDisabled(true);
        addUrlButton.setTitle(uikit::i18n::tr("Checking..."));
        showAddMessage(addMsg, "", false);
        gx::run({kCli, "preview", url}, [this, url](const gx::ProcessResult& r) {
            addUrlButton.setDisabled(false);
            addUrlButton.setTitle(uikit::i18n::tr("Add"));
            const auto p = adb::parsePreview(r.out);
            if (!p.ok) return showAddMessage(addMsg, adb::errorText(p.error), true);
            adb::BlockList l;
            l.url = p.url.empty() ? url : p.url;
            l.name = defaultName(l.url);
            edited.lists.push_back(l);
            addUrl.setText("");
            showAddMessage(addMsg, i18n::message("Found {count} domains in this list.", {{"count", count(p.count)}}), false);
            rebuild();
        }, false);
    }

    void addRule() {
        std::string code;
        const std::string d = adb::validateDomain(ruleField.value(), code);
        if (d.empty()) return showAddMessage(ruleMsg, adb::errorText(code), true);
        const bool allow = ruleKind.selectedIndex() == 0;
        auto& vec = allow ? edited.allow : edited.deny;
        if (std::find(vec.begin(), vec.end(), d) != vec.end()) return showAddMessage(ruleMsg, adb::errorText("domain_dup"), true);
        vec.push_back(d);
        ruleField.setText("");
        showAddMessage(ruleMsg, "", false);
        rebuild();
    }

    void checkDomain() {
        std::string code;
        const std::string d = adb::validateDomain(checkField.value(), code);
        if (d.empty()) {
            checkResult.setText(adb::errorText(code));
            checkResult.color(LabelColor::Destructive);
            checkResult.setHidden(false);
            return;
        }
        checkButton.setDisabled(true);
        checkButton.setTitle(uikit::i18n::tr("Checking..."));
        gx::run({kCli, "check", d}, [this, d](const gx::ProcessResult& r) {
            checkButton.setDisabled(false);
            checkButton.setTitle(uikit::i18n::tr("Check"));
            const auto c = adb::parseCheck(r.out);
            std::string text;
            if (!c.ok) {
                text = adb::errorText(c.error);
            } else {
                auto names = [](const std::vector<adb::Check::Hit>& hits, bool enabled) {
                    std::string s;
                    for (const auto& h : hits)
                        if (h.enabled == enabled) s += (s.empty() ? "" : ", ") + h.name;
                    return s;
                };
                if (c.blocked) {
                    text = i18n::message("{domain} is blocked.", {{"domain", d}});
                    if (const auto n = names(c.lists, true); !n.empty()) text += "\n" + i18n::message("Blocked by: {names}", {{"names", n}});
                    if (c.denied) text += "\n" + uikit::i18n::tr("It is in your block exceptions.");
                } else {
                    text = i18n::message("{domain} is not blocked.", {{"domain", d}});
                    if (c.allowed) text += "\n" + uikit::i18n::tr("It is in your allow exceptions, so it is let through.");
                    if (!c.enabled) text += "\n" + uikit::i18n::tr("Protection is off, so nothing is blocked right now.");
                    if (const auto n = names(c.lists, false); !n.empty())
                        text += "\n" + i18n::message("It appears in a list that is currently turned off: {names}", {{"names", n}});
                }
            }
            checkResult.setText(text);
            checkResult.color(c.ok && c.blocked ? LabelColor::Primary : c.ok ? LabelColor::Secondary : LabelColor::Destructive);
            checkResult.setHidden(false);
        }, false);
    }
};

}  // namespace

Element adblockPanel(Context& ctx) {
    if (!std::filesystem::exists(kCli))
        return ui::unavailable(Icon::Shield, "Ad Blocker", "The ad blocker backend (pulsaros-hblock) is not installed.");
    auto m = std::make_shared<Model>();
    m->app = &ctx.app;
    m->anchor = ctx.anchor;
    m->dirtyBar = VStack({ui::section("", {FormRow(HStack({m->dirtyLabel, Spacer(), m->discard, m->apply}).spacing(8).align(Alignment::Center))})});
    m->dirtyBar.setHidden(true);

    // The status line sits under the title of the row: a second label inside the same card.
    auto headCard = ui::section("", {FormRow(HStack({VStack({Label("Protection").font(TextStyle::Headline), m->status}).spacing(1), Spacer(), m->update, m->protection})
                                                 .spacing(10)
                                                 .align(Alignment::Center))});

    auto addRow = ui::section("", {FormRow(HStack({m->addUrl.width(300), m->addUrlButton}).spacing(8).align(Alignment::Center))});
    auto ruleRow = ui::section("", {FormRow(HStack({m->ruleField.width(220), m->ruleKind, m->ruleAdd}).spacing(8).align(Alignment::Center))});
    auto checkRow = ui::section(uikit::i18n::tr("Check a domain"), {FormRow(HStack({m->checkField.width(300), m->checkButton}).spacing(8).align(Alignment::Center))});

    m->refresh();
    // Screenshot runs: UIKIT_DEMO=adblock:expand opens the default lists, adblock:edit also makes an edit and a rule.
    if (ctx.demo == "expand" || ctx.demo == "edit")
        ctx.app.after(1.0, [model = m.get(), edit = ctx.demo == "edit"] {
            model->builtinToggle->click();
            if (!edit) return;
            if (!model->edited.lists.empty()) model->edited.lists.front().enabled = !model->edited.lists.front().enabled;
            model->edited.deny.push_back("tracker.example.com");
            model->rebuild();
        });
    ctx.onShown.emplace("adblock", [model = m.get()] { if (!model->busy) model->refresh(); });
    return ui::page({headCard, m->busyRow, m->noteRow, m->dirtyBar, VStack({m->custom.element(), addRow, m->addMsg}).spacing(8),
                     VStack({HStack({m->builtinToggle, Spacer()}), m->builtin.element()}).spacing(4),
                     VStack({m->rules.element(), ruleRow, m->ruleMsg}).spacing(8), VStack({checkRow, m->checkResult}).spacing(8),
                     Label("Blocks through the hosts file; does not count queries.").font(TextStyle::Subheadline).secondary()},
                    m);
}
