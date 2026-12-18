#include "lumen/core/json.hpp"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <charconv>
#include <limits>

namespace lumen::core::json {

bool Value::asBool(bool fallback) const {
    return std::holds_alternative<bool>(data_) ? std::get<bool>(data_) : fallback;
}
double Value::asNumber(double fallback) const {
    return std::holds_alternative<double>(data_) ? std::get<double>(data_) : fallback;
}
int Value::asInt(int fallback) const {
    if (!std::holds_alternative<double>(data_)) return fallback;
    const double v = std::get<double>(data_);
    if (!std::isfinite(v)) return fallback;
    // Clamp before llround/cast: huge values were float-cast UB (KC5 class).
    return static_cast<int>(std::llround(std::clamp(
        v, double(std::numeric_limits<int>::min()),
        double(std::numeric_limits<int>::max()))));
}
std::string Value::asString(const std::string& fallback) const {
    return std::holds_alternative<std::string>(data_) ? std::get<std::string>(data_) : fallback;
}
const Value::Array& Value::asArray() const {
    static const Array empty;
    return std::holds_alternative<Array>(data_) ? std::get<Array>(data_) : empty;
}
const Value::Object& Value::asObject() const {
    static const Object empty;
    return std::holds_alternative<Object>(data_) ? std::get<Object>(data_) : empty;
}
Value::Array& Value::arrayRef() {
    if (!isArray()) data_ = Array{};
    return std::get<Array>(data_);
}
Value::Object& Value::objectRef() {
    if (!isObject()) data_ = Object{};
    return std::get<Object>(data_);
}
const Value* Value::find(const std::string& key) const {
    if (!isObject()) return nullptr;
    for (const auto& [k, v] : std::get<Object>(data_)) if (k == key) return &v;
    return nullptr;
}
void Value::set(const std::string& key, Value v) {
    for (auto& [k, existing] : objectRef())
        if (k == key) { existing = std::move(v); return; }
    objectRef().emplace_back(key, std::move(v));
}
void Value::push(Value v) { arrayRef().push_back(std::move(v)); }

std::string escape(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", c); out += buf; }
                else out += static_cast<char>(c);
        }
    }
    return out + "\"";
}

namespace {
std::string dumpNumber(double n) {
    if (!std::isfinite(n)) return "null";  // KI1: never emit inf/nan tokens
    if (n == std::floor(n) && std::abs(n) < 1e15)
        return std::to_string(static_cast<long long>(n));
    // KI1: shortest round-trip form (was %.10g, lossy / not a fixed point).
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof buf, n);
    return std::string(buf, r.ptr);
}
void dumpInto(const Value& v, std::string& out, bool pretty, int indent, int depth) {
    // KC8: indent already clamped by dump(); pads only when pretty.
    const std::string pad(pretty ? static_cast<std::size_t>(depth * indent) : 0, ' ');
    const std::string padIn(pretty ? static_cast<std::size_t>((depth + 1) * indent) : 0, ' ');
    if (v.isNull()) out += "null";
    else if (v.isBool()) out += v.asBool() ? "true" : "false";
    else if (v.isNumber()) out += dumpNumber(v.asNumber());
    else if (v.isString()) out += escape(v.asString());
    else if (v.isArray()) {
        const auto& a = v.asArray();
        if (a.empty()) { out += "[]"; return; }
        out += "[";
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (i) out += ",";
            if (pretty) out += "\n" + padIn;
            dumpInto(a[i], out, pretty, indent, depth + 1);
        }
        if (pretty) out += "\n" + pad;
        out += "]";
    } else {
        const auto& o = v.asObject();
        if (o.empty()) { out += "{}"; return; }
        out += "{";
        for (std::size_t i = 0; i < o.size(); ++i) {
            if (i) out += ",";
            if (pretty) out += "\n" + padIn;
            out += escape(o[i].first);
            out += pretty ? ": " : ":";
            dumpInto(o[i].second, out, pretty, indent, depth + 1);
        }
        if (pretty) out += "\n" + pad;
        out += "}";
    }
}

struct Parser {
    const std::string& s; std::size_t pos = 0; std::string error;
    void skipWs() { while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos; }
    bool fail(const std::string& msg) { error = msg; return false; }
    bool consume(char c) { skipWs(); if (pos < s.size() && s[pos] == c) { ++pos; return true; } return false; }
    bool expectLiteral(const char* lit) {
        const std::size_t n = std::string(lit).size();
        if (s.compare(pos, n, lit) == 0) { pos += n; return true; }
        return fail(std::string("expected ") + lit);
    }
    bool parseString(std::string& out) {
        if (pos >= s.size() || s[pos] != '"') return fail("expected string");
        ++pos;
        while (pos < s.size()) {
            const char c = s[pos++];
            if (c == '"') return true;
            if (c != '\\') { out += c; continue; }
            if (pos >= s.size()) return fail("truncated escape");
            const char e = s[pos++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    if (pos + 4 > s.size()) return fail("truncated \\u escape");
                    unsigned cp = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char h = s[pos++];
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp += static_cast<unsigned>(h - '0');
                        else if (h >= 'a' && h <= 'f') cp += static_cast<unsigned>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp += static_cast<unsigned>(h - 'A' + 10);
                        else return fail("bad hex in \\u escape");
                    }
                    // UTF-8 encode (BMP; surrogate pairs not combined)
                    if (cp < 0x80) out += static_cast<char>(cp);
                    else if (cp < 0x800) {
                        out += static_cast<char>(0xC0 | (cp >> 6));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    } else {
                        out += static_cast<char>(0xE0 | (cp >> 12));
                        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    break;
                }
                default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }
    bool parseValue(Value& out, int depth) {
        if (depth > 200) return fail("nesting too deep");
        skipWs();
        if (pos >= s.size()) return fail("unexpected end of input");
        const char c = s[pos];
        if (c == '{') {
            ++pos; Value::Object obj;
            if (consume('}')) { out = Value(std::move(obj)); return true; }
            while (true) {
                skipWs(); std::string key;
                if (!parseString(key)) return false;
                if (!consume(':')) return fail("expected ':'");
                Value v; if (!parseValue(v, depth + 1)) return false;
                obj.emplace_back(std::move(key), std::move(v));
                if (consume(',')) continue;
                if (consume('}')) break;
                return fail("expected ',' or '}'");
            }
            out = Value(std::move(obj)); return true;
        }
        if (c == '[') {
            ++pos; Value::Array arr;
            if (consume(']')) { out = Value(std::move(arr)); return true; }
            while (true) {
                Value v; if (!parseValue(v, depth + 1)) return false;
                arr.push_back(std::move(v));
                if (consume(',')) continue;
                if (consume(']')) break;
                return fail("expected ',' or ']'");
            }
            out = Value(std::move(arr)); return true;
        }
        if (c == '"') { std::string str; if (!parseString(str)) return false; out = Value(std::move(str)); return true; }
        if (c == 't') { if (!expectLiteral("true")) return false; out = Value(true); return true; }
        if (c == 'f') { if (!expectLiteral("false")) return false; out = Value(false); return true; }
        if (c == 'n') { if (!expectLiteral("null")) return false; out = Value(); return true; }
        // number
        const std::size_t start = pos;
        if (pos < s.size() && s[pos] == '-') ++pos;
        bool anyDigit = false;
        while (pos < s.size() && (std::isdigit(static_cast<unsigned char>(s[pos])) ||
               s[pos] == '.' || s[pos] == 'e' || s[pos] == 'E' || s[pos] == '+' || s[pos] == '-')) {
            if (std::isdigit(static_cast<unsigned char>(s[pos]))) anyDigit = true;
            ++pos;
        }
        if (!anyDigit) return fail("unexpected character");
        try { out = Value(std::stod(s.substr(start, pos - start))); }
        catch (...) { return fail("bad number"); }
        return true;
    }
};
} // namespace

std::string Value::dump(bool pretty, int indent) const {
    std::string out;
    dumpInto(*this, out, pretty, std::clamp(indent, 0, 32), 0);  // KC8
    return out;
}
ParseResult parse(const std::string& text) {
    Parser p{text, 0, {}};
    Value v;
    if (!p.parseValue(v, 0)) return {false, Value(), p.error, p.pos};
    p.skipWs();
    if (p.pos != text.size()) return {false, Value(), "trailing characters", p.pos};
    return {true, std::move(v), {}, 0};
}

} // namespace lumen::core::json
