#include "search.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>

namespace search {

namespace {

// Folding ----------------------------------------------------------------------------------------------------

// Latin-1 supplement (U+00C0..U+00FF) and Latin Extended-A (U+0100..U+017F) mapped to their base letter.
// '\0' = not a letter we fold (multiplication / division signs).
constexpr char kLatin1[] =
    "aaaaaaaceeeeiiii"   // C0..CF
    "dnooooo\0ouuuuyts"  // D0..DF
    "aaaaaaaceeeeiiii"   // E0..EF
    "dnooooo\0ouuuuyty";  // F0..FF
static_assert(sizeof(kLatin1) == 65, "Latin-1 table must have 64 entries");

char foldCodepoint(std::uint32_t cp) {
    if (cp >= 0xC0 && cp <= 0xFF) return kLatin1[cp - 0xC0];
    if (cp >= 0x100 && cp <= 0x17F) {
        // Spelled out per block of 16 so the table stays checkable.
        static const char table[] =
            "aaaaaaccccccccdd"   // 100
            "ddeeeeeeeeeegggg"   // 110
            "gggghhhhiiiiiiii"   // 120
            "iiiijjkkklllllll"   // 130
            "lllnnnnnnnnnoooo"   // 140
            "oooorrrrrrssssss"   // 150
            "sstttttt" "uuuuuuuu"  // 160
            "uuuuwwyyyzzzzzzs";  // 170
        static_assert(sizeof(table) == 129, "Latin Extended-A table must have 128 entries");
        return table[cp - 0x100];
    }
    return 0;
}

struct Folded {
    std::string text;
    std::vector<std::uint32_t> map;  ///< byte offset in the original of each folded byte; map[text.size()] = end
};

Folded foldMap(std::string_view in) {
    Folded out;
    out.text.reserve(in.size());
    out.map.reserve(in.size() + 1);
    std::size_t i = 0;
    while (i < in.size()) {
        const auto c = static_cast<unsigned char>(in[i]);
        std::size_t len = 1;
        std::uint32_t cp = c;
        if (c >= 0xC0 && c < 0xE0 && i + 1 < in.size()) {
            len = 2;
            cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(in[i + 1]) & 0x3Fu);
        } else if (c >= 0xE0 && c < 0xF0 && i + 2 < in.size()) {
            len = 3;
            cp = ((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(in[i + 1]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(in[i + 2]) & 0x3Fu);
        } else if (c >= 0xF0 && i + 3 < in.size()) {
            len = 4;
        }
        if (len == 1) {
            char ch = static_cast<char>(c);
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            out.text.push_back(ch);
            out.map.push_back(static_cast<std::uint32_t>(i));
        } else if (len == 2 || len == 3) {
            if (const char f = foldCodepoint(cp)) {
                out.text.push_back(f);
                out.map.push_back(static_cast<std::uint32_t>(i));
            } else if (cp >= 0x410 && cp <= 0x42F) {  // basic Cyrillic capitals
                std::uint32_t lower = cp + 0x20;
                out.text.push_back(static_cast<char>(0xC0 | (lower >> 6)));
                out.text.push_back(static_cast<char>(0x80 | (lower & 0x3F)));
                out.map.push_back(static_cast<std::uint32_t>(i));
                out.map.push_back(static_cast<std::uint32_t>(i));
            } else if (cp == 0x2019 || cp == 0x2018 || cp == 0x2010 || cp == 0x2011) {  // typographic ' and -
                out.text.push_back(cp >= 0x2018 && cp <= 0x2019 ? '\'' : '-');
                out.map.push_back(static_cast<std::uint32_t>(i));
            } else {
                for (std::size_t k = 0; k < len; ++k) {
                    out.text.push_back(in[i + k]);
                    out.map.push_back(static_cast<std::uint32_t>(i));
                }
            }
        } else {
            for (std::size_t k = 0; k < len; ++k) {
                out.text.push_back(in[i + k]);
                out.map.push_back(static_cast<std::uint32_t>(i));
            }
        }
        i += len;
    }
    out.map.push_back(static_cast<std::uint32_t>(in.size()));
    return out;
}

bool isWordByte(char c) {
    const auto u = static_cast<unsigned char>(c);
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || u >= 0x80;
}

struct WordSpan {
    std::size_t begin, end;  ///< in the folded text
};

std::vector<WordSpan> wordSpans(const std::string& folded) {
    std::vector<WordSpan> out;
    std::size_t i = 0;
    while (i < folded.size()) {
        if (!isWordByte(folded[i])) {
            ++i;
            continue;
        }
        const std::size_t b = i;
        while (i < folded.size() && isWordByte(folded[i])) ++i;
        out.push_back({b, i});
    }
    return out;
}

std::string joinedForm(const std::string& folded) {
    std::string out;
    for (char c : folded)
        if (isWordByte(c)) out.push_back(c);
    return out;
}

// Matching -----------------------------------------------------------------------------------------------------

enum Kind { kNone = 0, kTypo, kSub, kPrefix, kExact };

Kind matchWord(const std::string& q, const std::string& w, bool fuzzy = true) {
    if (w == q) return kExact;
    if (w.size() >= q.size() && w.compare(0, q.size(), q) == 0) return kPrefix;
    if (!fuzzy) return kNone;
    if (q.size() >= 2 && w.find(q) != std::string::npos) return kSub;
    if (q.size() >= 4 && w.size() >= 4) {
        if (withinOneEdit(w, q)) return kTypo;
        // A typo while still typing: compare with the same-length start of the word.
        if (w.size() > q.size() && withinOneEdit(std::string_view(w).substr(0, q.size()), q)) return kTypo;
    }
    return kNone;
}

struct Weights {
    int exact, prefix, sub, typo;
};
constexpr Weights kTitle{100, 80, 55, 45};
constexpr Weights kPath{50, 42, 30, 22};
constexpr Weights kKeywords{62, 48, 32, 26};
constexpr Weights kDescription{30, 24, 14, 10};
// Synonym hits (the query word is only an alias of the word that matched).
constexpr Weights kTitleAlias{54, 42, 0, 0};
constexpr Weights kKeywordsAlias{38, 30, 0, 0};
constexpr Weights kPathAlias{30, 24, 0, 0};
constexpr Weights kDescriptionAlias{16, 12, 0, 0};

int weight(const Weights& w, Kind k) {
    switch (k) {
        case kExact: return w.exact;
        case kPrefix: return w.prefix;
        case kSub: return w.sub;
        case kTypo: return w.typo;
        default: return 0;
    }
}

int bestOf(const std::string& q, const Entry::Field& f, const Weights& w) {
    int best = 0;
    const bool fuzzy = w.sub > 0;
    for (const auto& word : f.words) best = std::max(best, weight(w, matchWord(q, word, fuzzy)));
    if (best < w.exact)
        for (const auto& j : f.joined) {
            Kind k = matchWord(q, j, fuzzy);
            if (k == kTypo) k = kNone;
            best = std::max(best, weight(w, k));
        }
    return best;
}

// Synonym groups: words (folded) that mean the same thing for a person looking for a setting, in Spanish and English.
const std::vector<std::vector<std::string>>& synonymGroups() {
    static const std::vector<std::vector<std::string>> groups = {
        {"monitor", "monitores", "monitors", "pantalla", "pantallas", "display", "displays", "screen", "screens"},
        {"red", "redes", "network", "networks", "wifi", "internet", "conexion", "conexiones", "connection"},
        {"fondo", "fondos", "wallpaper", "wallpapers", "background", "backgrounds"},
        {"sonido", "sonidos", "audio", "sound", "sounds", "volumen", "volume", "altavoz", "altavoces", "speaker", "speakers"},
        {"contrasena", "contrasenas", "password", "passwords", "clave", "claves", "passcode"},
        {"huella", "huellas", "fingerprint", "fingerprints", "biometria", "biometrico", "biometrics", "biometric"},
        {"bloqueo", "bloquear", "bloqueada", "lock", "locked", "locking"},
        {"oscuro", "oscura", "oscuridad", "dark", "negro"},
        {"claro", "clara", "light", "luminoso"},
        {"tema", "temas", "theme", "themes", "estilo", "style", "apariencia", "appearance"},
        {"brillo", "brightness", "luminosidad"},
        {"nocturno", "nocturna", "noche", "night"},
        {"puntero", "cursor", "pointer"},
        {"raton", "mouse", "ratones"},
        {"trackpad", "touchpad", "panel tactil"},
        {"tamano", "size", "tamanos"},
        {"teclado", "keyboard", "teclas"},
        {"atajo", "atajos", "shortcut", "shortcuts", "accesos"},
        {"impresora", "impresoras", "printer", "printers", "imprimir", "impresion", "print"},
        {"idioma", "idiomas", "language", "languages", "lengua"},
        {"hora", "horario", "horaria", "time", "reloj", "clock"},
        {"zona", "zonas", "zone", "zones", "huso"},
        {"fecha", "date", "calendario", "calendar"},
        {"cortafuegos", "firewall", "ufw"},
        {"anuncios", "anuncio", "ads", "adblock", "publicidad", "advertising", "adblocker", "bloqueador"},
        {"optimizador", "optimizer", "rendimiento", "performance", "optimizar", "optimize"},
        {"bateria", "battery", "energia", "energy"},
        {"notificacion", "notificaciones", "notification", "notifications", "avisos", "aviso"},
        {"privacidad", "privacy", "seguridad", "security"},
        {"actualizacion", "actualizaciones", "update", "updates", "actualizar", "upgrade"},
        {"almacenamiento", "storage", "disco", "disk", "espacio"},
        {"usuario", "usuarios", "user", "users", "cuenta", "cuentas", "account", "accounts"},
        {"arranque", "inicio", "startup", "autostart", "autoarranque"},
        {"accesibilidad", "accessibility", "a11y"},
        {"camara", "camera", "webcam"},
        {"microfono", "microphone", "mic"},
        {"lupa", "zoom", "magnifier", "ampliar", "ampliacion", "magnification"},
        {"contraste", "contrast"},
        {"reiniciar", "restart", "reboot"},
        {"apagar", "shutdown", "poweroff"},
        {"suspender", "suspend", "sleep", "reposo", "suspension"},
        {"idle", "inactividad", "inactivo"},
        {"fuente", "fuentes", "font", "fonts", "tipografia", "letra"},
        {"icono", "iconos", "icon", "icons"},
        {"escritorio", "desktop"},
        {"ventana", "ventanas", "window", "windows"},
        {"area", "espacios", "workspace", "workspaces"},
        {"vpn", "tunel", "tunnel", "wireguard", "openvpn"},
        {"dispositivo", "dispositivos", "device", "devices"},
        {"auriculares", "headphones", "cascos", "headset"},
        {"controlador", "controladores", "driver", "drivers"},
        {"pulsacion", "click", "clic", "tocar", "tap"},
        {"desplazamiento", "scroll", "scrolling", "desplazar"},
        {"proxy", "intermediario"},
        {"dns", "nameserver", "resolver"},
        {"borrar", "eliminar", "delete", "remove", "vaciar", "empty"},
        {"papelera", "trash", "bin"},
        {"ubicacion", "location", "gps"},
        {"velocidad", "speed", "rapidez"},
        {"idiomas", "locale", "region", "regional", "formatos", "formats"},
        {"color", "colores", "colour", "colors", "acento", "accent"},
        {"transparencia", "transparency", "cristal", "glass", "liquid"},
        {"descanso", "pausa", "break", "breaks"},
        {"nombre", "name"},
        {"avion", "airplane", "aeroplane", "vuelo", "flight"},
        {"modo", "mode"},
        {"equipo", "ordenador", "computadora", "computer", "pc", "maquina", "host", "hostname"},
        {"tintado", "tintados", "tintada", "tintadas", "tinted", "tint", "tinte", "colorear"},
        {"foto", "avatar", "imagen", "picture", "image"},
        {"retardo", "delay", "demora"},
        {"inicio de sesion", "login", "sesion", "session"},
        {"compartir", "share", "sharing"},
        {"encender", "activar", "enable", "habilitar", "turn on"},
    };
    return groups;
}

std::vector<std::string> aliasesOf(const std::string& q) {
    std::vector<std::string> out;
    if (q.size() < 3) return out;
    for (const auto& g : synonymGroups()) {
        bool hit = false;
        for (const auto& m : g) {
            if (m == q || (q.size() >= 4 && m.size() > q.size() && m.compare(0, q.size(), q) == 0) ||
                (q.size() >= 5 && withinOneEdit(m, q))) {
                hit = true;
                break;
            }
        }
        if (!hit) continue;
        for (const auto& m : g) {
            if (m.find(' ') != std::string::npos) continue;
            if (m != q) out.push_back(m);
        }
    }
    return out;
}

// Words that carry no meaning in a query ("tamaño del cursor", "change the theme") are ignored when others remain.
std::vector<std::string> queryWords(std::string_view query) {
    static const std::set<std::string> stop = {"de", "del", "la", "el", "los", "las", "un", "una", "y", "e", "en", "al",
                                               "para", "por", "con", "the", "of", "to", "a", "an", "and", "in", "on", "for", "my", "mi"};
    std::vector<std::string> all = words(query), kept;
    for (auto& w : all)
        if (!stop.count(w)) kept.push_back(w);
    return kept.empty() ? all : kept;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    return s;
}

void addPhrase(Entry::Field& f, std::string_view text) {
    if (text.empty()) return;
    std::string folded = fold(text);
    if (folded.empty()) return;
    if (std::find(f.phrases.begin(), f.phrases.end(), folded) != f.phrases.end()) return;
    for (const auto& w : words(folded))
        if (std::find(f.words.begin(), f.words.end(), w) == f.words.end()) f.words.push_back(w);
    std::string j = joinedForm(folded);
    if (j.size() > 2 && std::find(f.joined.begin(), f.joined.end(), j) == f.joined.end()) f.joined.push_back(j);
    f.phrases.push_back(std::move(folded));
}

void addKeywords(Entry::Field& f, std::string_view text) {
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t comma = text.find(',', start);
        if (comma == std::string_view::npos) comma = text.size();
        addPhrase(f, trim(std::string(text.substr(start, comma - start))));
        start = comma + 1;
    }
}

std::vector<Span> spansFor(const std::string& display, const std::vector<std::string>& tokens) {
    std::vector<Span> out;
    if (display.empty()) return out;
    const Folded f = foldMap(display);
    for (const auto& ws : wordSpans(f.text)) {
        const std::string w = f.text.substr(ws.begin, ws.end - ws.begin);
        for (const auto& q : tokens) {
            std::size_t b = std::string::npos, len = 0;
            if (w.compare(0, q.size(), q) == 0 && w.size() >= q.size()) {
                b = 0;
                len = q.size();
            } else if (q.size() >= 2 && w.find(q) != std::string::npos) {
                b = w.find(q);
                len = q.size();
            } else if (q.size() >= 4 && w.size() >= 4 &&
                       (withinOneEdit(w, q) || (w.size() > q.size() && withinOneEdit(std::string_view(w).substr(0, q.size()), q)))) {
                b = 0;
                len = w.size();
            }
            if (b == std::string::npos) continue;
            out.push_back({f.map[ws.begin + b], f.map[ws.begin + b + len]});
        }
    }
    std::sort(out.begin(), out.end(), [](const Span& a, const Span& b) { return a.begin < b.begin; });
    std::vector<Span> merged;
    for (const auto& s : out) {
        if (!merged.empty() && s.begin <= merged.back().end)
            merged.back().end = std::max(merged.back().end, s.end);
        else
            merged.push_back(s);
    }
    return merged;
}

}  // namespace

// Text helpers ----------------------------------------------------------------------------------------------------

std::string fold(std::string_view text) { return foldMap(text).text; }

std::vector<std::string> words(std::string_view text) {
    const std::string f = fold(text);
    std::vector<std::string> out;
    for (const auto& ws : wordSpans(f)) out.push_back(f.substr(ws.begin, ws.end - ws.begin));
    return out;
}

bool withinOneEdit(std::string_view a, std::string_view b) {
    if (a == b) return true;
    const std::size_t na = a.size(), nb = b.size();
    if (na > nb + 1 || nb > na + 1) return false;
    std::size_t i = 0;
    while (i < na && i < nb && a[i] == b[i]) ++i;
    if (na == nb) {
        if (a.substr(i + 1) == b.substr(i + 1)) return true;  // substitution
        return i + 1 < na && a[i] == b[i + 1] && a[i + 1] == b[i] && a.substr(i + 2) == b.substr(i + 2);  // swap
    }
    if (na > nb) return a.substr(i + 1) == b.substr(i);  // deletion from a
    return b.substr(i + 1) == a.substr(i);                // insertion into a
}

std::vector<Span> highlight(std::string_view text, std::string_view query) {
    return spansFor(std::string(text), queryWords(query));
}

std::string slug(std::string_view text) {
    std::string out;
    for (const auto& w : words(text)) {
        if (!out.empty()) out.push_back('-');
        out += w;
    }
    return out;
}

// Registry ---------------------------------------------------------------------------------------------------------

namespace {
std::vector<Row>& registry() {
    static std::vector<Row> rows;
    return rows;
}
}  // namespace

Registrar::Registrar(std::initializer_list<Row> rows) { registry().insert(registry().end(), rows.begin(), rows.end()); }
const std::vector<Row>& declared() { return registry(); }

// Index --------------------------------------------------------------------------------------------------------------

Index Index::build(const std::vector<Row>& rows, const PanelTitle& panelTitle, const Translate& tr) {
    auto translate = [&](const char* s) { return (!s || !*s) ? std::string() : (tr ? tr(s) : std::string(s)); };
    Index idx;
    std::set<std::string> used;
    for (const auto& r : rows) {
        Entry e;
        e.panel = r.panel;
        e.isPanel = r.title == nullptr;
        const std::string panelEn = panelTitle ? panelTitle(e.panel) : std::string();
        e.titleEn = r.title ? r.title : panelEn;
        if (e.titleEn.empty()) e.titleEn = e.panel;
        e.title = tr ? tr(e.titleEn) : e.titleEn;
        e.sectionEn = r.section ? r.section : "";
        e.section = translate(r.section);
        e.descriptionEn = r.description ? r.description : "";
        e.description = translate(r.description);
        e.keywordsEn = r.keywords ? r.keywords : "";
        e.keywords = translate(r.keywords);
        e.panelTitle = tr && !panelEn.empty() ? tr(panelEn) : panelEn;
        e.anchor = r.anchor ? r.anchor : (r.title ? r.title : (r.section ? r.section : ""));
        if (e.isPanel) e.anchor.clear();

        // Id: panel, then title; disambiguated by section, then by a number.
        std::string base = e.isPanel ? e.panel : e.panel + "/" + slug(e.titleEn);
        std::string id = base;
        if (used.count(id) && !e.isPanel) id = e.panel + "/" + slug(e.sectionEn) + "-" + slug(e.titleEn);
        for (int n = 2; used.count(id); ++n) id = base + "-" + std::to_string(n);
        used.insert(id);
        e.id = id;

        addPhrase(e.fTitle, e.titleEn);
        addPhrase(e.fTitle, e.title);
        addPhrase(e.fPath, panelEn);
        addPhrase(e.fPath, e.panelTitle);
        addPhrase(e.fPath, e.sectionEn);
        addPhrase(e.fPath, e.section);
        addKeywords(e.fKeywords, e.keywordsEn);
        addKeywords(e.fKeywords, e.keywords);
        addPhrase(e.fDescription, e.descriptionEn);
        addPhrase(e.fDescription, e.description);
        idx.m_entries.push_back(std::move(e));
    }
    return idx;
}

const Entry* Index::find(const std::string& id) const {
    for (const auto& e : m_entries)
        if (e.id == id) return &e;
    return nullptr;
}

const Entry* Index::find(const std::string& panel, const std::string& rowId) const {
    if (const Entry* e = find(rowId)) return e->panel == panel ? e : nullptr;
    for (const auto& e : m_entries)
        if (e.panel == panel && (e.id == panel + "/" + rowId || slug(e.titleEn) == rowId)) return &e;
    return nullptr;
}

std::vector<Hit> Index::rank(std::string_view query) const {
    std::vector<std::string> tokens = queryWords(query);
    std::vector<Hit> hits;
    if (tokens.empty()) return hits;
    const std::string phrase = [&] {
        std::string p;
        for (const auto& t : tokens) p += (p.empty() ? "" : " ") + t;
        return p;
    }();
    std::vector<std::vector<std::string>> aliases;
    aliases.reserve(tokens.size());
    for (const auto& t : tokens) aliases.push_back(aliasesOf(t));

    struct Scored {
        const Entry* entry;
        int score;
    };
    std::vector<Scored> scored;
    for (const auto& e : m_entries) {
        int total = 0;
        bool ok = true;
        bool allInTitle = true, anyTitle = false;
        for (std::size_t i = 0; i < tokens.size() && ok; ++i) {
            const std::string& q = tokens[i];
            const int title = bestOf(q, e.fTitle, kTitle);
            int best = title;
            best = std::max(best, bestOf(q, e.fPath, kPath));
            best = std::max(best, bestOf(q, e.fKeywords, kKeywords));
            best = std::max(best, bestOf(q, e.fDescription, kDescription));
            for (const auto& a : aliases[i]) {
                best = std::max(best, bestOf(a, e.fTitle, kTitleAlias));
                best = std::max(best, bestOf(a, e.fKeywords, kKeywordsAlias));
                best = std::max(best, bestOf(a, e.fPath, kPathAlias));
                best = std::max(best, bestOf(a, e.fDescription, kDescriptionAlias));
            }
            int titleAny = title;
            for (const auto& a : aliases[i]) titleAny = std::max(titleAny, bestOf(a, e.fTitle, kTitleAlias));
            if (best <= 0) ok = false;
            if (title < kTitle.sub) allInTitle = false;
            if (titleAny > 0) anyTitle = true;
            total += best;
        }
        if (!ok) continue;
        for (const auto& t : e.fTitle.phrases) {
            if (t == phrase) {
                total += 120;
                break;
            }
        }
        for (const auto& t : e.fTitle.phrases) {
            if (t.compare(0, phrase.size(), phrase) == 0) {
                total += 50;
                break;
            }
        }
        for (const auto& t : e.fTitle.phrases) {
            if (t.find(phrase) != std::string::npos) {
                total += 30;
                break;
            }
        }
        if (allInTitle) total += 25;
        if (e.isPanel && allInTitle) total += 25;
        if (e.isPanel && anyTitle) total += 30;  // the whole panel beats one of its rows when the name matches
        scored.push_back({&e, total});
    }
    std::stable_sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.entry->title.size() < b.entry->title.size();
    });
    hits.reserve(scored.size());
    for (const auto& sc : scored) {
        Hit h;
        h.entry = sc.entry;
        h.score = sc.score;
        hits.push_back(std::move(h));
    }
    return hits;
}

std::vector<Group> Index::search(std::string_view query, const Limits& limits) const {
    std::vector<Hit> hits = rank(query);
    const std::vector<std::string> tokens = queryWords(query);
    std::vector<Group> groups;
    std::map<std::string, std::size_t> at;
    std::size_t total = 0;
    for (auto& h : hits) {
        if (total >= limits.total) break;
        auto it = at.find(h.entry->panel);
        if (it == at.end()) {
            it = at.emplace(h.entry->panel, groups.size()).first;
            groups.push_back({h.entry->panel, h.score, {}});
        }
        Group& g = groups[it->second];
        if (g.hits.size() >= limits.perPanel) continue;
        h.titleSpans = spansFor(h.entry->title, tokens);
        h.descriptionSpans = spansFor(h.entry->description, tokens);
        h.pathSpans = spansFor(h.entry->panelTitle + (h.entry->section.empty() ? "" : " › " + h.entry->section), tokens);
        g.hits.push_back(std::move(h));
        ++total;
    }
    for (auto& g : groups)  // the panel itself first, then by score (already sorted)
        std::stable_sort(g.hits.begin(), g.hits.end(), [](const Hit& a, const Hit& b) { return a.entry->isPanel && !b.entry->isPanel; });
    return groups;
}

}  // namespace search
