#pragma once

// A small, strict JSON value (parse + serialise) shared by Files and its helper programs. Header only, no
// exceptions, bounded depth: it parses data that came from a sandboxed process, so it must never trust sizes.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace finder::json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    Value() = default;
    Value(bool b) : m_type(Type::Bool), m_bool(b) {}
    Value(int n) : m_type(Type::Number), m_num(n) {}
    Value(long n) : m_type(Type::Number), m_num(static_cast<double>(n)) {}
    Value(unsigned long n) : m_type(Type::Number), m_num(static_cast<double>(n)) {}
    Value(double n) : m_type(Type::Number), m_num(n) {}
    Value(const char* s) : m_type(Type::String), m_str(s) {}
    Value(std::string s) : m_type(Type::String), m_str(std::move(s)) {}
    static Value array() { Value v; v.m_type = Type::Array; return v; }
    static Value object() { Value v; v.m_type = Type::Object; return v; }

    Type type() const { return m_type; }
    bool isNull() const { return m_type == Type::Null; }
    bool isArray() const { return m_type == Type::Array; }
    bool isObject() const { return m_type == Type::Object; }
    bool isString() const { return m_type == Type::String; }
    bool isNumber() const { return m_type == Type::Number; }
    bool boolean(bool d = false) const { return m_type == Type::Bool ? m_bool : d; }
    double number(double d = 0) const { return m_type == Type::Number ? m_num : d; }
    int integer(int d = 0) const { return m_type == Type::Number ? static_cast<int>(m_num) : d; }
    std::string str(const std::string& d = {}) const { return m_type == Type::String ? m_str : d; }
    const std::vector<Value>& items() const { return m_arr; }
    const std::map<std::string, Value>& members() const { return m_obj; }
    std::size_t size() const { return m_type == Type::Array ? m_arr.size() : m_obj.size(); }
    const Value& operator[](const std::string& key) const {
        static const Value null;
        auto it = m_obj.find(key);
        return it == m_obj.end() ? null : it->second;
    }
    const Value& at(std::size_t i) const {
        static const Value null;
        return i < m_arr.size() ? m_arr[i] : null;
    }
    bool has(const std::string& key) const { return m_obj.count(key) != 0; }
    Value& set(const std::string& key, Value v) { m_type = Type::Object; return m_obj[key] = std::move(v); }
    Value& push(Value v) { m_type = Type::Array; m_arr.push_back(std::move(v)); return m_arr.back(); }

    std::string dump() const {
        std::string out;
        write(out);
        return out;
    }

    static Value parse(const std::string& text, bool* ok = nullptr) {
        Parser p{text.c_str(), text.c_str() + text.size(), 0, false};
        Value v = p.value();
        p.ws();
        const bool good = !p.bad && p.at == p.end;
        if (ok) *ok = good;
        return good ? v : Value();
    }

private:
    struct Parser {
        const char* at;
        const char* end;
        int depth;
        bool bad;
        void ws() { while (at < end && (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r')) ++at; }
        bool lit(const char* s) {
            const std::size_t n = std::char_traits<char>::length(s);
            if (static_cast<std::size_t>(end - at) >= n && std::char_traits<char>::compare(at, s, n) == 0) { at += n; return true; }
            return false;
        }
        static void utf8(std::string& o, unsigned cp) {
            if (cp < 0x80) o += static_cast<char>(cp);
            else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
            else if (cp < 0x10000) { o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
            else { o += static_cast<char>(0xF0 | (cp >> 18)); o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
        }
        unsigned hex4() {
            unsigned v = 0;
            for (int i = 0; i < 4; ++i) {
                if (at >= end) { bad = true; return 0; }
                const char c = *at++;
                v <<= 4;
                if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
                else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
                else { bad = true; return 0; }
            }
            return v;
        }
        std::string string() {
            std::string o;
            ++at;  // opening quote
            while (at < end && *at != '"') {
                char c = *at++;
                if (c == '\\') {
                    if (at >= end) { bad = true; break; }
                    c = *at++;
                    switch (c) {
                        case 'n': o += '\n'; break;
                        case 't': o += '\t'; break;
                        case 'r': o += '\r'; break;
                        case 'b': o += '\b'; break;
                        case 'f': o += '\f'; break;
                        case 'u': {
                            unsigned cp = hex4();
                            if (cp >= 0xD800 && cp < 0xDC00 && end - at >= 6 && at[0] == '\\' && at[1] == 'u') {
                                at += 2;
                                const unsigned lo = hex4();
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            }
                            utf8(o, cp);
                            break;
                        }
                        default: o += c;
                    }
                } else {
                    o += c;
                }
            }
            if (at >= end) bad = true;
            else ++at;
            return o;
        }
        Value value() {
            if (bad || ++depth > 64) { bad = true; return {}; }
            ws();
            Value v;
            if (at >= end) { bad = true; }
            else if (*at == '{') {
                ++at;
                v = Value::object();
                ws();
                if (at < end && *at == '}') ++at;
                else while (!bad) {
                    ws();
                    if (at >= end || *at != '"') { bad = true; break; }
                    std::string k = string();
                    ws();
                    if (at >= end || *at != ':') { bad = true; break; }
                    ++at;
                    v.m_obj[k] = value();
                    ws();
                    if (at < end && *at == ',') { ++at; continue; }
                    if (at < end && *at == '}') { ++at; break; }
                    bad = true;
                }
            } else if (*at == '[') {
                ++at;
                v = Value::array();
                ws();
                if (at < end && *at == ']') ++at;
                else while (!bad) {
                    v.m_arr.push_back(value());
                    ws();
                    if (at < end && *at == ',') { ++at; continue; }
                    if (at < end && *at == ']') { ++at; break; }
                    bad = true;
                }
            } else if (*at == '"') {
                v = Value(string());
            } else if (lit("true")) v = Value(true);
            else if (lit("false")) v = Value(false);
            else if (lit("null")) v = Value();
            else {
                char* e = nullptr;
                const double d = std::strtod(at, &e);
                if (e == at || e > end) bad = true;
                else { at = e; v = Value(d); }
            }
            --depth;
            return v;
        }
    };
    static void quote(std::string& o, const std::string& s) {
        o += '"';
        for (unsigned char c : s) {
            switch (c) {
                case '"': o += "\\\""; break;
                case '\\': o += "\\\\"; break;
                case '\n': o += "\\n"; break;
                case '\r': o += "\\r"; break;
                case '\t': o += "\\t"; break;
                default:
                    if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
                    else o += static_cast<char>(c);
            }
        }
        o += '"';
    }
    void write(std::string& o) const {
        switch (m_type) {
            case Type::Null: o += "null"; break;
            case Type::Bool: o += m_bool ? "true" : "false"; break;
            case Type::Number: {
                char b[40];
                if (std::floor(m_num) == m_num && std::fabs(m_num) < 1e15) std::snprintf(b, sizeof b, "%.0f", m_num);
                else std::snprintf(b, sizeof b, "%.6g", m_num);
                o += b;
                break;
            }
            case Type::String: quote(o, m_str); break;
            case Type::Array: {
                o += '[';
                bool first = true;
                for (const auto& v : m_arr) { if (!first) o += ','; first = false; v.write(o); }
                o += ']';
                break;
            }
            case Type::Object: {
                o += '{';
                bool first = true;
                for (const auto& [k, v] : m_obj) { if (!first) o += ','; first = false; quote(o, k); o += ':'; v.write(o); }
                o += '}';
                break;
            }
        }
    }
    Type m_type = Type::Null;
    bool m_bool = false;
    double m_num = 0;
    std::string m_str;
    std::vector<Value> m_arr;
    std::map<std::string, Value> m_obj;
};

}  // namespace finder::json
