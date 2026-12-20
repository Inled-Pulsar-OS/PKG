// Legacy Word (.doc, OLE2 compound file): minimal CFB reader + piece-table text extraction + direct character formatting.
#include "office.h"
#include <algorithm>
#include <cstring>
#include <map>

namespace pt {
namespace {

struct Ole {
    const uint8_t* p = nullptr; size_t n = 0;
    uint32_t ssz = 512, mssz = 64, cutoff = 4096;
    std::vector<uint32_t> fat, minifat;
    struct Ent { std::u16string name; uint8_t type; uint32_t start; uint64_t size; };
    std::vector<Ent> ents;
    std::vector<uint8_t> mini;

    static uint32_t r32(const uint8_t* q) { return q[0] | (q[1] << 8) | (q[2] << 16) | ((uint32_t)q[3] << 24); }
    static uint16_t r16(const uint8_t* q) { return q[0] | (q[1] << 8); }
    const uint8_t* sector(uint32_t id) const {
        uint64_t off = ((uint64_t)id + 1) * ssz;
        return off + ssz <= n ? p + off : nullptr;
    }
    std::vector<uint8_t> chain(uint32_t start, uint64_t size, size_t cap) const {
        std::vector<uint8_t> out;
        uint32_t s = start;
        size_t guard = 0;
        while (s < 0xFFFFFFF0u && guard++ < fat.size() + 4 && out.size() < cap) {
            const uint8_t* q = sector(s);
            if (!q) break;
            out.insert(out.end(), q, q + ssz);
            if (s >= fat.size()) break;
            s = fat[s];
        }
        if (out.size() > size) out.resize(size);
        return out;
    }
    bool open(const uint8_t* d, size_t len) {
        p = d; n = len;
        static const uint8_t sig[8] = {0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
        if (n < 512 || memcmp(p, sig, 8)) return false;
        unsigned sh = r16(p + 0x1E), msh = r16(p + 0x20);
        if (sh < 7 || sh > 16 || msh > 12) return false;
        ssz = 1u << sh; mssz = 1u << msh; cutoff = r32(p + 0x38);
        uint32_t nfat = r32(p + 0x2C), dirStart = r32(p + 0x30), mfStart = r32(p + 0x3C), nmf = r32(p + 0x40), difat = r32(p + 0x44), ndif = r32(p + 0x48);
        if (nfat > (1u << 20)) return false;
        std::vector<uint32_t> fatSecs;
        for (int i = 0; i < 109 && fatSecs.size() < nfat; ++i) { uint32_t v = r32(p + 0x4C + i * 4); if (v < 0xFFFFFFF0u) fatSecs.push_back(v); }
        uint32_t ds = difat;
        for (uint32_t k = 0; k < ndif && fatSecs.size() < nfat && ds < 0xFFFFFFF0u; ++k) {
            const uint8_t* q = sector(ds); if (!q) break;
            for (uint32_t i = 0; i < ssz / 4 - 1 && fatSecs.size() < nfat; ++i) { uint32_t v = r32(q + i * 4); if (v < 0xFFFFFFF0u) fatSecs.push_back(v); }
            ds = r32(q + ssz - 4);
        }
        for (uint32_t s : fatSecs) {
            const uint8_t* q = sector(s); if (!q) continue;
            for (uint32_t i = 0; i < ssz / 4; ++i) fat.push_back(r32(q + i * 4));
        }
        if (fat.empty()) return false;
        auto dir = chain(dirStart, (uint64_t)1 << 26, 16u << 20);
        for (size_t o = 0; o + 128 <= dir.size(); o += 128) {
            Ent e;
            unsigned nl = r16(&dir[o + 64]);
            if (nl > 64) nl = 64;
            e.name.assign((const char16_t*)&dir[o], nl >= 2 ? nl / 2 - 1 : 0);
            e.type = dir[o + 66];
            e.start = r32(&dir[o + 116]);
            e.size = r32(&dir[o + 120]);
            if (ssz > 512) e.size |= (uint64_t)r32(&dir[o + 124]) << 32;
            ents.push_back(e);
        }
        if (ents.empty()) return false;
        // mini FAT & stream
        if (mfStart < 0xFFFFFFF0u && nmf) {
            auto mf = chain(mfStart, (uint64_t)nmf * ssz, 8u << 20);
            for (size_t i = 0; i + 4 <= mf.size(); i += 4) minifat.push_back(r32(&mf[i]));
        }
        if (ents[0].type == 5) mini = chain(ents[0].start, ents[0].size, 64u << 20);
        return true;
    }
    const Ent* find(const std::string& name) const {
        std::u16string u;
        for (unsigned char c : name) u += (char16_t)c;
        for (auto& e : ents) if (e.type == 2 && e.name == u) return &e;
        return nullptr;
    }
    std::vector<uint8_t> stream(const std::string& name, size_t cap = 48u << 20) const {
        const Ent* e = find(name);
        if (!e || e->size > cap) return {};
        if (e->size < cutoff) {
            std::vector<uint8_t> out;
            uint32_t s = e->start; size_t guard = 0;
            while (s < 0xFFFFFFF0u && guard++ < minifat.size() + 4 && out.size() < e->size) {
                uint64_t off = (uint64_t)s * mssz;
                if (off + mssz > mini.size()) break;
                out.insert(out.end(), mini.begin() + off, mini.begin() + off + mssz);
                if (s >= minifat.size()) break;
                s = minifat[s];
            }
            if (out.size() > e->size) out.resize(e->size);
            return out;
        }
        return chain(e->start, e->size, cap);
    }
};

const uint16_t cp1252hi[32] = {0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D, 0x017D, 0x8F,
                               0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178};

struct CA { bool b = false, i = false, s = false, u = false; double sz = 0; int color = -1; int vert = 0; bool caps = false; bool operator==(const CA& o) const { return b == o.b && i == o.i && s == o.s && u == o.u && sz == o.sz && color == o.color && vert == o.vert && caps == o.caps; } };

const int icoColors[17] = {-1, 0x000000, 0x0000FF, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000, 0xFFFF00, 0xFFFFFF, 0x000080, 0x008080, 0x008000, 0x800080, 0x800000, 0x808000, 0x808080, 0xC0C0C0};

void applySprms(const uint8_t* g, size_t len, CA& a) {
    size_t i = 0;
    while (i + 2 <= len) {
        uint16_t op = Ole::r16(g + i); i += 2;
        int spra = op >> 13; size_t sz;
        switch (spra) { case 0: case 1: sz = 1; break; case 2: case 4: case 5: sz = 2; break; case 3: sz = 4; break; case 7: sz = 3; break; default: sz = i < len ? g[i] + 1 : 0; }
        if (i + sz > len || sz == 0) break;
        const uint8_t* v = g + i;
        switch (op) {
            case 0x0835: a.b = (v[0] & 1); break;
            case 0x0836: a.i = (v[0] & 1); break;
            case 0x0837: a.s = (v[0] & 1); break;
            case 0x083B: a.caps = (v[0] & 1); break;
            case 0x2A3E: a.u = v[0] != 0; break;
            case 0x4A43: a.sz = Ole::r16(v) / 2.0; break;
            case 0x2A42: a.color = v[0] <= 16 ? icoColors[v[0]] : -1; break;
            case 0x6870: if (v[3] != 0xFF) a.color = (v[0] << 16) | (v[1] << 8) | v[2]; break;
            case 0x2A48: a.vert = v[0] == 1 ? 1 : v[0] == 2 ? -1 : 0; break;
        }
        i += sz;
    }
}

}  // namespace

bool oleIsEncryptedPackage(const Blob& b) { Ole o; return o.open(b.p, b.n) && o.find("EncryptedPackage"); }
bool oleHasStream(const Blob& b, const char* name) { Ole o; return o.open(b.p, b.n) && o.find(name); }

// Thumbnail stored in SummaryInformation (PIDSI_THUMBNAIL, CF_DIB only).
Surf oleSummaryThumbnail(const Blob& b, int maxdim) {
    Ole o;
    if (!o.open(b.p, b.n)) throw Fail("not ole");
    auto s = o.stream("\x05SummaryInformation", 8u << 20);
    if (s.size() < 48) throw Fail("no summary");
    uint32_t sec = Ole::r32(&s[44]);
    if (sec + 8 > s.size()) throw Fail("bad summary");
    uint32_t np = Ole::r32(&s[sec + 4]);
    for (uint32_t i = 0; i < np && i < 64; ++i) {
        size_t e = sec + 8 + i * 8;
        if (e + 8 > s.size()) break;
        if (Ole::r32(&s[e]) != 17) continue;
        size_t po = sec + Ole::r32(&s[e + 4]);
        if (po + 16 > s.size() || Ole::r32(&s[po]) != 0x47) break;
        uint32_t cb = Ole::r32(&s[po + 4]);
        int32_t fmt = (int32_t)Ole::r32(&s[po + 8]);
        if (fmt != -1 || po + 16 > s.size()) break;
        uint32_t cf = Ole::r32(&s[po + 12]);
        size_t ds = po + 16;
        size_t dl = cb >= 8 ? cb - 8 : 0;
        if (ds + dl > s.size() || cf != 8 || dl < 40) break;   // CF_DIB
        uint32_t hs = Ole::r32(&s[ds]);
        uint32_t bits = Ole::r16(&s[ds + 14]);
        uint32_t clr = Ole::r32(&s[ds + 32]);
        uint32_t pal = bits <= 8 ? (clr ? clr : (1u << bits)) * 4 : 0;
        std::vector<uint8_t> bmp(14 + dl);
        memcpy(&bmp[0], "BM", 2);
        uint32_t fsz = 14 + dl, off = 14 + hs + pal;
        memcpy(&bmp[2], &fsz, 4); memset(&bmp[6], 0, 4); memcpy(&bmp[10], &off, 4);
        memcpy(&bmp[14], &s[ds], dl);
        Blob bb = Blob::fromVector(std::move(bmp));
        return loadImageBlob(bb, "bmp", maxdim);
    }
    throw Fail("no thumbnail");
}

bool readMsDoc(const Blob& b, Doc& d, bool& encrypted) {
    encrypted = false;
    Ole o;
    if (!o.open(b.p, b.n)) return false;
    if (o.find("EncryptedPackage")) { encrypted = true; return true; }
    auto wd = o.stream("WordDocument");
    if (wd.size() < 0x200 || Ole::r16(wd.data()) != 0xA5EC) {
        if (wd.size() >= 0x200 && (Ole::r16(wd.data()) == 0xA5DC)) {   // Word 6/95: plain text between fcMin and fcMac
            uint32_t a = Ole::r32(&wd[0x18]), z = Ole::r32(&wd[0x1C]);
            if (a < z && z <= wd.size()) {
                std::string raw((const char*)&wd[a], std::min<size_t>(z - a, 40000)), t;
                for (unsigned char c : raw) { if (c == '\r') t += '\n'; else if (c >= 32 || c == '\t') appendUtf8(t, c < 0x80 || c >= 0xA0 ? c : (c >= 0x80 && c < 0xA0 ? cp1252hi[c - 0x80] : c)); }
                d.font = "Liberation Serif"; d.fontSize = 11; d.badge = "doc";
                size_t pos = 0;
                while (pos <= t.size() && d.blocks.size() < 120) { size_t e = t.find('\n', pos); if (e == std::string::npos) e = t.size(); Para p; Run r; r.text = t.substr(pos, e - pos); p.runs.push_back(r); p.after = 6; d.add(p); pos = e + 1; }
                return true;
            }
        }
        return false;
    }
    uint16_t flags = Ole::r16(&wd[10]);
    if (flags & 0x0100) { encrypted = true; return true; }
    auto tbl = o.stream((flags & 0x0200) ? "1Table" : "0Table");
    if (tbl.empty()) return false;
    size_t pos = 32;
    uint16_t csw = Ole::r16(&wd[pos]); pos += 2 + csw * 2;
    uint16_t cslw = Ole::r16(&wd[pos]); size_t lw = pos + 2;
    if (cslw < 4) return false;
    uint32_t ccpText = Ole::r32(&wd[lw + 12]);
    pos = lw + cslw * 4;
    size_t fcl = pos + 2;
    uint16_t cbfc = Ole::r16(&wd[pos]);
    if (cbfc < 34 || fcl + 34 * 8 > wd.size()) return false;
    uint32_t fcClx = Ole::r32(&wd[fcl + 33 * 8]), lcbClx = Ole::r32(&wd[fcl + 33 * 8 + 4]);
    uint32_t fcChp = Ole::r32(&wd[fcl + 12 * 8]), lcbChp = Ole::r32(&wd[fcl + 12 * 8 + 4]);
    if ((uint64_t)fcClx + lcbClx > tbl.size() || lcbClx < 5) return false;
    // CLX -> PlcPcd
    size_t cp = fcClx, end = fcClx + lcbClx;
    size_t plcOff = 0, plcLen = 0;
    while (cp < end) {
        uint8_t t = tbl[cp];
        if (t == 1) { if (cp + 3 > end) return false; cp += 3 + Ole::r16(&tbl[cp + 1]); }
        else if (t == 2) { if (cp + 5 > end) return false; plcLen = Ole::r32(&tbl[cp + 1]); plcOff = cp + 5; break; }
        else return false;
    }
    if (!plcOff || plcOff + plcLen > tbl.size() || plcLen < 12) return false;
    size_t np = (plcLen - 4) / 12;
    struct Piece { uint32_t cpS, cpE; uint32_t fc; bool comp; };
    std::vector<Piece> pieces;
    for (size_t i = 0; i < np; ++i) {
        uint32_t c0 = Ole::r32(&tbl[plcOff + i * 4]), c1 = Ole::r32(&tbl[plcOff + (i + 1) * 4]);
        uint32_t fc = Ole::r32(&tbl[plcOff + (np + 1) * 4 + i * 8 + 2]);
        bool comp = fc & 0x40000000;
        fc &= ~0x40000000u;
        if (c0 >= ccpText) break;
        pieces.push_back({c0, std::min(c1, ccpText), comp ? fc / 2 : fc, comp});
    }
    // text
    const size_t LIMIT = 24000;
    std::vector<uint32_t> chars;
    std::vector<uint32_t> cpOf;   // not needed beyond sizing
    std::vector<std::pair<size_t, size_t>> pieceChar;   // char range per piece
    for (auto& pc : pieces) {
        size_t start = chars.size();
        for (uint32_t k = pc.cpS; k < pc.cpE && chars.size() < LIMIT; ++k) {
            uint32_t ch;
            if (pc.comp) { size_t off = pc.fc + (k - pc.cpS); if (off >= wd.size()) break; uint8_t c = wd[off]; ch = (c >= 0x80 && c < 0xA0) ? cp1252hi[c - 0x80] : c; }
            else { size_t off = pc.fc + (size_t)(k - pc.cpS) * 2; if (off + 2 > wd.size()) break; ch = Ole::r16(&wd[off]); }
            chars.push_back(ch);
        }
        pieceChar.push_back({start, chars.size()});
        if (chars.size() >= LIMIT) break;
    }
    if (chars.empty()) return false;
    std::vector<CA> attrs(1);
    std::vector<uint16_t> aidx(chars.size(), 0);
    // CHPX
    if (lcbChp >= 12 && (uint64_t)fcChp + lcbChp <= tbl.size()) {
        size_t nb = (lcbChp - 4) / 8;
        for (size_t i = 0; i < nb && i < 4000; ++i) {
            uint32_t fcA = Ole::r32(&tbl[fcChp + i * 4]);
            uint32_t pn = Ole::r32(&tbl[fcChp + (nb + 1) * 4 + i * 4]) & 0x3FFFFF;
            size_t fo = (size_t)pn * 512;
            if (fo + 512 > wd.size()) continue;
            uint8_t crun = wd[fo + 511];
            if (crun == 0 || 4 * (crun + 1) + crun > 511) continue;
            for (unsigned r = 0; r < crun; ++r) {
                uint32_t a = Ole::r32(&wd[fo + r * 4]), z = Ole::r32(&wd[fo + (r + 1) * 4]);
                uint8_t off = wd[fo + 4 * (crun + 1) + r];
                if (!off || z <= a) continue;
                size_t gp = fo + off * 2;
                if (gp >= fo + 511) continue;
                uint8_t cbg = wd[gp];
                if (gp + 1 + cbg > fo + 511) continue;
                CA ca; applySprms(&wd[gp + 1], cbg, ca);
                if (ca == CA()) continue;
                size_t ai = 0;
                for (size_t q = 1; q < attrs.size(); ++q) if (attrs[q] == ca) { ai = q; break; }
                if (!ai) { if (attrs.size() > 60000) continue; attrs.push_back(ca); ai = attrs.size() - 1; }
                (void)fcA;
                for (size_t pi = 0; pi < pieces.size(); ++pi) {
                    const Piece& pc = pieces[pi];
                    uint32_t unit = pc.comp ? 1 : 2;
                    uint64_t pa = pc.fc, pz = pc.fc + (uint64_t)(pc.cpE - pc.cpS) * unit;
                    uint64_t ia = std::max<uint64_t>(pa, pc.comp ? a : a), iz = std::min<uint64_t>(pz, z);
                    // compressed pieces: fc is already halved, FKP offsets are real file offsets => convert
                    if (pc.comp) { ia = std::max<uint64_t>(pa, a); iz = std::min<uint64_t>(pz, z); }
                    if (iz <= ia) continue;
                    size_t c0 = pieceChar[pi].first + (ia - pa) / unit, c1 = pieceChar[pi].first + (iz - pa) / unit;
                    for (size_t k = c0; k < c1 && k < aidx.size(); ++k) aidx[k] = ai;
                }
            }
        }
    }
    d.font = "Carlito,Liberation Sans";
    d.fontSize = 11;
    d.badge = "doc";
    // assemble paragraphs
    Para cur;
    std::vector<Cell> row;
    std::shared_ptr<Table> table;
    bool justCell = false, stop = false;
    std::vector<std::pair<bool, bool>> fields;   // inInstr
    auto inInstr = [&] { for (auto& f : fields) if (f.first) return true; return false; };
    auto flushTable = [&] {
        if (table && !table->rows.empty()) { Block bl; bl.isTable = true; bl.table = table; d.blocks.push_back(std::move(bl)); }
        table.reset();
    };
    auto addChar = [&](uint32_t ch, size_t idx) {
        const CA& a = attrs[aidx[idx]];
        std::string s; appendUtf8(s, ch);
        if (!cur.runs.empty()) {
            Run& l = cur.runs.back();
            if (l.bold == a.b && l.italic == a.i && l.underline == a.u && l.strike == a.s && l.size == a.sz && l.color == a.color && l.vert == a.vert && l.caps == a.caps) { l.text += s; return; }
        }
        Run r; r.bold = a.b; r.italic = a.i; r.underline = a.u; r.strike = a.s; r.size = a.sz; r.color = a.color; r.vert = a.vert; r.caps = a.caps; r.text = s;
        cur.runs.push_back(r);
    };
    uint32_t hi = 0;
    for (size_t i = 0; i < chars.size() && !stop; ++i) {
        uint32_t ch = chars[i];
        if (ch != 7) justCell = false;
        switch (ch) {
            case 0x13: fields.push_back({true, false}); continue;
            case 0x14: if (!fields.empty()) fields.back().first = false; continue;
            case 0x15: if (!fields.empty()) fields.pop_back(); continue;
            case 0x0D: {
                flushTable();
                cur.markSize = 11; cur.after = 6;
                d.add(std::move(cur)); cur = Para();
                if (d.blocks.size() > 220) stop = true;
                continue;
            }
            case 0x07: {
                if (justCell) {   // end-of-row mark
                    if (!table) table = std::make_shared<Table>();
                    table->rows.push_back(std::move(row)); row.clear();
                    justCell = false;
                    if (table->rows.size() > 50) stop = true;
                } else {
                    Cell c; c.paras.push_back(std::move(cur)); cur = Para();
                    row.push_back(std::move(c));
                    justCell = true;
                }
                continue;
            }
            case 0x0C: stop = true; continue;
            case 0x0B: if (!inInstr()) addChar('\n', i); continue;
            case 0x1E: if (!inInstr()) addChar('-', i); continue;
            default: break;
        }
        if (ch < 0x20 && ch != 9) continue;
        if (inInstr()) continue;
        if (ch >= 0xD800 && ch < 0xDC00) { hi = ch; continue; }
        if (ch >= 0xDC00 && ch < 0xE000 && hi) { ch = 0x10000 + ((hi - 0xD800) << 10) + (ch - 0xDC00); hi = 0; }
        if (ch == 0xF0B7 || ch == 0xF0A7) ch = 0x2022;
        addChar(ch, i);
    }
    if (!cur.runs.empty()) d.add(std::move(cur));
    flushTable();
    if (table) { Block bl; bl.isTable = true; bl.table = table; d.blocks.push_back(std::move(bl)); }
    for (auto& bl : d.blocks) if (bl.isTable) bl.table->borders = true;
    return true;
}

}  // namespace pt
