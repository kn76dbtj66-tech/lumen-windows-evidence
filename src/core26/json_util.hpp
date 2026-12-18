#pragma once
// Shared strict-JSON helpers for core26 (private to src/core26).
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core26::detail {
namespace json = core::json;

[[noreturn]] inline void fail(const char* mod, const std::string& m) {
    throw std::invalid_argument(std::string(mod) + ": " + m);
}
inline void strictKeys(const char* mod, const json::Value& v,
                       std::initializer_list<const char*> keys,
                       const char* what) {
    if (!v.isObject()) fail(mod, std::string(what) + ": not an object");
    std::set<std::string> seen;
    for (const auto& [k, val] : v.asObject()) {
        (void)val;
        if (!seen.insert(k).second)
            fail(mod, std::string(what) + ": duplicate key '" + k + "'");
        bool known = false;
        for (const char* kk : keys) known |= (k == kk);
        if (!known) fail(mod, std::string(what) + ": unknown key '" + k + "'");
    }
    for (const char* kk : keys)
        if (!seen.count(kk))
            fail(mod, std::string(what) + ": missing key '" + kk + "'");
}
inline std::uint64_t countField(const char* mod, const json::Value& v,
                                const char* key, const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
        fail(mod, std::string(what) + ": bad " + key);
    const double d = f->asNumber();
    if (d < 0 || std::floor(d) != d || d > 9007199254740992.0)
        fail(mod, std::string(what) + ": bad " + key);
    return static_cast<std::uint64_t>(d);
}
inline std::int64_t intField(const char* mod, const json::Value& v,
                             const char* key, const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
        fail(mod, std::string(what) + ": bad " + key);
    const double d = f->asNumber();
    if (std::floor(d) != d || d < -9007199254740992.0 ||
        d > 9007199254740992.0)
        fail(mod, std::string(what) + ": bad " + key);
    return static_cast<std::int64_t>(d);
}
inline bool boolField(const char* mod, const json::Value& v, const char* key,
                      const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isBool()) fail(mod, std::string(what) + ": bad " + key);
    return f->asBool();
}
inline std::string stringField(const char* mod, const json::Value& v,
                               const char* key, const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isString()) fail(mod, std::string(what) + ": bad " + key);
    return f->asString();
}
inline json::Value num(std::uint64_t x) {
    return json::Value(static_cast<double>(x));
}
inline json::Value num(std::int64_t x) {
    return json::Value(static_cast<double>(x));
}
inline json::Value strArray(const std::vector<std::string>& xs) {
    json::Value arr(json::Value::Array{});
    for (const auto& x : xs) arr.push(json::Value(x));
    return arr;
}
}  // namespace lumen::core26::detail
