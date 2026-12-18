#include "lumen/reliability/show_repair.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <utility>
#include <variant>

namespace lumen::reliability {
namespace {

// Minimal JSON value with insertion-ordered objects (repair-local).
struct Value {
    using Array = std::vector<Value>;
    using Object = std::vector<std::pair<std::string, Value>>;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> d;
    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : d(b) {}
    Value(double n) : d(n) {}
    Value(std::string s) : d(std::move(s)) {}
    Value(Array a) : d(std::move(a)) {}
    Value(Object o) : d(std::move(o)) {}
    bool isObject() const { return std::holds_alternative<Object>(d); }
    bool isArray() const { return std::holds_alternative<Array>(d); }
    bool isNumber() const { return std::holds_alternative<double>(d); }
    bool isString() const { return std::holds_alternative<std::string>(d); }
    Object& obj() { return std::get<Object>(d); }
    Array& arr() { return std::get<Array>(d); }
    const Object& obj() const { return std::get<Object>(d); }
    const Array& arr() const { return std::get<Array>(d); }
    Value* find(const std::string& k) {
        if (!isObject()) return nullptr;
        for (auto& [key, v] : obj()) if (key == k) return &v;
        return nullptr;
    }
    void set(const std::string& k, Value v) {
        if (auto* p = find(k)) { *p = std::move(v); return; }
        obj().emplace_back(k, std::move(v));
    }
};

struct Parser {
    std::string s;
    std::size_t pos = 0;
    std::vector<RepairIssue> issues;
    std::set<std::string> reported; // dedupe noisy codes
    bool failed = false;

    void issue(Severity sev, const std::string& code, const std::string& msg,
               const std::string& action, bool once = false) {
        if (once && !reported.insert(code).second) return;
        issues.push_back({sev, code, msg, action});
    }
    char peek() const { return pos < s.size() ? s[pos] : '\0'; }
    void skipWs() {
        while (pos < s.size() && std::isspace((unsigned char)s[pos])) ++pos;
    }
    bool consume(char c) {
        skipWs();
        if (peek() == c) { ++pos; return true; }
        return false;
    }
    bool word(const char* w) {
        skipWs();
        const std::size_t n = std::string(w).size();
        if (s.compare(pos, n, w) == 0) { pos += n; return true; }
        return false;
    }

    std::string parseString() {
        const char quote = s[pos++]; // ' or "
        if (quote == '\'')
            issue(Severity::Warning, "single-quotes", "single-quoted string",
                  "converted to double-quoted JSON string", true);
        std::string out;
        while (pos < s.size()) {
            const char c = s[pos++];
            if (c == quote) return out;
            if (c == '\\' && pos < s.size()) {
                const char e = s[pos++];
                switch (e) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'u': {
                        unsigned cp = 0;
                        for (int i = 0; i < 4 && pos < s.size() &&
                             std::isxdigit((unsigned char)s[pos]); ++i) {
                            cp = cp * 16 + (std::isdigit((unsigned char)s[pos])
                                ? s[pos] - '0'
                                : (std::tolower((unsigned char)s[pos]) - 'a' + 10));
                            ++pos;
                        }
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
                    default: out += e; break; // \" \\ \/ and anything else
                }
                continue;
            }
            if ((unsigned char)c < 0x20) {
                issue(Severity::Warning, "control-char",
                      "raw control character inside string",
                      "replaced with space", true);
                out += ' ';
                continue;
            }
            out += c;
        }
        issue(Severity::Error, "truncated", "unterminated string (file cut off?)",
              "closed string at end of file");
        return out;
    }

    Value parseValue() {
        skipWs();
        const char c = peek();
        if (c == '\0') {
            issue(Severity::Error, "truncated", "unexpected end of file",
                  "substituted null");
            return Value(nullptr);
        }
        if (c == '{') return parseObject();
        if (c == '[') return parseArray();
        if (c == '"' || c == '\'') return Value(parseString());
        if (word("true")) return Value(true);
        if (word("false")) return Value(false);
        if (word("null") || word("undefined")) return Value(nullptr);
        if (word("NaN") || word("Infinity") || word("-Infinity")) {
            issue(Severity::Warning, "non-finite", "NaN/Infinity literal",
                  "replaced with 0");
            return Value(0.0);
        }
        // Number (tolerate leading + and bare .5)
        const std::size_t start = pos;
        if (peek() == '+' || peek() == '-') ++pos;
        bool any = false;
        while (pos < s.size() &&
               (std::isdigit((unsigned char)s[pos]) || s[pos] == '.' ||
                s[pos] == 'e' || s[pos] == 'E' ||
                ((s[pos] == '+' || s[pos] == '-') && pos > start &&
                 (s[pos - 1] == 'e' || s[pos - 1] == 'E')))) {
            if (std::isdigit((unsigned char)s[pos])) any = true;
            ++pos;
        }
        if (any) {
            try { return Value(std::stod(s.substr(start, pos - start))); }
            catch (...) { /* fall through */ }
        }
        // Bare identifier as string value (hand-edited files).
        if (std::isalpha((unsigned char)c) || c == '_') {
            const std::size_t b = pos;
            while (pos < s.size() &&
                   (std::isalnum((unsigned char)s[pos]) || s[pos] == '_' ||
                    s[pos] == '-' || s[pos] == '.')) ++pos;
            issue(Severity::Warning, "bare-word", "unquoted string value",
                  "quoted it", true);
            return Value(s.substr(b, pos - b));
        }
        issue(Severity::Error, "unexpected-char",
              std::string("unexpected character '") + c + "'", "skipped it");
        ++pos;
        failed = false; // recovered by skipping
        return Value(nullptr);
    }

    Value parseObject() {
        ++pos; // {
        Value::Object obj;
        bool afterComma = false;
        while (true) {
            skipWs();
            if (peek() == '\0') {
                issue(Severity::Error, "truncated",
                      "unterminated object (file cut off?)", "closed object");
                break;
            }
            if (peek() == '}') {
                if (afterComma)
                    issue(Severity::Warning, "trailing-comma",
                          "trailing comma in object", "removed it", true);
                ++pos;
                break;
            }
            std::string key;
            if (peek() == '"' || peek() == '\'') key = parseString();
            else if (std::isalpha((unsigned char)peek()) || peek() == '_') {
                const std::size_t b = pos;
                while (pos < s.size() &&
                       (std::isalnum((unsigned char)s[pos]) || s[pos] == '_' ||
                        s[pos] == '-')) ++pos;
                key = s.substr(b, pos - b);
                issue(Severity::Warning, "unquoted-key", "unquoted object key",
                      "quoted it", true);
            } else {
                issue(Severity::Error, "unexpected-char",
                      "expected object key", "skipped character");
                ++pos;
                continue;
            }
            if (!consume(':'))
                issue(Severity::Warning, "missing-colon",
                      "missing ':' after key '" + key + "'", "inserted it");
            Value v = parseValue();
            bool dup = false;
            for (auto& [k, existing] : obj)
                if (k == key) { existing = v; dup = true; }
            if (dup)
                issue(Severity::Warning, "duplicate-key",
                      "duplicate key '" + key + "'", "kept last value");
            else obj.emplace_back(key, std::move(v));
            afterComma = consume(',');
            if (!afterComma) {
                skipWs();
                if (peek() != '}' && peek() != '\0')
                    issue(Severity::Warning, "missing-comma",
                          "missing comma in object", "inserted it", true);
            }
        }
        return Value(std::move(obj));
    }

    Value parseArray() {
        ++pos; // [
        Value::Array arr;
        bool afterComma = false;
        while (true) {
            skipWs();
            if (peek() == '\0') {
                issue(Severity::Error, "truncated",
                      "unterminated array (file cut off?)", "closed array");
                break;
            }
            if (peek() == ']') {
                if (afterComma)
                    issue(Severity::Warning, "trailing-comma",
                          "trailing comma in array", "removed it", true);
                ++pos;
                break;
            }
            arr.push_back(parseValue());
            afterComma = consume(',');
            if (!afterComma) {
                skipWs();
                if (peek() != ']' && peek() != '\0')
                    issue(Severity::Warning, "missing-comma",
                          "missing comma in array", "inserted it", true);
            }
        }
        return Value(std::move(arr));
    }
};

std::string dump(const Value& v, int indent) {
    const std::string pad(indent, ' '), pad2(indent + 2, ' ');
    if (std::holds_alternative<std::nullptr_t>(v.d)) return "null";
    if (auto* b = std::get_if<bool>(&v.d)) return *b ? "true" : "false";
    if (auto* n = std::get_if<double>(&v.d)) {
        if (!std::isfinite(*n)) return "0";
        if (*n == std::floor(*n) && std::abs(*n) < 1e15)
            return std::to_string(static_cast<long long>(*n));
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.10g", *n);
        return buf;
    }
    if (auto* str = std::get_if<std::string>(&v.d)) return jsonEscape(*str);
    if (v.isArray()) {
        if (v.arr().empty()) return "[]";
        std::string out = "[\n";
        for (std::size_t i = 0; i < v.arr().size(); ++i) {
            out += pad2 + dump(v.arr()[i], indent + 2);
            out += i + 1 < v.arr().size() ? ",\n" : "\n";
        }
        return out + pad + "]";
    }
    if (v.obj().empty()) return "{}";
    std::string out = "{\n";
    for (std::size_t i = 0; i < v.obj().size(); ++i) {
        out += pad2 + jsonEscape(v.obj()[i].first) + ": " +
               dump(v.obj()[i].second, indent + 2);
        out += i + 1 < v.obj().size() ? ",\n" : "\n";
    }
    return out + pad + "}";
}

double clampNum(Value& v, double lo, double hi, const std::string& what,
                std::vector<RepairIssue>& issues) {
    double n = std::get<double>(v.d);
    const double c = std::clamp(n, lo, hi);
    if (c != n) {
        issues.push_back({Severity::Warning, "out-of-range",
                          what + " = " + std::to_string(static_cast<long long>(n)) +
                              " outside [" + std::to_string((long long)lo) +
                              ".." + std::to_string((long long)hi) + "]",
                          "clamped to " + std::to_string((long long)c)});
        v = Value(c);
    }
    return c;
}

void semanticFix(Value& root, const RepairOptions& opt,
                 std::vector<RepairIssue>& issues) {
    auto need = [&](const char* key, Value def, const char* what) {
        if (!root.find(key)) {
            if (opt.fillDefaults) {
                root.set(key, std::move(def));
                issues.push_back({Severity::Warning, "missing-field",
                                  std::string("missing '") + key + "'",
                                  std::string("filled default ") + what});
            } else {
                issues.push_back({Severity::Warning, "missing-field",
                                  std::string("missing '") + key + "'", ""});
            }
        }
    };
    need("name", Value(std::string("Recovered Show")), "name");
    need("version", Value(1.0), "version");
    need("fixtures", Value(Value::Array{}), "empty fixtures");
    need("cues", Value(Value::Array{}), "empty cues");

    if (Value* name = root.find("name"); name && !name->isString()) {
        issues.push_back({Severity::Warning, "wrong-type", "'name' is not a string",
                          "replaced with default"});
        *name = Value(std::string("Recovered Show"));
    }
    for (const char* key : {"fixtures", "cues"})
        if (Value* v = root.find(key); v && !v->isArray()) {
            issues.push_back({Severity::Error, "wrong-type",
                              std::string("'") + key + "' is not an array",
                              "replaced with empty array (original lost)"});
            *v = Value(Value::Array{});
        }

    if (Value* fixtures = root.find("fixtures"); fixtures && fixtures->isArray()) {
        std::set<long long> usedIds;
        long long nextId = 1;
        for (auto& f : fixtures->arr()) {
            if (!f.isObject()) {
                issues.push_back({Severity::Error, "wrong-type",
                                  "fixture entry is not an object",
                                  "replaced with empty fixture"});
                f = Value(Value::Object{});
            }
            Value* id = f.find("id");
            const long long idVal =
                id && id->isNumber() ? static_cast<long long>(std::get<double>(id->d)) : 0;
            if (idVal <= 0 || usedIds.count(idVal)) {
                while (usedIds.count(nextId)) ++nextId;
                if (opt.renumberDuplicateIds) {
                    issues.push_back({Severity::Warning,
                                      idVal <= 0 ? "missing-id" : "dup-id",
                                      "fixture id " + std::to_string(idVal) +
                                          (idVal <= 0 ? " missing/invalid" : " duplicated"),
                                      "renumbered to " + std::to_string(nextId)});
                    f.set("id", Value(static_cast<double>(nextId)));
                    usedIds.insert(nextId);
                } else if (idVal > 0) usedIds.insert(idVal);
            } else usedIds.insert(idVal);
            if (opt.clampRanges) {
                if (Value* u = f.find("universe"); u && u->isNumber())
                    clampNum(*u, 1, opt.maxUniverse, "fixture universe", issues);
                if (Value* a = f.find("address"); a && a->isNumber())
                    clampNum(*a, 1, 512, "fixture address", issues);
                for (const char* key : {"values", "dmx", "channels"})
                    if (Value* vals = f.find(key); vals && vals->isArray())
                        for (auto& ch : vals->arr())
                            if (ch.isNumber())
                                clampNum(ch, 0, 255, "channel value", issues);
            }
        }
    }
    if (opt.clampRanges)
        if (Value* cues = root.find("cues"); cues && cues->isArray())
            for (auto& cue : cues->arr())
                if (cue.isObject())
                    for (const char* key : {"fade", "fadeIn", "fadeOut", "delay"})
                        if (Value* v = cue.find(key); v && v->isNumber())
                            clampNum(*v, 0, 86400, std::string("cue ") + key, issues);
}

RepairResult runRepair(const std::string& text, const RepairOptions& opt,
                       bool produceOutput) {
    RepairResult r;
    Parser p;
    p.s = text;
    if (p.s.size() >= 3 && (unsigned char)p.s[0] == 0xEF &&
        (unsigned char)p.s[1] == 0xBB && (unsigned char)p.s[2] == 0xBF) {
        p.pos = 3;
        p.issue(Severity::Info, "bom", "UTF-8 BOM present", "stripped it");
    }
    p.skipWs();
    if (p.peek() == '\0') {
        r.error = "empty show file: nothing to recover";
        r.issues = p.issues;
        return r;
    }
    Value root = p.parseValue();
    p.skipWs();
    if (p.pos < p.s.size())
        p.issue(Severity::Warning, "trailing-garbage",
                std::to_string(p.s.size() - p.pos) +
                    " bytes after end of show object",
                "discarded trailing garbage");
    r.issues = p.issues;
    if (!root.isObject()) {
        r.error = "root is not a show object: nothing recoverable";
        return r;
    }
    semanticFix(root, opt, r.issues);
    r.ok = true;
    if (produceOutput) {
        r.repairedText = dump(root, 0) + "\n";
        r.changed = trim(r.repairedText) != trim(text) || !r.issues.empty();
    } else {
        r.changed = !r.issues.empty();
        for (auto& i : r.issues) i.action.clear(); // analyze: report only
    }
    return r;
}

} // namespace

int RepairResult::count(Severity s) const {
    int n = 0;
    for (const auto& i : issues) if (i.severity == s) ++n;
    return n;
}

RepairResult analyzeShow(const std::string& text) {
    return runRepair(text, RepairOptions{}, false);
}
RepairResult repairShow(const std::string& text, const RepairOptions& options) {
    return runRepair(text, options, true);
}
RepairResult repairShowFile(const std::string& inPath,
                            const std::string& outPath,
                            const RepairOptions& options) {
    RepairResult r;
    if (inPath == outPath) {
        r.error = "refusing to overwrite the original show file";
        return r;
    }
    std::string text;
    if (auto rr = readFile(inPath, text); !rr) { r.error = rr.error; return r; }
    r = repairShow(text, options);
    if (!r.ok) return r;
    if (auto rr = atomicWriteFile(outPath, r.repairedText); !rr) {
        r.ok = false;
        r.error = rr.error;
    }
    return r;
}

} // namespace lumen::reliability
