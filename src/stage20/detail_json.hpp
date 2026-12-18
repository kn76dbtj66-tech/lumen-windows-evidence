#pragma once
// Minimal JSON value/parser/escaper for stage20 persistence (internal).
// No external deps; rejects trailing garbage, duplicate handling = last wins.
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage20::detail {

inline std::string jsonEscape(const std::string& s) {
  std::string out;
  for (char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", c); out += buf;
        } else out += c;
    }
  }
  return out;
}
inline std::string jsonNum(double v) {
  if (!std::isfinite(v)) return "0";
  char buf[40]; std::snprintf(buf, sizeof buf, "%.17g", v); return buf;
}
inline std::string jsonStr(const std::string& s) { return "\"" + jsonEscape(s) + "\""; }

struct Json {
  enum class Type { Null, Bool, Num, Str, Arr, Obj } type = Type::Null;
  bool boolean = false; double num = 0; std::string str;
  std::vector<Json> arr; std::map<std::string, Json> obj;
  const Json* find(const std::string& k) const {
    if (type != Type::Obj) return nullptr;
    auto it = obj.find(k); return it == obj.end() ? nullptr : &it->second;
  }
  std::string getStr(const std::string& k, std::string dflt = "") const {
    const Json* j = find(k); return (j && j->type == Type::Str) ? j->str : dflt;
  }
  double getNum(const std::string& k, double dflt = 0) const {
    const Json* j = find(k); return (j && j->type == Type::Num) ? j->num : dflt;
  }
  bool getBool(const std::string& k, bool dflt = false) const {
    const Json* j = find(k); return (j && j->type == Type::Bool) ? j->boolean : dflt;
  }
};

struct Parser {
  const char* p; const char* end; std::string error;
  void ws() { while (p < end && std::isspace(static_cast<unsigned char>(*p))) ++p; }
  bool consume(char c) { ws(); if (p < end && *p == c) { ++p; return true; } return false; }
  std::optional<Json> value(int depth = 0) {
    if (depth > 64) { error = "nesting too deep"; return std::nullopt; }
    ws(); if (p >= end) { error = "unexpected end"; return std::nullopt; }
    Json j;
    if (*p == '{') {
      ++p; j.type = Json::Type::Obj;
      if (consume('}')) return j;
      while (true) {
        auto k = value(depth + 1);
        if (!k || k->type != Json::Type::Str) { error = "object key must be string"; return std::nullopt; }
        if (!consume(':')) { error = "expected ':'"; return std::nullopt; }
        auto v = value(depth + 1); if (!v) return std::nullopt;
        j.obj[k->str] = std::move(*v);
        if (consume('}')) return j;
        if (!consume(',')) { error = "expected ',' or '}'"; return std::nullopt; }
      }
    }
    if (*p == '[') {
      ++p; j.type = Json::Type::Arr;
      if (consume(']')) return j;
      while (true) {
        auto v = value(depth + 1); if (!v) return std::nullopt;
        j.arr.push_back(std::move(*v));
        if (consume(']')) return j;
        if (!consume(',')) { error = "expected ',' or ']'"; return std::nullopt; }
      }
    }
    if (*p == '"') {
      ++p; j.type = Json::Type::Str;
      while (p < end && *p != '"') {
        char c = *p++;
        if (c == '\\') {
          if (p >= end) { error = "bad escape"; return std::nullopt; }
          char e = *p++;
          switch (e) {
            case 'n': j.str += '\n'; break; case 't': j.str += '\t'; break;
            case 'r': j.str += '\r'; break; case 'b': j.str += '\b'; break;
            case 'f': j.str += '\f'; break; case '/': j.str += '/'; break;
            case '\\': j.str += '\\'; break; case '"': j.str += '"'; break;
            case 'u': {
              if (end - p < 4) { error = "bad \\u"; return std::nullopt; }
              unsigned cp = 0;
              for (int i = 0; i < 4; ++i) {
                char h = *p++; cp <<= 4;
                if (h >= '0' && h <= '9') cp += unsigned(h - '0');
                else if (h >= 'a' && h <= 'f') cp += unsigned(h - 'a' + 10);
                else if (h >= 'A' && h <= 'F') cp += unsigned(h - 'A' + 10);
                else { error = "bad hex"; return std::nullopt; }
              }
              if (cp < 0x80) j.str += char(cp);
              else if (cp < 0x800) { j.str += char(0xC0 | (cp >> 6)); j.str += char(0x80 | (cp & 0x3F)); }
              else { j.str += char(0xE0 | (cp >> 12)); j.str += char(0x80 | ((cp >> 6) & 0x3F)); j.str += char(0x80 | (cp & 0x3F)); }
              break;
            }
            default: error = "bad escape"; return std::nullopt;
          }
        } else j.str += c;
      }
      if (p >= end) { error = "unterminated string"; return std::nullopt; }
      ++p; return j;
    }
    auto lit = [&](const char* w) {
      size_t n = std::string(w).size();
      if (size_t(end - p) >= n && std::string(p, p + n) == w) { p += n; return true; }
      return false;
    };
    if (lit("true")) { j.type = Json::Type::Bool; j.boolean = true; return j; }
    if (lit("false")) { j.type = Json::Type::Bool; return j; }
    if (lit("null")) return j;
    char* e = nullptr; double v = std::strtod(p, &e);
    if (e == p) { error = "unexpected character"; return std::nullopt; }
    p = e; j.type = Json::Type::Num; j.num = v; return j;
  }
};

inline std::optional<Json> parseJson(const std::string& text, std::string* error = nullptr) {
  Parser ps{text.data(), text.data() + text.size(), ""};
  auto v = ps.value();
  if (!v) { if (error) *error = ps.error; return std::nullopt; }
  ps.ws();
  if (ps.p != ps.end) { if (error) *error = "trailing characters"; return std::nullopt; }
  return v;
}

} // namespace lumen::stage20::detail
