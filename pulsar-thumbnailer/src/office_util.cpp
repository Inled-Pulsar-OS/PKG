#include "office.h"
#include <cstdlib>
#include <cstring>

namespace pt {

Zip::Zip(const Blob& b) {
    zip_error_t e; zip_error_init(&e);
    src_ = zip_source_buffer_create(b.p, b.n, 0, &e);
    if (!src_) { zip_error_fini(&e); return; }
    z_ = zip_open_from_source(src_, ZIP_RDONLY, &e);
    if (!z_) { zip_source_free(src_); src_ = nullptr; }
    zip_error_fini(&e);
}
Zip::~Zip() { if (z_) zip_discard(z_); }
bool Zip::has(const std::string& n) const { return z_ && zip_name_locate(z_, n.c_str(), ZIP_FL_ENC_GUESS) >= 0; }
std::vector<std::string> Zip::names() const {
    std::vector<std::string> v;
    if (!z_) return v;
    zip_int64_t n = zip_get_num_entries(z_, 0);
    for (zip_int64_t i = 0; i < n && i < 100000; ++i) { const char* s = zip_get_name(z_, i, 0); if (s) v.push_back(s); }
    return v;
}
std::vector<uint8_t> Zip::read(const std::string& name, size_t maxBytes, bool trunc) const {
    if (!z_) throw Fail("no zip");
    zip_file_t* f = zip_fopen(z_, name.c_str(), ZIP_FL_ENC_GUESS);
    if (!f) throw Fail("missing " + name);
    std::vector<uint8_t> out;
    uint8_t buf[65536];
    for (;;) {
        zip_int64_t r = zip_fread(f, buf, sizeof buf);
        if (r <= 0) break;
        out.insert(out.end(), buf, buf + r);
        if (out.size() > maxBytes) {
            if (!trunc) { zip_fclose(f); throw Fail("entry too large"); }
            break;
        }
        if (expired()) break;
    }
    zip_fclose(f);
    return out;
}

XDoc::XDoc(const std::vector<uint8_t>& d) {
    if (d.empty()) return;
    d_ = xmlReadMemory((const char*)d.data(), (int)std::min<size_t>(d.size(), 0x7fffffff), "x.xml", nullptr,
                       XML_PARSE_RECOVER | XML_PARSE_NONET | XML_PARSE_NOWARNING | XML_PARSE_NOERROR);
}
bool isEl(xmlNodePtr n, const char* l) { return n && n->type == XML_ELEMENT_NODE && !strcmp((const char*)n->name, l); }
xmlNodePtr kid(xmlNodePtr n, const char* l) {
    if (!n) return nullptr;
    for (xmlNodePtr c = n->children; c; c = c->next) if (isEl(c, l)) return c;
    return nullptr;
}
std::string at(xmlNodePtr n, const char* l) {
    if (!n) return "";
    for (xmlAttrPtr a = n->properties; a; a = a->next)
        if (!strcmp((const char*)a->name, l)) {
            xmlChar* v = xmlNodeGetContent((xmlNodePtr)a);
            std::string s = v ? (const char*)v : "";
            xmlFree(v);
            return s;
        }
    return "";
}
bool hasAt(xmlNodePtr n, const char* l) {
    if (!n) return false;
    for (xmlAttrPtr a = n->properties; a; a = a->next) if (!strcmp((const char*)a->name, l)) return true;
    return false;
}
std::string textOf(xmlNodePtr n) {
    xmlChar* v = xmlNodeGetContent(n);
    std::string s = v ? (const char*)v : "";
    xmlFree(v);
    return s;
}
double num(const std::string& s, double d) {
    if (s.empty()) return d;
    char* e; double v = strtod(s.c_str(), &e);
    return e == s.c_str() ? d : v;
}
double lengthPt(const std::string& s, double d) {
    if (s.empty()) return d;
    char* e; double v = strtod(s.c_str(), &e);
    if (e == s.c_str()) return d;
    std::string u = e;
    if (u == "cm") return v * 28.3465;
    if (u == "mm") return v * 2.83465;
    if (u == "in") return v * 72;
    if (u == "pc") return v * 12;
    if (u == "px") return v * 0.75;
    return v;   // pt or unitless
}
int parseHex(const std::string& s, int d) {
    std::string h = s;
    if (!h.empty() && h[0] == '#') h.erase(0, 1);
    if (h.size() != 6) return d;
    char* e; long v = strtol(h.c_str(), &e, 16);
    return *e ? d : (int)v;
}

}  // namespace pt
