#pragma once
#include "cover.h"
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <zip.h>
#include <optional>
#include <functional>

namespace pt {

// ---- zip
class Zip {
public:
    explicit Zip(const Blob& b);
    ~Zip();
    bool ok() const { return z_ != nullptr; }
    bool has(const std::string& name) const;
    std::vector<uint8_t> read(const std::string& name, size_t maxBytes = 64u << 20, bool allowTruncate = false) const;
    std::vector<std::string> names() const;
private:
    zip_t* z_ = nullptr;
    zip_source_t* src_ = nullptr;
};

// ---- xml (local-name based helpers; namespaces are ignored on purpose)
class XDoc {
public:
    explicit XDoc(const std::vector<uint8_t>& data);
    ~XDoc() { if (d_) xmlFreeDoc(d_); }
    xmlNodePtr root() const { return d_ ? xmlDocGetRootElement(d_) : nullptr; }
    bool ok() const { return root() != nullptr; }
private:
    xmlDocPtr d_ = nullptr;
};
bool isEl(xmlNodePtr n, const char* local);
xmlNodePtr kid(xmlNodePtr n, const char* local);
std::string at(xmlNodePtr n, const char* local);            // attribute by local name
bool hasAt(xmlNodePtr n, const char* local);
std::string textOf(xmlNodePtr n);
double num(const std::string& s, double def = 0);
double lengthPt(const std::string& s, double def = 0);       // "2.5cm", "12pt", "1in"
int parseHex(const std::string& s, int def = -1);

void gridDoc(Doc& d, const std::vector<std::vector<std::string>>& rows, const std::string& badge, int color);

// ---- readers (return true and fill doc when something could be read)
bool readDocx(const Zip& z, Doc& d);
bool readOdt(const Zip& z, Doc& d);
bool readRtf(const Blob& b, Doc& d);
bool readMsDoc(const Blob& b, Doc& d, bool& encrypted);
bool readXlsx(const Zip& z, Doc& d);
bool readOds(const Zip& z, Doc& d);
bool readCsv(const Blob& b, Doc& d, char delim);
Surf renderPptx(const Zip& z, int maxdim);
Surf renderOdp(const Zip& z, int maxdim);
Surf oleSummaryThumbnail(const Blob& b, int maxdim);
bool oleIsEncryptedPackage(const Blob& b);
bool oleHasStream(const Blob& b, const char* name);

// ---- dispatch: handles every office-ish format, throws Fail if nothing worked
Surf officeThumb(const std::string& path, const Blob& b, const std::string& ext, int maxdim, const std::string& display);
bool isOfficeExt(const std::string& ext);
bool isOfficeBlob(const Blob& b, const std::string& ext);

}  // namespace pt
