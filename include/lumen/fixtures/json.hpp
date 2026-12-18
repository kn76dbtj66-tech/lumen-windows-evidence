#pragma once
// Minimal dependency-free JSON value, parser and serializer (RFC 8259 subset
// sufficient for Open Fixture Library files and LUMEN universal export).
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace lumen::fixtures::json {

class Value {
public:
    using Array = std::vector<Value>;
    using Object = std::vector<std::pair<std::string, Value>>; // insertion ordered
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;

    Value() : storage_(nullptr) {}
    Value(std::nullptr_t) : storage_(nullptr) {}
    Value(bool v) : storage_(v) {}
    Value(int v) : storage_(static_cast<double>(v)) {}
    Value(long v) : storage_(static_cast<double>(v)) {}
    Value(std::size_t v) : storage_(static_cast<double>(v)) {}
    Value(double v) : storage_(v) {}
    Value(const char* v) : storage_(std::string(v)) {}
    Value(std::string v) : storage_(std::move(v)) {}
    Value(Array v) : storage_(std::move(v)) {}
    Value(Object v) : storage_(std::move(v)) {}

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(storage_); }
    bool isBool() const { return std::holds_alternative<bool>(storage_); }
    bool isNumber() const { return std::holds_alternative<double>(storage_); }
    bool isString() const { return std::holds_alternative<std::string>(storage_); }
    bool isArray() const { return std::holds_alternative<Array>(storage_); }
    bool isObject() const { return std::holds_alternative<Object>(storage_); }

    bool asBool(bool fallback = false) const {
        return isBool() ? std::get<bool>(storage_) : fallback;
    }
    double asNumber(double fallback = 0.0) const {
        return isNumber() ? std::get<double>(storage_) : fallback;
    }
    std::optional<double> number() const {
        if (isNumber()) return std::get<double>(storage_);
        return std::nullopt;
    }
    const std::string& asString(const std::string& fallback = emptyString()) const {
        return isString() ? std::get<std::string>(storage_) : fallback;
    }
    std::optional<std::string> string() const {
        if (isString()) return std::get<std::string>(storage_);
        return std::nullopt;
    }
    const Array& asArray() const {
        static const Array empty;
        return isArray() ? std::get<Array>(storage_) : empty;
    }
    const Object& asObject() const {
        static const Object empty;
        return isObject() ? std::get<Object>(storage_) : empty;
    }
    const Value* find(const std::string& key) const {
        if (!isObject()) return nullptr;
        for (const auto& [k, v] : std::get<Object>(storage_))
            if (k == key) return &v;
        return nullptr;
    }
    bool contains(const std::string& key) const { return find(key) != nullptr; }
    void set(const std::string& key, Value value) {
        if (!isObject()) storage_ = Object{};
        auto& obj = std::get<Object>(storage_);
        for (auto& [k, v] : obj)
            if (k == key) { v = std::move(value); return; }
        obj.emplace_back(key, std::move(value));
    }
    void push(Value value) {
        if (!isArray()) storage_ = Array{};
        std::get<Array>(storage_).push_back(std::move(value));
    }
    bool operator==(const Value& other) const { return storage_ == other.storage_; }

private:
    static const std::string& emptyString() {
        static const std::string s;
        return s;
    }
    Storage storage_;
};

struct ParseResult {
    std::optional<Value> value;
    std::string error;      // empty on success
    std::size_t line = 0;   // 1-based, on error
    std::size_t column = 0; // 1-based, on error
    bool ok() const { return value.has_value(); }
};

// Strict parser: rejects trailing content, trailing commas, unescaped control
// characters, bad escapes and numbers with leading zeroes. Nesting is capped.
ParseResult parse(const std::string& text);

// Pretty (indent >= 0) or compact (indent < 0) serialization. Non-finite
// numbers serialize as null (JSON has no NaN/Infinity).
std::string stringify(const Value& value, int indent = 2);

} // namespace lumen::fixtures::json
