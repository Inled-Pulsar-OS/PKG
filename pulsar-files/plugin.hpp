#pragma once

// Plugin registry and helper sessions (docs/files-plugins.md). A plugin is a manifest plus a provider; the two
// document plugins that ship with Files (PDF and images) are helpers like any third-party one.

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "mini_json.hpp"
#include "sandbox.hpp"

namespace finder {

struct ToolbarAction {
    std::string id, label, icon, shortcut, group, needs;
};

struct PluginInfo {
    std::string id, name, version;
    std::vector<std::string> mime, extensions, capabilities;
    std::string providerType;  ///< "builtin" or "helper"
    std::string exec;          ///< absolute path of the helper ("" for builtin)
    int priority = 0;
    SandboxLimits limits;
    int maxPages = 500;
    std::vector<ToolbarAction> toolbar;
    bool system = true;

    [[nodiscard]] bool can(const std::string& capability) const;
    [[nodiscard]] bool handles(const std::string& mime, const std::string& ext) const;
};

class PluginRegistry {
public:
    static PluginRegistry& instance();
    /// Re-reads the built-in table and the manifest folders. `problems` (optional) receives why manifests were rejected.
    void reload(std::vector<std::string>* problems = nullptr);
    /// Best plugin for the type that has `capability` ("preview", "viewer"), or nullptr.
    [[nodiscard]] const PluginInfo* find(const std::string& mime, const std::string& ext, const std::string& capability) const;
    [[nodiscard]] const std::vector<PluginInfo>& all() const { return m_plugins; }
    /// `pulsar-files --list-plugins`.
    [[nodiscard]] std::string describe() const;

    /// Parses one manifest; false with `error` if it breaks the contract. `baseLib` is the folder `exec` is relative to.
    static bool parseManifest(const std::string& jsonText, const std::string& libRoot, PluginInfo* out, std::string* error);

private:
    std::vector<PluginInfo> m_plugins;
    std::vector<std::string> m_problems;
    bool m_loaded = false;
};

/// A running helper for one document. Calls are serialised; all of them block, so call from a worker thread.
class DocumentSession {
public:
    explicit DocumentSession(PluginInfo plugin);
    ~DocumentSession();

    struct OpenInfo {
        bool ok = false;
        bool needsPassword = false;
        std::string error;
        int pages = 0;
        std::vector<std::pair<float, float>> sizes;  ///< first 64 pages, points (or pixels for images)
        std::pair<float, float> defaultSize{612, 792};
        bool hasText = false;
        json::Value metadata;
        std::vector<std::string> saveOps;
    };
    OpenInfo open(const std::string& path, const std::string& password = {});
    /// Sends `req` (an "id" is added) and returns the reply; on timeout, crash or a malformed reply returns
    /// {ok:false,error:...} and the helper is restarted by the next open().
    json::Value call(json::Value req, int timeoutMs = 0);
    void shutdown();
    [[nodiscard]] const std::string& scratchDir() const { return m_scratch; }
    [[nodiscard]] const PluginInfo& plugin() const { return m_plugin; }
    [[nodiscard]] bool running() const { return m_proc.alive(); }
    [[nodiscard]] std::vector<std::string> saveOps() const { return m_saveOps; }

private:
    bool ensureStarted(std::string* error);
    PluginInfo m_plugin;
    SandboxedProcess m_proc;
    std::mutex m_mutex;
    std::string m_scratch;
    int m_nextId = 1;
    std::vector<std::string> m_saveOps;
};

/// Where a helper program lives: $PULSAR_FILES_LIBEXEC, next to the running binary, then the install location.
std::string findHelperProgram(const std::string& pluginId, const std::string& tool);

}  // namespace finder
