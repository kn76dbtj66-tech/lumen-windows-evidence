#pragma once
// Minimal self-written JSON value/parser/serializer (no external deps).
// Supports null/bool/number(double)/string/array/object (insertion order kept).
#include <cstddef>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace lumen::core::json {

class Value {
public:
    using Array = std::vector<Value>;
    using Object = std::vector<std::pair<std::string, Value>>;

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : data_(b) {}
    Value(int n) : data_(static_cast<double>(n)) {}
    Value(long long n) : data_(static_cast<double>(n)) {}
    Value(double n) : data_(n) {}
    Value(const char* s) : data_(std::string(s)) {}
    Value(std::string s) : data_(std::move(s)) {}
    Value(Array a) : data_(std::move(a)) {}
    Value(Object o) : data_(std::move(o)) {}

    [[nodiscard]] bool isNull() const { return std::holds_alternative<std::nullptr_t>(data_); }
    [[nodiscard]] bool isBool() const { return std::holds_alternative<bool>(data_); }
    [[nodiscard]] bool isNumber() const { return std::holds_alternative<double>(data_); }
    [[nodiscard]] bool isString() const { return std::holds_alternative<std::string>(data_); }
    [[nodiscard]] bool isArray() const { return std::holds_alternative<Array>(data_); }
    [[nodiscard]] bool isObject() const { return std::holds_alternative<Object>(data_); }

    [[nodiscard]] bool asBool(bool fallback = false) const;
    [[nodiscard]] double asNumber(double fallback = 0.0) const;
    [[nodiscard]] int asInt(int fallback = 0) const;
    [[nodiscard]] std::string asString(const std::string& fallback = {}) const;
    [[nodiscard]] const Array& asArray() const;    // empty static if not array
    [[nodiscard]] const Object& asObject() const;  // empty static if not object
    Array& arrayRef();                             // converts to array if needed
    Object& objectRef();                           // converts to object if needed

    [[nodiscard]] const Value* find(const std::string& key) const; // nullptr if absent/not object
    void set(const std::string& key, Value v);                     // insert or replace
    void push(Value v);                                            // array append

    [[nodiscard]] std::string dump(bool pretty = false, int indent = 2) const;
    bool operator==(const Value& other) const { return data_ == other.data_; }

private:
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data_;
};

struct ParseResult {
    bool ok = false;
    Value value;
    std::string error;
    std::size_t errorOffset = 0;
};

ParseResult parse(const std::string& text);
std::string escape(const std::string& s); // quoted JSON string literal

} // namespace lumen::core::json
