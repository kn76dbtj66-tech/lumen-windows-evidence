#pragma once
// Internal helpers shared by workspace .cpp files (not public API).
#include "lumen/core/json.hpp"
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace lumen::workspace::detail {
using lumen::core::json::Value;

inline std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
inline std::string trim(const std::string& s) {
    auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}
inline const Value* get(const Value& o, const char* key) { return o.find(key); }
inline std::string getS(const Value& o, const char* key, const std::string& fb = {}) {
    const Value* v = o.find(key);
    return v ? v->asString(fb) : fb;
}
inline bool getB(const Value& o, const char* key, bool fb = false) {
    const Value* v = o.find(key);
    return v ? v->asBool(fb) : fb;
}
inline int getI(const Value& o, const char* key, int fb = 0) {
    const Value* v = o.find(key);
    return v ? v->asInt(fb) : fb;
}
inline double getD(const Value& o, const char* key, double fb = 0.0) {
    const Value* v = o.find(key);
    return v ? v->asNumber(fb) : fb;
}
inline Value strArray(const std::vector<std::string>& items) {
    Value::Array a;
    for (const auto& s : items) a.push_back(Value(s));
    return Value(std::move(a));
}
inline std::vector<std::string> toStrVec(const Value& o, const char* key) {
    std::vector<std::string> out;
    const Value* v = o.find(key);
    if (v && v->isArray())
        for (const auto& e : v->asArray())
            if (e.isString()) out.push_back(e.asString());
    return out;
}
template <typename E>
E enumFrom(const std::string& s, const std::vector<std::pair<std::string, E>>& table, E fallback) {
    for (const auto& [name, value] : table)
        if (name == s) return value;
    return fallback;
}
} // namespace lumen::workspace::detail
