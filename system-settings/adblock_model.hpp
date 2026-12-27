// Ad Blocker: the shapes the hblock backend (`pulsaros-hblock overview|config|check|preview|action`) answers with, the
// configuration the panel edits before it is applied, and the wording of every error code. No UI, no I/O.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace adb {

struct ListStatus {
    bool known = false;  ///< the helper has a record of the last download
    bool ok = false;
    std::int64_t count = 0;
    std::string error;
    bool stale = false;
    std::int64_t fetched = 0;
};

struct BlockList {
    std::string url;
    std::string name;
    bool enabled = true;
    bool builtin = false;
    ListStatus status;
    bool operator==(const BlockList& o) const { return url == o.url && enabled == o.enabled && name == o.name; }
};

struct Config {
    std::vector<BlockList> lists;
    std::vector<std::string> allow;
    std::vector<std::string> deny;
};
Config parseConfig(const std::string& json);
/// {"lists":[{url,name,enabled}],"allow":[],"deny":[]}: what `action apply --file` reads.
std::string configJson(const Config& cfg);
/// How many edits separate `edited` from `saved` (a list added, removed or switched, an exception added or removed).
int changeCount(const Config& saved, const Config& edited);

struct TopList {
    std::string name;
    std::int64_t count = 0;
};
struct Overview {
    bool valid = false;
    bool installed = false;
    bool enabled = false;
    std::int64_t blocked = 0;
    std::int64_t hostsMtime = 0;
    int listsTotal = 0, listsActive = 0, listsCustom = 0, listsFailed = 0;
    bool hasState = false;
    std::int64_t stateUpdated = 0;
    bool stateStale = false;
    std::int64_t rawTotal = 0;
    std::vector<TopList> topLists;
    std::int64_t nextRun = 0;  ///< 0 = no timer
};
Overview parseOverview(const std::string& json);

struct Action {
    bool ok = false;
    std::string code = "internal";
    std::int64_t total = 0, lists = 0, failed = 0;
    bool updated = false;
    std::string detail;
    std::string rawErrors;  ///< first validation error code when code == "validation"
};
/// The last JSON object of the output (the helper prints progress before it).
Action parseAction(const std::string& output);

struct Preview {
    bool ok = false;
    std::string error;  ///< code
    std::int64_t count = 0;
    std::string url;
};
Preview parsePreview(const std::string& json);

struct Check {
    bool ok = false;
    std::string error;
    std::string domain;
    bool enabled = false, blocked = false, allowed = false, denied = false, cacheAvailable = false;
    struct Hit {
        std::string name;
        bool enabled = false;
    };
    std::vector<Hit> lists;
};
Check parseCheck(const std::string& json);

/// Domain as the backend accepts it ("ads.example.com"): returns the normalised name or "" and sets `code`.
std::string validateDomain(const std::string& value, std::string& code);
/// Cheap local check of a list address before the backend previews it; "" when fine, else an error code.
std::string checkUrlShape(const std::string& value);

/// Text for an error code of the backend (translated); `detail` fills {detail}, `code` fills the HTTP status of http_NNN.
std::string errorText(const std::string& code, const std::string& detail = {});
/// "just now", "5 minutes ago"...
std::string ago(std::int64_t seconds);

}  // namespace adb
