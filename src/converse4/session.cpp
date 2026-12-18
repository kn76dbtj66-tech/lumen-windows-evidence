#include "lumen/converse4/converse4.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace lumen::converse4 {

std::uint64_t fnv1a64(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower((unsigned char)c));
    return s;
}

std::string foldText(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { out += static_cast<char>(std::tolower(c)); ++i; continue; }
        // UTF-8 two-byte sequences for Latin-1 supplement letters.
        if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            unsigned cp = ((c & 0x1F) << 6) |
                          (static_cast<unsigned char>(s[i + 1]) & 0x3F);
            char mapped = 0;
            if ((cp >= 0xC0 && cp <= 0xC5) || (cp >= 0xE0 && cp <= 0xE5)) mapped = 'a';
            else if ((cp >= 0xC8 && cp <= 0xCB) || (cp >= 0xE8 && cp <= 0xEB)) mapped = 'e';
            else if ((cp >= 0xCC && cp <= 0xCF) || (cp >= 0xEC && cp <= 0xEF)) mapped = 'i';
            else if ((cp >= 0xD2 && cp <= 0xD6) || (cp >= 0xF2 && cp <= 0xF6)) mapped = 'o';
            else if ((cp >= 0xD9 && cp <= 0xDC) || (cp >= 0xF9 && cp <= 0xFC)) mapped = 'u';
            else if (cp == 0xC7 || cp == 0xE7) mapped = 'c';
            else if (cp == 0xD1 || cp == 0xF1) mapped = 'n';
            if (mapped) { out += mapped; i += 2; continue; }
        }
        out += s[i++];
    }
    return out;
}

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::string escapeField(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case ',': out += "\\,"; break;
            default: out += c;
        }
    }
    return out;
}

std::optional<std::string> unescapeField(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') { out += s[i]; continue; }
        if (++i >= s.size()) return std::nullopt;
        switch (s[i]) {
            case '\\': out += '\\'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case ',': out += ','; break;
            default: return std::nullopt;
        }
    }
    return out;
}

std::string redactPii(const std::string& s) {
    std::string out;
    std::size_t i = 0;
    auto isWord = [](char c) {
        return std::isalnum((unsigned char)c) || c == '.' || c == '_' ||
               c == '-' || c == '+' || c == '%';
    };
    while (i < s.size()) {
        // E-mail: word@word.word
        if (isWord(s[i])) {
            std::size_t j = i;
            while (j < s.size() && isWord(s[j])) ++j;
            if (j < s.size() && s[j] == '@' && j > i) {
                std::size_t k = j + 1;
                while (k < s.size() && (isWord(s[k]))) ++k;
                if (k > j + 1 && s.substr(j + 1, k - j - 1).find('.') !=
                                      std::string::npos) {
                    out += "[email]";
                    i = k;
                    continue;
                }
            }
        }
        // Digit runs with separators (phone / card / id): >=7 digits.
        if (std::isdigit((unsigned char)s[i]) ||
            (s[i] == '+' && i + 1 < s.size() &&
             std::isdigit((unsigned char)s[i + 1]))) {
            std::size_t j = i;
            int digits = 0;
            while (j < s.size() &&
                   (std::isdigit((unsigned char)s[j]) || s[j] == ' ' ||
                    s[j] == '-' || s[j] == '.' || s[j] == '/' ||
                    (j == i && s[j] == '+'))) {
                if (std::isdigit((unsigned char)s[j])) ++digits;
                ++j;
            }
            std::size_t end = j;
            while (end > i && !std::isdigit((unsigned char)s[end - 1])) --end;
            if (digits >= 7) {
                out += "[number]";
                i = end;
                continue;
            }
            out.append(s, i, end - i);
            i = end;
            continue;
        }
        out += s[i++];
    }
    return out;
}

const char* roleName(Role r) {
    switch (r) {
        case Role::User: return "user";
        case Role::Assistant: return "assistant";
        case Role::System: return "system";
    }
    return "user";
}

std::uint64_t Session::addTurn(TurnRecord t) {
    t.id = nextId_++;
    if (t.text.size() > kMaxTextChars) t.text.resize(kMaxTextChars);
    if (t.confidence > 1.0) t.confidence = 1.0;
    if (t.confidence < 0.0 && t.confidence != -1.0) t.confidence = 0.0;
    std::uint64_t id = t.id;
    turns_.push_back(std::move(t));
    if (turns_.size() > kMaxTurns)
        turns_.erase(turns_.begin(),
                     turns_.begin() + (turns_.size() - kMaxTurns));
    return id;
}

std::uint64_t Session::addTurn(Role role, std::string text,
                               std::int64_t timestamp) {
    TurnRecord t;
    t.role = role;
    t.text = std::move(text);
    t.timestamp = timestamp;
    return addTurn(std::move(t));
}

std::optional<TurnRecord> Session::last(Role role) const {
    for (auto it = turns_.rbegin(); it != turns_.rend(); ++it)
        if (it->role == role) return *it;
    return std::nullopt;
}

std::vector<TurnRecord> Session::byTag(const std::string& tag) const {
    std::vector<TurnRecord> out;
    for (const auto& t : turns_)
        if (std::find(t.tags.begin(), t.tags.end(), tag) != t.tags.end())
            out.push_back(t);
    return out;
}

std::vector<TurnRecord> Session::search(const std::string& needle) const {
    std::vector<TurnRecord> out;
    std::string n = foldText(needle);
    if (n.empty()) return out;
    for (const auto& t : turns_)
        if (foldText(t.text).find(n) != std::string::npos) out.push_back(t);
    return out;
}

void Session::clear() { turns_.clear(); nextId_ = 1; }

namespace {
std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> f;
    std::size_t p = 0;
    while (true) {
        std::size_t q = line.find('\t', p);
        if (q == std::string::npos) { f.push_back(line.substr(p)); break; }
        f.push_back(line.substr(p, q - p));
        p = q + 1;
    }
    return f;
}
std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> lines;
    std::size_t p = 0;
    while (p < s.size()) {
        std::size_t q = s.find('\n', p);
        if (q == std::string::npos) { lines.push_back(s.substr(p)); break; }
        lines.push_back(s.substr(p, q - p));
        p = q + 1;
    }
    return lines;
}
bool parseI64(const std::string& s, std::int64_t& v) {
    try { std::size_t u = 0; v = std::stoll(s, &u); return u == s.size(); }
    catch (...) { return false; }
}
}  // namespace

std::string Session::serialize() const {
    std::string out = "LUMEN-CONVERSE4-SESSION v1\n";
    char buf[64];
    for (const auto& t : turns_) {
        long long confMilli =
            t.confidence < 0 ? -1 : (long long)(t.confidence * 1000 + 0.5);
        std::snprintf(buf, sizeof buf, "turn\t%llu\t%s\t%lld\t%lld\t",
                      (unsigned long long)t.id, roleName(t.role),
                      (long long)t.timestamp, confMilli);
        out += buf;
        out += escapeField(t.intent);
        out += '\t';
        for (std::size_t i = 0; i < t.tags.size(); ++i) {
            if (i) out += ',';
            out += escapeField(t.tags[i]);
        }
        out += '\t';
        out += escapeField(t.text);
        out += '\n';
    }
    std::snprintf(buf, sizeof buf, "checksum\t%016llx\n",
                  (unsigned long long)fnv1a64(out));
    out += buf;
    return out;
}

std::optional<Session> Session::deserialize(const std::string& data,
                                            std::string* error) {
    auto fail = [&](const char* e) -> std::optional<Session> {
        if (error) *error = e;
        return std::nullopt;
    };
    auto lines = splitLines(data);
    if (lines.size() < 2 || lines[0] != "LUMEN-CONVERSE4-SESSION v1")
        return fail("bad header");
    // Verify checksum over everything before the checksum line.
    std::size_t ckPos = data.rfind("checksum\t");
    if (ckPos == std::string::npos) return fail("missing checksum");
    std::string payload = data.substr(0, ckPos);
    char expect[32];
    std::snprintf(expect, sizeof expect, "%016llx",
                  (unsigned long long)fnv1a64(payload));
    std::string given = trim(data.substr(ckPos + 9));
    if (given != expect) return fail("checksum mismatch");

    Session s;
    std::uint64_t maxId = 0;
    for (std::size_t li = 1; li + 1 < lines.size(); ++li) {
        auto f = splitTabs(lines[li]);
        if (f.size() != 8 || f[0] != "turn") return fail("malformed turn");
        TurnRecord t;
        std::int64_t id = 0, ts = 0, conf = -1;
        if (!parseI64(f[1], id) || id <= 0 || !parseI64(f[3], ts) ||
            !parseI64(f[4], conf))
            return fail("malformed numbers");
        t.id = (std::uint64_t)id;
        t.timestamp = ts;
        t.confidence = conf < 0 ? -1.0 : conf / 1000.0;
        if (f[2] == "user") t.role = Role::User;
        else if (f[2] == "assistant") t.role = Role::Assistant;
        else if (f[2] == "system") t.role = Role::System;
        else return fail("bad role");
        auto intent = unescapeField(f[5]);
        auto text = unescapeField(f[7]);
        if (!intent || !text) return fail("bad escape");
        t.intent = *intent;
        t.text = *text;
        if (!f[6].empty()) {
            std::size_t p = 0;
            while (true) {
                // split on unescaped commas
                std::size_t q = p;
                while (q < f[6].size() &&
                       !(f[6][q] == ',' &&
                         (q == 0 || f[6][q - 1] != '\\')))
                    ++q;
                auto tag = unescapeField(f[6].substr(p, q - p));
                if (!tag) return fail("bad tag escape");
                t.tags.push_back(*tag);
                if (q >= f[6].size()) break;
                p = q + 1;
            }
        }
        maxId = std::max(maxId, t.id);
        s.turns_.push_back(std::move(t));
        if (s.turns_.size() > kMaxTurns) return fail("too many turns");
    }
    s.nextId_ = maxId + 1;
    return s;
}

std::string Session::exportRedacted() const {
    std::string out;
    for (const auto& t : turns_) {
        out += roleName(t.role);
        out += ": ";
        out += redactPii(t.text);
        out += '\n';
    }
    return out;
}

}  // namespace lumen::converse4
