#include "plugin.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace finder {

bool PluginInfo::can(const std::string& c) const { return std::find(capabilities.begin(), capabilities.end(), c) != capabilities.end(); }

bool PluginInfo::handles(const std::string& m, const std::string& e) const {
    for (const auto& t : mime) {
        if (t == m) return true;
        if (t.size() > 2 && t.compare(t.size() - 2, 2, "/*") == 0 && m.compare(0, t.size() - 1, t, 0, t.size() - 1) == 0) return true;
    }
    return !e.empty() && std::find(extensions.begin(), extensions.end(), e) != extensions.end();
}

std::string findHelperProgram(const std::string& pluginId, const std::string& tool) {
    std::vector<std::string> dirs;
    if (const char* e = std::getenv("PULSAR_FILES_LIBEXEC"); e && *e) dirs.push_back(e);
    char self[4096];
    const ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (n > 0) dirs.push_back(fs::path(std::string(self, static_cast<std::size_t>(n))).parent_path().string());
    dirs.push_back("/usr/lib/pulsar-files/plugins/" + pluginId + "/libexec");
    if (const char* h = std::getenv("HOME")) dirs.push_back(std::string(h) + "/.local/lib/pulsar-files/plugins/" + pluginId + "/libexec");
    for (const auto& d : dirs) {
        const std::string p = d + "/" + tool;
        if (access(p.c_str(), X_OK) == 0) return p;
    }
    return {};
}

namespace {
bool validId(const std::string& id) {
    if (id.size() < 3 || id.size() > 100 || id.find('.') == std::string::npos) return false;
    return std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::islower(c) || std::isdigit(c) || c == '.' || c == '-'; });
}

std::vector<std::string> strings(const json::Value& v) {
    std::vector<std::string> out;
    for (const auto& i : v.items()) if (i.isString()) out.push_back(i.str());
    return out;
}

PluginInfo builtinPdf() {
    PluginInfo p;
    p.id = "es.inled.files.pdf";
    p.name = "PDF";
    p.version = "1";
    p.mime = {"application/pdf"};
    p.extensions = {"pdf"};
    p.capabilities = {"preview", "viewer", "text", "edit", "ocr", "print"};
    p.providerType = "helper";
    p.exec = findHelperProgram(p.id, "pulsar-files-pdftool");
    p.priority = 100;
    p.limits.memoryMb = 2048;
    p.limits.timeoutMs = 30000;
    p.limits.cpuSeconds = 60;
    p.limits.fileMb = 1024;
    p.maxPages = 5000;
    return p;
}

PluginInfo builtinImage() {
    PluginInfo p;
    p.id = "es.inled.files.image";
    p.name = "Images";
    p.version = "1";
    p.mime = {"image/png", "image/jpeg", "image/bmp", "image/gif", "image/x-tga", "image/vnd.adobe.photoshop"};
    p.extensions = {"png", "jpg", "jpeg", "jpe", "bmp", "gif", "tga"};
    p.capabilities = {"preview", "viewer", "edit", "ocr"};
    p.providerType = "helper";
    p.exec = findHelperProgram(p.id, "pulsar-files-imgtool");
    p.priority = 100;
    p.limits.memoryMb = 2048;
    p.limits.timeoutMs = 30000;
    p.limits.cpuSeconds = 60;
    p.limits.fileMb = 1024;
    return p;
}
}  // namespace

bool PluginRegistry::parseManifest(const std::string& text, const std::string& libRoot, PluginInfo* out, std::string* error) {
    bool ok = false;
    const json::Value m = json::Value::parse(text, &ok);
    auto bad = [&](const char* why) { if (error) *error = why; return false; };
    if (!ok || !m.isObject()) return bad("not valid JSON");
    if (m["api"].integer() != 1) return bad("unsupported api (need 1)");
    PluginInfo p;
    p.id = m["id"].str();
    if (!validId(p.id)) return bad("invalid id");
    p.name = m["name"].str(p.id);
    p.version = m["version"].str("0");
    p.mime = strings(m["mime"]);
    p.extensions = strings(m["extensions"]);
    if (p.mime.empty() && p.extensions.empty()) return bad("no mime types or extensions");
    p.capabilities = strings(m["capabilities"]);
    static const char* known[] = {"preview", "viewer", "edit", "ocr", "text", "print"};
    for (const auto& c : p.capabilities)
        if (std::none_of(std::begin(known), std::end(known), [&](const char* k) { return c == k; })) return bad("unknown capability");
    p.providerType = m["provider"]["type"].str();
    if (p.providerType != "helper") return bad("only helper providers can come from a manifest");
    const std::string rel = m["provider"]["exec"].str();
    if (rel.empty() || rel[0] == '/' || rel.find("..") != std::string::npos) return bad("provider.exec must be a relative path without '..'");
    p.exec = libRoot + "/" + rel;
    struct stat st{};
    if (stat(p.exec.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || access(p.exec.c_str(), X_OK) != 0) return bad("helper program not found or not executable");
    if (st.st_mode & S_IWOTH) return bad("helper program is world-writable");
    p.priority = std::clamp(m["priority"].integer(10), 0, 1000);
    const auto& lim = m["limits"];
    // Files clamps what a plugin asks for (docs/files-plugins.md section 2).
    p.limits.timeoutMs = std::clamp(lim["timeout_ms"].integer(15000), 100, 120000);
    p.limits.memoryMb = std::clamp(lim["memory_mb"].integer(1024), 64, 4096);
    p.limits.cpuSeconds = std::clamp(lim["cpu_s"].integer(20), 1, 120);
    p.limits.fileMb = std::clamp(lim["max_file_mb"].integer(256), 1, 4096);
    p.maxPages = std::clamp(lim["max_pages"].integer(500), 1, 100000);
    for (const auto& a : m["toolbar"].items()) {
        ToolbarAction t{a["id"].str(), a["label"].str(), a["icon"].str(), a["shortcut"].str(), a["group"].str("tools"), a["needs"].str()};
        if (!t.id.empty() && !t.label.empty()) p.toolbar.push_back(std::move(t));
    }
    *out = std::move(p);
    return true;
}

PluginRegistry& PluginRegistry::instance() {
    static PluginRegistry r;
    if (!r.m_loaded) r.reload();
    return r;
}

void PluginRegistry::reload(std::vector<std::string>* problems) {
    m_loaded = true;
    m_plugins.clear();
    m_problems.clear();
    for (PluginInfo p : {builtinPdf(), builtinImage()}) {
        if (p.exec.empty()) { m_problems.push_back(p.id + ": helper program not found"); continue; }
        m_plugins.push_back(std::move(p));
    }
    std::vector<std::pair<std::string, std::string>> roots = {{"/usr/share/pulsar-files/plugins", "/usr/lib/pulsar-files/plugins"}};
    if (const char* h = std::getenv("HOME")) roots.push_back({std::string(h) + "/.local/share/pulsar-files/plugins", std::string(h) + "/.local/lib/pulsar-files/plugins"});
    if (const char* e = std::getenv("PULSAR_FILES_PLUGIN_DIR"); e && *e) roots.push_back({e, e});  // tests
    for (std::size_t r = 0; r < roots.size(); ++r) {
        std::error_code ec;
        for (const auto& f : fs::directory_iterator(roots[r].first, ec)) {
            const std::string name = f.path().filename().string();
            if (name.size() < 13 || name.compare(name.size() - 12, 12, ".plugin.json") != 0) continue;
            std::ifstream in(f.path());
            std::stringstream ss;
            ss << in.rdbuf();
            if (ss.str().size() > (256u << 10)) { m_problems.push_back(name + ": manifest too large"); continue; }
            PluginInfo p;
            std::string err;
            const std::string id = name.substr(0, name.size() - 12);
            if (!parseManifest(ss.str(), roots[r].second + "/" + id, &p, &err)) { m_problems.push_back(name + ": " + err); continue; }
            p.system = r == 0;
            // A user plugin can't replace a system one with the same id.
            if (std::any_of(m_plugins.begin(), m_plugins.end(), [&](const PluginInfo& o) { return o.id == p.id; })) { m_problems.push_back(name + ": id already provided by another plugin"); continue; }
            m_plugins.push_back(std::move(p));
        }
    }
    std::stable_sort(m_plugins.begin(), m_plugins.end(), [](const PluginInfo& a, const PluginInfo& b) { return a.priority > b.priority; });
    if (problems) *problems = m_problems;
}

const PluginInfo* PluginRegistry::find(const std::string& mime, const std::string& ext, const std::string& capability) const {
    for (const auto& p : m_plugins)
        if (p.can(capability) && p.handles(mime, ext)) return &p;
    return nullptr;
}

std::string PluginRegistry::describe() const {
    std::string out;
    for (const auto& p : m_plugins) {
        out += p.id + "  " + p.name + " " + p.version + "  priority " + std::to_string(p.priority) + "\n    types:";
        for (const auto& t : p.mime) out += " " + t;
        out += "\n    capabilities:";
        for (const auto& c : p.capabilities) out += " " + c;
        out += "\n    helper: " + p.exec + "\n";
    }
    for (const auto& pr : m_problems) out += "rejected: " + pr + "\n";
    return out;
}

// --- DocumentSession ----------------------------------------------------------------------------------------

DocumentSession::DocumentSession(PluginInfo plugin) : m_plugin(std::move(plugin)) {}
DocumentSession::~DocumentSession() { shutdown(); }

void DocumentSession::shutdown() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_proc.alive()) {
        m_proc.writeLine("{\"op\":\"close\",\"id\":0}");
        m_proc.stop(1500);
    }
    if (!m_scratch.empty()) {
        std::error_code ec;
        fs::remove_all(m_scratch, ec);
        m_scratch.clear();
    }
}

bool DocumentSession::ensureStarted(std::string* error) {
    if (m_proc.alive()) return true;
    if (m_scratch.empty()) {
        const char* rt = std::getenv("XDG_RUNTIME_DIR");
        std::string base = rt && *rt ? std::string(rt) : std::string("/tmp");
        std::string tmpl = base + "/pulsar-files-XXXXXX";
        std::vector<char> buf(tmpl.begin(), tmpl.end());
        buf.push_back('\0');
        if (!mkdtemp(buf.data())) { *error = "Can't create a working folder."; return false; }
        m_scratch = buf.data();
    }
    SandboxLimits l = m_plugin.limits;
    l.scratchDir = m_scratch;
    l.cpuSeconds = std::max(l.cpuSeconds, 600);  // CPU of a long-lived session is bounded by the per-request timeout instead
    if (!m_proc.start({m_plugin.exec, "--pulsar-files-api=1"}, l, error)) return false;
    std::string hello;
    bool timedOut = false;
    if (!m_proc.readLine(&hello, 5000, &timedOut)) {
        *error = "The viewer didn't start.";
        m_proc.stop(0);
        return false;
    }
    bool ok = false;
    const json::Value h = json::Value::parse(hello, &ok);
    if (!ok || h["hello"].integer() != 1) {
        *error = "The viewer doesn't speak this version of the protocol.";
        m_proc.stop(0);
        return false;
    }
    m_saveOps = strings(h["save_ops"]);
    return true;
}

json::Value DocumentSession::call(json::Value req, int timeoutMs) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto fail = [](const std::string& why) {
        json::Value v = json::Value::object();
        v.set("ok", false);
        v.set("error", why);
        return v;
    };
    std::string error;
    if (!ensureStarted(&error)) return fail(error);
    const int id = m_nextId++;
    req.set("id", id);
    if (!m_proc.writeLine(req.dump())) { m_proc.stop(0); return fail("The viewer stopped working."); }
    const int limit = timeoutMs > 0 ? timeoutMs : m_plugin.limits.timeoutMs;
    for (int tries = 0; tries < 4; ++tries) {
        std::string line;
        bool timedOut = false;
        if (!m_proc.readLine(&line, limit, &timedOut)) {
            m_proc.stop(0);
            return fail(timedOut ? "This file took too long to open." : "The viewer stopped working.");
        }
        bool ok = false;
        json::Value r = json::Value::parse(line, &ok);
        if (!ok || !r.isObject()) { m_proc.stop(0); return fail("The viewer sent something unreadable."); }
        if (r["id"].integer(-1) != id) continue;  // a late reply to an abandoned request
        // Files only reads files the helper wrote in its scratch folder.
        if (r.has("file")) {
            std::error_code ec;
            const fs::path f = fs::weakly_canonical(r["file"].str(), ec), root = fs::weakly_canonical(m_scratch, ec);
            if (ec || f.string().compare(0, root.string().size() + 1, root.string() + "/") != 0) return fail("The viewer sent an unsafe file name.");
        }
        return r;
    }
    return fail("The viewer got out of step.");
}

DocumentSession::OpenInfo DocumentSession::open(const std::string& path, const std::string& password) {
    OpenInfo info;
    json::Value req = json::Value::object();
    req.set("op", "open");
    req.set("path", path);
    if (!password.empty()) req.set("password", password);
    const json::Value r = call(std::move(req));
    if (!r["ok"].boolean()) {
        info.error = r["error"].str("This file can't be opened.");
        info.needsPassword = r["needs_password"].boolean();
        return info;
    }
    info.ok = true;
    info.pages = std::min(r["pages"].integer(), m_plugin.maxPages);
    for (const auto& s : r["page_sizes"].items()) info.sizes.push_back({static_cast<float>(s.at(0).number(612)), static_cast<float>(s.at(1).number(792))});
    info.defaultSize = {static_cast<float>(r["default_size"].at(0).number(612)), static_cast<float>(r["default_size"].at(1).number(792))};
    info.hasText = r["has_text"].boolean();
    info.metadata = r["metadata"];
    info.saveOps = m_saveOps;
    return info;
}

}  // namespace finder
