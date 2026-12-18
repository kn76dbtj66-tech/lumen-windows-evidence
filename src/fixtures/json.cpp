#include "lumen/fixtures/json.hpp"

#include <algorithm>
#include <cmath>
#include <charconv>
#include <cstdio>

namespace lumen::fixtures::json {
namespace {

constexpr int kMaxDepth = 200;

struct Parser {
    const std::string& s;
    std::size_t pos = 0;
    std::string error;

    bool fail(const std::string& msg) {
        if (error.empty()) error = msg;
        return false;
    }
    char peek() const { return pos < s.size() ? s[pos] : '\0'; }
    void skipWs() {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r'))
            ++pos;
    }
    bool consume(const char* literal) {
        const std::size_t n = std::char_traits<char>::length(literal);
        if (s.compare(pos, n, literal) == 0) { pos += n; return true; }
        return false;
    }

    static void appendUtf8(std::string& out, std::uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool parseHex4(std::uint32_t& out) {
        if (pos + 4 > s.size()) return fail("truncated \\u escape");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s[pos++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<std::uint32_t>(c - 'A' + 10);
            else return fail("invalid hex digit in \\u escape");
        }
        return true;
    }

    bool parseString(std::string& out) {
        if (peek() != '"') return fail("expected string");
        ++pos;
        out.clear();
        while (true) {
            if (pos >= s.size()) return fail("unterminated string");
            const unsigned char c = static_cast<unsigned char>(s[pos++]);
            if (c == '"') return true;
            if (c < 0x20) return fail("unescaped control character in string");
            if (c != '\\') { out += static_cast<char>(c); continue; }
            if (pos >= s.size()) return fail("unterminated escape");
            const char e = s[pos++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    std::uint32_t cp = 0;
                    if (!parseHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) { // high surrogate
                        if (pos + 2 <= s.size() && s[pos] == '\\' && s[pos + 1] == 'u') {
                            pos += 2;
                            std::uint32_t lo = 0;
                            if (!parseHex4(lo)) return false;
                            if (lo < 0xDC00 || lo > 0xDFFF) return fail("invalid low surrogate");
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else {
                            return fail("unpaired high surrogate");
                        }
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return fail("unpaired low surrogate");
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: return fail("invalid escape sequence");
            }
        }
    }

    bool parseNumber(Value& out) {
        const std::size_t start = pos;
        if (peek() == '-') ++pos;
        if (peek() == '0') {
            ++pos;
        } else if (peek() >= '1' && peek() <= '9') {
            while (peek() >= '0' && peek() <= '9') ++pos;
        } else {
            return fail("invalid number");
        }
        if (peek() == '.') {
            ++pos;
            if (!(peek() >= '0' && peek() <= '9')) return fail("invalid fraction");
            while (peek() >= '0' && peek() <= '9') ++pos;
        }
        if (peek() == 'e' || peek() == 'E') {
            ++pos;
            if (peek() == '+' || peek() == '-') ++pos;
            if (!(peek() >= '0' && peek() <= '9')) return fail("invalid exponent");
            while (peek() >= '0' && peek() <= '9') ++pos;
        }
        try {
            out = Value(std::stod(s.substr(start, pos - start)));
        } catch (...) {
            return fail("number out of range");
        }
        return true;
    }

    bool parseValue(Value& out, int depth) {
        if (depth > kMaxDepth) return fail("nesting too deep");
        skipWs();
        const char c = peek();
        if (c == '{') {
            ++pos;
            Value::Object obj;
            skipWs();
            if (peek() == '}') { ++pos; out = Value(std::move(obj)); return true; }
            while (true) {
                skipWs();
                std::string key;
                if (!parseString(key)) return false;
                skipWs();
                if (peek() != ':') return fail("expected ':' in object");
                ++pos;
                Value v;
                if (!parseValue(v, depth + 1)) return false;
                obj.emplace_back(std::move(key), std::move(v));
                skipWs();
                if (peek() == ',') { ++pos; continue; }
                if (peek() == '}') { ++pos; break; }
                return fail("expected ',' or '}' in object");
            }
            out = Value(std::move(obj));
            return true;
        }
        if (c == '[') {
            ++pos;
            Value::Array arr;
            skipWs();
            if (peek() == ']') { ++pos; out = Value(std::move(arr)); return true; }
            while (true) {
                Value v;
                if (!parseValue(v, depth + 1)) return false;
                arr.push_back(std::move(v));
                skipWs();
                if (peek() == ',') { ++pos; continue; }
                if (peek() == ']') { ++pos; break; }
                return fail("expected ',' or ']' in array");
            }
            out = Value(std::move(arr));
            return true;
        }
        if (c == '"') {
            std::string str;
            if (!parseString(str)) return false;
            out = Value(std::move(str));
            return true;
        }
        if (consume("true")) { out = Value(true); return true; }
        if (consume("false")) { out = Value(false); return true; }
        if (consume("null")) { out = Value(nullptr); return true; }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out);
        return fail("unexpected character");
    }
};

void writeEscaped(const std::string& s, std::string& out) {
    out += '"';
    for (const unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

void writeValue(const Value& v, int indent, int level, std::string& out) {
    const bool pretty = indent >= 0;
    const std::string pad(pretty ? static_cast<std::size_t>(indent * (level + 1)) : 0, ' ');
    const std::string padEnd(pretty ? static_cast<std::size_t>(indent * level) : 0, ' ');
    const char* nl = pretty ? "\n" : "";
    if (v.isNull()) { out += "null"; return; }
    if (v.isBool()) { out += v.asBool() ? "true" : "false"; return; }
    if (v.isNumber()) {
        const double d = v.asNumber();
        if (!std::isfinite(d)) { out += "null"; return; }
        if (d == std::trunc(d) && std::abs(d) < 1e15) {
            out += std::to_string(static_cast<long long>(d));
        } else {
            char buf[64];  // KI1: shortest round-trip (was %.10g, lossy)
            const auto r = std::to_chars(buf, buf + sizeof buf, d);
            out.append(buf, r.ptr);
        }
        return;
    }
    if (v.isString()) { writeEscaped(v.asString(), out); return; }
    if (v.isArray()) {
        const auto& arr = v.asArray();
        if (arr.empty()) { out += "[]"; return; }
        out += '[';
        for (std::size_t i = 0; i < arr.size(); ++i) {
            if (i) out += ',';
            out += nl;
            out += pad;
            writeValue(arr[i], indent, level + 1, out);
        }
        out += nl;
        out += padEnd;
        out += ']';
        return;
    }
    const auto& obj = v.asObject();
    if (obj.empty()) { out += "{}"; return; }
    out += '{';
    for (std::size_t i = 0; i < obj.size(); ++i) {
        if (i) out += ',';
        out += nl;
        out += pad;
        writeEscaped(obj[i].first, out);
        out += pretty ? ": " : ":";
        writeValue(obj[i].second, indent, level + 1, out);
    }
    out += nl;
    out += padEnd;
    out += '}';
}

} // namespace

ParseResult parse(const std::string& text) {
    Parser p{text, 0, {}};
    // Tolerate a UTF-8 BOM.
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
        p.pos = 3;
    ParseResult result;
    Value v;
    if (!p.parseValue(v, 0)) {
        result.error = p.error.empty() ? "parse error" : p.error;
    } else {
        p.skipWs();
        if (p.pos != text.size())
            result.error = "trailing content after JSON value";
        else
            result.value = std::move(v);
    }
    if (!result.error.empty()) {
        result.line = 1;
        result.column = 1;
        for (std::size_t i = 0; i < p.pos && i < text.size(); ++i) {
            if (text[i] == '\n') { ++result.line; result.column = 1; }
            else ++result.column;
        }
    }
    return result;
}

std::string stringify(const Value& value, int indent) {
    std::string out;
    // Negative = compact; clamp huge indents (pad size overflow/alloc).
    writeValue(value, indent < 0 ? -1 : std::min(indent, 32), 0, out);
    return out;
}

} // namespace lumen::fixtures::json
