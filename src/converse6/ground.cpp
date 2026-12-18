// converse6: utils + common-ground proposition ledger.
#include "lumen/converse6/converse6.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace lumen::converse6 {

std::uint64_t fnv1a64(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

std::string foldText(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        // UTF-8 two-byte Latin-1 supplement: à..ÿ -> base letter.
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char d = static_cast<unsigned char>(s[i + 1]);
            char base = 0;
            if ((d >= 0xA0 && d <= 0xA5) || (d >= 0x80 && d <= 0x85)) base = 'a';
            else if (d == 0xA7 || d == 0x87) base = 'c';
            else if ((d >= 0xA8 && d <= 0xAB) || (d >= 0x88 && d <= 0x8B)) base = 'e';
            else if ((d >= 0xAC && d <= 0xAF) || (d >= 0x8C && d <= 0x8F)) base = 'i';
            else if (d == 0xB1 || d == 0x91) base = 'n';
            else if ((d >= 0xB2 && d <= 0xB6) || (d >= 0x92 && d <= 0x96)) base = 'o';
            else if ((d >= 0xB9 && d <= 0xBC) || (d >= 0x99 && d <= 0x9C)) base = 'u';
            else if (d == 0xBD || d == 0xBF || d == 0x9D) base = 'y';
            if (base) { out += base; i += 2; continue; }
        }
        out += static_cast<char>(std::tolower(c));
        ++i;
    }
    return out;
}

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> splitWords(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!cur.empty()) { out.push_back(cur); cur.clear(); }
        } else cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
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

double clamp01(double v) {
    if (!(v >= 0.0)) return 0.0;  // also NaN
    return v > 1.0 ? 1.0 : v;
}

// ---------------------------------------------------------- common ground
const char* propStateName(PropState s) {
    switch (s) {
        case PropState::Proposed: return "proposed";
        case PropState::Accepted: return "accepted";
        case PropState::Rejected: return "rejected";
        case PropState::Contested: return "contested";
        case PropState::Retracted: return "retracted";
        case PropState::Expired: return "expired";
    }
    return "unknown";
}

namespace {
bool active(PropState s) {
    return s == PropState::Proposed || s == PropState::Accepted ||
           s == PropState::Contested;
}
std::optional<PropState> stateFromName(const std::string& n) {
    for (auto s : {PropState::Proposed, PropState::Accepted,
                   PropState::Rejected, PropState::Contested,
                   PropState::Retracted, PropState::Expired})
        if (n == propStateName(s)) return s;
    return std::nullopt;
}
std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    std::size_t start = 0;
    for (;;) {
        auto pos = line.find('\t', start);
        out.push_back(line.substr(start, pos == std::string::npos
                                             ? std::string::npos
                                             : pos - start));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return out;
}
}  // namespace

Proposition* CommonGround::find(const std::string& id) {
    for (auto& p : props_) if (p.id == id) return &p;
    return nullptr;
}

ProposeResult CommonGround::propose(Proposition p) {
    if (p.id.empty() || p.key.empty() || trim(p.value).empty())
        return ProposeResult::Invalid;
    if (find(p.id)) return ProposeResult::DuplicateId;
    if (props_.size() >= kMaxProps) return ProposeResult::Invalid;
    p.confidence = clamp01(p.confidence);
    p.state = PropState::Proposed;
    bool conflict = false;
    for (auto& e : props_) {
        if (e.key != p.key || !active(e.state)) continue;
        if (foldText(trim(e.value)) == foldText(trim(p.value))) {
            e.confidence = std::max(e.confidence, p.confidence);
            audit_.push_back("reinforce " + e.id + " by " + p.source);
            return ProposeResult::Reinforced;
        }
        conflict = true;
    }
    if (conflict) {
        for (auto& e : props_)
            if (e.key == p.key && active(e.state))
                e.state = PropState::Contested;
        p.state = PropState::Contested;
    }
    audit_.push_back(std::string(conflict ? "contest " : "propose ") +
                     p.id + " " + p.key + "=" + p.value + " by " + p.source);
    props_.push_back(std::move(p));
    return conflict ? ProposeResult::ConflictContested
                    : ProposeResult::Added;
}

bool CommonGround::accept(const std::string& id, const std::string& by) {
    auto* p = find(id);
    if (!p || p->state != PropState::Proposed) return false;
    p->state = PropState::Accepted;
    audit_.push_back("accept " + id + " by " + by);
    return true;
}

bool CommonGround::reject(const std::string& id, const std::string& by) {
    auto* p = find(id);
    if (!p || !active(p->state)) return false;
    std::string key = p->key;
    p->state = PropState::Rejected;
    audit_.push_back("reject " + id + " by " + by);
    // If exactly one contested prop remains for the key, it is no
    // longer contested: demote it back to Proposed for a fresh accept.
    std::vector<Proposition*> left;
    for (auto& e : props_)
        if (e.key == key && e.state == PropState::Contested) left.push_back(&e);
    if (left.size() == 1) left[0]->state = PropState::Proposed;
    return true;
}

bool CommonGround::retract(const std::string& id, const std::string& by) {
    auto* p = find(id);
    if (!p || !active(p->state) || p->source != by) return false;
    p->state = PropState::Retracted;
    audit_.push_back("retract " + id + " by " + by);
    return true;
}

bool CommonGround::resolve(const std::string& key,
                           const std::string& winningId,
                           const std::string& by) {
    auto* w = find(winningId);
    if (!w || w->key != key || !active(w->state)) return false;
    for (auto& e : props_) {
        if (e.key != key || !active(e.state)) continue;
        e.state = (&e == w) ? PropState::Accepted : PropState::Rejected;
    }
    audit_.push_back("resolve " + key + " -> " + winningId + " by " + by);
    return true;
}

std::optional<Proposition> CommonGround::agreed(const std::string& key,
                                                std::int64_t now) const {
    for (const auto& p : props_) {
        if (p.key != key || p.state != PropState::Accepted) continue;
        if (p.expiresAt != 0 && now >= p.expiresAt) continue;
        return p;
    }
    return std::nullopt;
}

std::vector<std::string> CommonGround::contestedKeys() const {
    std::vector<std::string> out;
    for (const auto& p : props_)
        if (p.state == PropState::Contested &&
            std::find(out.begin(), out.end(), p.key) == out.end())
            out.push_back(p.key);
    return out;
}

std::vector<Proposition> CommonGround::pending() const {
    std::vector<Proposition> out;
    for (const auto& p : props_)
        if (p.state == PropState::Proposed) out.push_back(p);
    return out;
}

std::size_t CommonGround::expire(std::int64_t now) {
    std::size_t n = 0;
    for (auto& p : props_) {
        if (active(p.state) && p.expiresAt != 0 && now >= p.expiresAt) {
            p.state = PropState::Expired;
            ++n;
        }
    }
    if (n) audit_.push_back("expire " + std::to_string(n));
    return n;
}

std::string CommonGround::serialize() const {
    std::string body = "LUMEN-CG6 1\n";
    for (const auto& p : props_) {
        char num[96];
        std::snprintf(num, sizeof num, "\t%.4f\t%lld\t%lld",
                      p.confidence, (long long)p.proposedAt,
                      (long long)p.expiresAt);
        body += escapeField(p.id) + "\t" + escapeField(p.key) + "\t" +
                escapeField(p.value) + "\t" + escapeField(p.source) +
                "\t" + propStateName(p.state) + num + "\n";
    }
    char sum[32];
    std::snprintf(sum, sizeof sum, "checksum %016llx\n",
                  (unsigned long long)fnv1a64(body));
    return body + sum;
}

std::optional<CommonGround> CommonGround::deserialize(
    const std::string& data, std::string* error) {
    auto fail = [&](const char* why) -> std::optional<CommonGround> {
        if (error) *error = why;
        return std::nullopt;
    };
    auto cut = data.rfind("checksum ");
    if (cut == std::string::npos) return fail("missing checksum");
    std::string body = data.substr(0, cut);
    unsigned long long given = 0;
    if (std::sscanf(data.c_str() + cut, "checksum %llx", &given) != 1)
        return fail("bad checksum line");
    if (given != fnv1a64(body)) return fail("checksum mismatch");
    CommonGround cg;
    std::size_t start = 0;
    bool header = true;
    while (start < body.size()) {
        auto nl = body.find('\n', start);
        std::string line = body.substr(
            start, nl == std::string::npos ? std::string::npos : nl - start);
        start = (nl == std::string::npos) ? body.size() : nl + 1;
        if (header) {
            header = false;
            if (line != "LUMEN-CG6 1") return fail("bad header");
            continue;
        }
        if (line.empty()) continue;
        auto f = splitTabs(line);
        if (f.size() != 8) return fail("bad field count");
        Proposition p;
        auto id = unescapeField(f[0]), key = unescapeField(f[1]),
             val = unescapeField(f[2]), src = unescapeField(f[3]);
        auto st = stateFromName(f[4]);
        if (!id || !key || !val || !src || !st) return fail("bad field");
        p.id = *id; p.key = *key; p.value = *val; p.source = *src;
        p.state = *st;
        try {
            p.confidence = clamp01(std::stod(f[5]));
            p.proposedAt = std::stoll(f[6]);
            p.expiresAt = std::stoll(f[7]);
        } catch (...) { return fail("bad number"); }
        if (cg.props_.size() >= kMaxProps) return fail("too many");
        if (cg.find(p.id)) return fail("duplicate id");
        cg.props_.push_back(std::move(p));
    }
    if (header) return fail("empty");
    return cg;
}

}  // namespace lumen::converse6
