// Minimal gettext (.mo) reader: lookups by msgid, msgctxt, and plural forms.
#include "uikit/i18n.hpp"

#include <algorithm>
#include <string>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <vector>

namespace uikit::i18n {

namespace {

// --- Plural-Forms expression ("n != 1", "(n%10==1 && n%100!=11) ? 0 : ...") --------------------------------
class PluralExpr {
public:
    explicit PluralExpr(std::string expr = "n != 1") : m_s(std::move(expr)) {}
    long eval(unsigned long n) {
        m_n = static_cast<long>(n);
        m_i = 0;
        const long v = ternary();
        return v < 0 ? 0 : v;
    }

private:
    void ws() {
        while (m_i < m_s.size() && (m_s[m_i] == ' ' || m_s[m_i] == '\t')) ++m_i;
    }
    bool eat(const char* tok) {
        ws();
        const size_t len = std::strlen(tok);
        if (m_s.compare(m_i, len, tok) == 0) {
            m_i += len;
            return true;
        }
        return false;
    }
    long ternary() {
        const long c = orExpr();
        if (eat("?")) {
            const long a = ternary();
            eat(":");
            const long b = ternary();
            return c ? a : b;
        }
        return c;
    }
    long orExpr() {
        long v = andExpr();
        while (eat("||")) v = (andExpr() || v) ? 1 : 0;
        return v;
    }
    long andExpr() {
        long v = eqExpr();
        while (eat("&&")) v = (eqExpr() && v) ? 1 : 0;
        return v;
    }
    long eqExpr() {
        long v = relExpr();
        for (;;) {
            if (eat("==")) v = v == relExpr();
            else if (eat("!=")) v = v != relExpr();
            else return v;
        }
    }
    long relExpr() {
        long v = addExpr();
        for (;;) {
            if (eat("<=")) v = v <= addExpr();
            else if (eat(">=")) v = v >= addExpr();
            else if (eat("<")) v = v < addExpr();
            else if (eat(">")) v = v > addExpr();
            else return v;
        }
    }
    long addExpr() {
        long v = mulExpr();
        for (;;) {
            if (eat("+")) v += mulExpr();
            else if (eat("-")) v -= mulExpr();
            else return v;
        }
    }
    long mulExpr() {
        long v = unary();
        for (;;) {
            if (eat("*")) v *= unary();
            else if (eat("%")) {
                const long d = unary();
                v = d ? v % d : 0;
            } else if (eat("/")) {
                const long d = unary();
                v = d ? v / d : 0;
            } else return v;
        }
    }
    long unary() {
        if (eat("!")) return !unary();
        ws();
        if (eat("(")) {
            const long v = ternary();
            eat(")");
            return v;
        }
        if (m_i < m_s.size() && m_s[m_i] == 'n') {
            ++m_i;
            return m_n;
        }
        long v = 0;
        while (m_i < m_s.size() && m_s[m_i] >= '0' && m_s[m_i] <= '9') v = v * 10 + (m_s[m_i++] - '0');
        return v;
    }

    std::string m_s;
    size_t m_i = 0;
    long m_n = 0;
};

// --- One loaded .mo file -----------------------------------------------------------------------------------------
class Catalogue {
public:
    bool load(const std::string& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        m_data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        if (m_data.size() < 28) return false;
        const std::uint32_t magic = raw(0);
        if (magic == 0x950412deu) m_swap = false;
        else if (magic == 0xde120495u) m_swap = true;
        else return false;
        m_count = u32(8);
        m_orig = u32(12);
        m_trans = u32(16);
        if (static_cast<std::uint64_t>(m_orig) + 8ull * m_count > m_data.size() ||
            static_cast<std::uint64_t>(m_trans) + 8ull * m_count > m_data.size())
            return false;
        // Header entry (msgid "") carries the plural rule.
        const std::string header(find(""));
        const size_t at = header.find("Plural-Forms:");
        if (at != std::string::npos) {
            const size_t p = header.find("plural=", at);
            if (p != std::string::npos) {
                size_t end = header.find('\n', p);
                std::string expr = header.substr(p + 7, end == std::string::npos ? end : end - p - 7);
                while (!expr.empty() && (expr.back() == ';' || expr.back() == ' ' || expr.back() == '\r')) expr.pop_back();
                m_plural = PluralExpr(expr);
            }
        }
        for (std::uint32_t i = 0; i < m_count; ++i) {
            const std::uint32_t len = u32(m_orig + 8 * i), off = u32(m_orig + 8 * i + 4);
            if (static_cast<std::uint64_t>(off) + len > m_data.size()) continue;
            const std::string_view id(m_data.data() + off, len);
            const bool isPrefix = id.starts_with("prefix\x04"), isSuffix = id.starts_with("suffix\x04");
            if (!isPrefix && !isSuffix) continue;
            const std::string_view to = entry(i, 0);
            if (to.empty()) continue;
            Rule r{std::string(id.substr(7)), std::string(to)};
            (isPrefix ? m_prefixes : m_suffixes).push_back(std::move(r));
        }
        auto longestFirst = [](const Rule& a, const Rule& b) { return a.from.size() > b.from.size(); };
        std::sort(m_prefixes.begin(), m_prefixes.end(), longestFirst);
        std::sort(m_suffixes.begin(), m_suffixes.end(), longestFirst);
        return true;
    }

    /// The translation of `msgid` (for plurals: msgid is "singular\0plural"; `form` picks the translation).
    std::string_view find(std::string_view msgid, long form = 0) {
        size_t lo = 0, hi = m_count;
        while (lo < hi) {
            const size_t mid = (lo + hi) / 2;
            const std::uint32_t len = u32(m_orig + 8 * mid), off = u32(m_orig + 8 * mid + 4);
            if (static_cast<std::uint64_t>(off) + len > m_data.size()) return {};
            const int c = compare(std::string_view(m_data.data() + off, len), msgid);
            if (c == 0) return entry(mid, form);
            if (c < 0) lo = mid + 1;
            else hi = mid;
        }
        return {};
    }

    long pluralForm(unsigned long n) { return m_plural.eval(n); }

    struct Rule {
        std::string from, to;
    };
    /// Entries with msgctxt "prefix"/"suffix": translate the start/end of text built at run time
    /// ("Connected to “" + name). Applied when the whole text has no translation.
    const std::vector<Rule>& prefixes() const { return m_prefixes; }
    const std::vector<Rule>& suffixes() const { return m_suffixes; }

private:
    static int compare(std::string_view a, std::string_view b) {
        const int c = a.compare(b);
        return c;
    }
    std::string_view entry(size_t index, long form) const {
        const std::uint32_t len = u32(m_trans + 8 * index), off = u32(m_trans + 8 * index + 4);
        if (static_cast<std::uint64_t>(off) + len > m_data.size()) return {};
        std::string_view all(m_data.data() + off, len);
        for (long i = 0; i < form; ++i) {
            const size_t z = all.find('\0');
            if (z == std::string_view::npos) return all.substr(0, all.find('\0'));
            all.remove_prefix(z + 1);
        }
        return all.substr(0, all.find('\0'));
    }
    std::uint32_t raw(size_t off) const {
        std::uint32_t v;
        std::memcpy(&v, m_data.data() + off, 4);
        return v;
    }
    std::uint32_t u32(size_t off) const {
        if (off + 4 > m_data.size()) return 0;
        std::uint32_t v = raw(off);
        if (m_swap) v = __builtin_bswap32(v);
        return v;
    }

    std::vector<char> m_data;
    bool m_swap = false;
    std::uint32_t m_count = 0, m_orig = 0, m_trans = 0;
    PluralExpr m_plural;
    std::vector<Rule> m_prefixes, m_suffixes;
};

// --- Language detection and catalogue search ---------------------------------------------------------------------
std::vector<std::string> candidates() {
    std::vector<std::string> out;
    auto addEntry = [&](std::string_view entry) {
        const size_t end = entry.find_first_of(".@");
        std::string tag(entry.substr(0, end));
        if (tag.empty() || tag == "C" || tag == "POSIX") return;
        std::replace(tag.begin(), tag.end(), '-', '_');
        if (std::find(out.begin(), out.end(), tag) == out.end()) out.push_back(tag);
        const size_t us = tag.find('_');
        if (us != std::string::npos) {
            const std::string base = tag.substr(0, us);
            if (std::find(out.begin(), out.end(), base) == out.end()) out.push_back(base);
        }
    };
    auto addList = [&](const char* value) {
        if (!value || !*value) return false;
        const std::string_view list(value);
        size_t start = 0;
        while (start <= list.size()) {
            const size_t stop = list.find(':', start);
            addEntry(list.substr(start, stop == std::string_view::npos ? std::string_view::npos : stop - start));
            if (stop == std::string_view::npos) break;
            start = stop + 1;
        }
        return true;
    };
    if (addList(std::getenv("UIKIT_LANGUAGE"))) return out;
    addList(std::getenv("LANGUAGE"));
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* v = std::getenv(name);
        if (v && *v) {
            addList(v);
            break;
        }
    }
    return out;
}

std::vector<std::string> localeDirs() {
    std::vector<std::string> dirs;
    if (const char* d = std::getenv("UIKIT_LOCALEDIR"); d && *d) dirs.emplace_back(d);
    dirs.emplace_back("/usr/share/locale");
    if (const char* xdg = std::getenv("XDG_DATA_DIRS"); xdg && *xdg) {
        const std::string_view list(xdg);
        size_t start = 0;
        while (start <= list.size()) {
            const size_t stop = list.find(':', start);
            const std::string_view d = list.substr(start, stop == std::string_view::npos ? std::string_view::npos : stop - start);
            if (!d.empty()) dirs.push_back(std::string(d) + "/locale");
            if (stop == std::string_view::npos) break;
            start = stop + 1;
        }
    }
    return dirs;
}

struct State {
    std::mutex mutex;
    std::vector<std::string> langs;
    std::string langString;
    std::vector<std::string> domains{"pulsar-uikit"};
    std::vector<Catalogue> catalogues;  // one per domain that was found, in domain order
    bool loaded = false;

    void loadAll() {
        catalogues.clear();
        for (const std::string& domain : domains) {
            for (const std::string& lang : langs) {
                bool found = false;
                for (const std::string& dir : localeDirs()) {
                    Catalogue c;
                    if (c.load(dir + "/" + lang + "/LC_MESSAGES/" + domain + ".mo")) {
                        catalogues.push_back(std::move(c));
                        found = true;
                        break;
                    }
                }
                if (found) break;
            }
        }
        loaded = true;
    }
    void ensure() {
        if (loaded) return;
        langs = candidates();
        for (const std::string& l : langs) langString += (langString.empty() ? "" : ":") + l;
        loadAll();
    }
};

State& state() {
    static State s;
    return s;
}

}  // namespace

void addDomain(const std::string& domain) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (std::find(s.domains.begin(), s.domains.end(), domain) != s.domains.end()) return;
    s.domains.push_back(domain);
    s.loaded = false;
}

static void dumpMissing(std::string_view key) {
    // UIKIT_I18N_DUMP=<file>: every string asked for is appended once (find what still needs translating).
    static const char* path = std::getenv("UIKIT_I18N_DUMP");
    static std::vector<std::string> seen;
    if (!path || !*path || key.empty()) return;
    const std::string k(key);
    if (std::find(seen.begin(), seen.end(), k) != seen.end()) return;
    seen.push_back(k);
    std::ofstream(path, std::ios::app) << k << '\n';
}

static std::string lookupLocked(State& s, std::string_view key, const std::string& fallback, unsigned long n, bool plural,
                                int depth) {
    for (Catalogue& c : s.catalogues) {
        const long form = plural ? c.pluralForm(n) : 0;
        const std::string_view found = c.find(key, form);
        if (!found.empty()) return std::string(found);
    }
    if (!plural && depth < 4) {
        for (Catalogue& c : s.catalogues) {
            for (const auto& r : c.prefixes())
                if (key.size() > r.from.size() && key.starts_with(r.from))
                    return r.to + lookupLocked(s, key.substr(r.from.size()), std::string(key.substr(r.from.size())), 0, false, depth + 1);
            for (const auto& r : c.suffixes())
                if (key.size() > r.from.size() && key.ends_with(r.from))
                    return lookupLocked(s, key.substr(0, key.size() - r.from.size()), std::string(key.substr(0, key.size() - r.from.size())), 0, false, depth + 1) + r.to;
        }
    }
    return fallback;
}

static std::string lookup(std::string_view key, const std::string& fallback, long*, unsigned long n, bool plural) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.ensure();
    dumpMissing(key);
    return lookupLocked(s, key, fallback, n, plural, 0);
}

std::string tr(std::string_view text) {
    if (text.empty()) return {};
    return lookup(text, std::string(text), nullptr, 0, false);
}

std::string trc(std::string_view context, std::string_view text) {
    std::string key(context);
    key += '\x04';
    key += text;
    return lookup(key, std::string(text), nullptr, 0, false);
}

std::string ntr(std::string_view singular, std::string_view plural, unsigned long n) {
    std::string key(singular);
    key += '\0';
    key += plural;
    return lookup(key, std::string(n == 1 ? singular : plural), nullptr, n, true);
}

std::string message(std::string_view key, std::initializer_list<std::pair<std::string_view, std::string>> values) {
    std::string result = tr(key);
    for (const auto& [name, value] : values) {
        const std::string placeholder = "{" + std::string(name) + "}";
        size_t at = 0;
        while ((at = result.find(placeholder, at)) != std::string::npos) {
            result.replace(at, placeholder.size(), value);
            at += value.size();
        }
    }
    return result;
}

const std::string& language() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.ensure();
    return s.langString;
}

}  // namespace uikit::i18n
