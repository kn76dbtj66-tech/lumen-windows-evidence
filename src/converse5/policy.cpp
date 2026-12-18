// converse5: utils, confirmation policy/gate, consent ledger.
#include "lumen/converse5/converse5.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace lumen::converse5 {

// ---------------------------------------------------------------- utils
std::uint64_t fnv1a64(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}

std::string foldText(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            out += static_cast<char>(std::tolower(c));
            ++i;
            continue;
        }
        if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            unsigned cp = ((c & 0x1F) << 6) |
                          (static_cast<unsigned char>(s[i + 1]) & 0x3F);
            char mapped = 0;
            if ((cp >= 0xC0 && cp <= 0xC5) || (cp >= 0xE0 && cp <= 0xE5))
                mapped = 'a';
            else if ((cp >= 0xC8 && cp <= 0xCB) || (cp >= 0xE8 && cp <= 0xEB))
                mapped = 'e';
            else if ((cp >= 0xCC && cp <= 0xCF) || (cp >= 0xEC && cp <= 0xEF))
                mapped = 'i';
            else if ((cp >= 0xD2 && cp <= 0xD6) || (cp >= 0xF2 && cp <= 0xF6))
                mapped = 'o';
            else if ((cp >= 0xD9 && cp <= 0xDC) || (cp >= 0xF9 && cp <= 0xFC))
                mapped = 'u';
            else if (cp == 0xC7 || cp == 0xE7)
                mapped = 'c';
            else if (cp == 0xD1 || cp == 0xF1)
                mapped = 'n';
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

bool containsPhrase(const std::string& hay, const std::string& phrase) {
    if (phrase.empty() || phrase.size() > hay.size()) return false;
    auto boundary = [](char c) {
        return !std::isalnum((unsigned char)c) && c != '\'';
    };
    for (std::size_t pos = hay.find(phrase); pos != std::string::npos;
         pos = hay.find(phrase, pos + 1)) {
        bool leftOk = pos == 0 || boundary(hay[pos - 1]);
        std::size_t end = pos + phrase.size();
        bool rightOk = end >= hay.size() || boundary(hay[end]);
        if (leftOk && rightOk) return true;
    }
    return false;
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
        if (i + 1 >= s.size()) return std::nullopt;
        switch (s[++i]) {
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

std::vector<std::string> splitWords(const std::string& folded) {
    std::vector<std::string> words;
    std::string cur;
    for (char c : folded) {
        if (std::isalnum((unsigned char)c) || c == '\'')
            cur += c;
        else if (!cur.empty()) {
            words.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) words.push_back(cur);
    return words;
}

namespace {
// Split on unescaped tabs; fields stay escaped for unescapeField.
std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\\' && i + 1 < line.size()) {
            cur += line[i];
            cur += line[++i];
        } else if (line[i] == '\t') {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += line[i];
        }
    }
    out.push_back(cur);
    return out;
}

std::vector<std::string> splitLines(const std::string& data) {
    std::vector<std::string> lines;
    std::string cur;
    for (char c : data) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

std::string withChecksum(const std::string& body) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "checksum\t%016llx\n",
                  (unsigned long long)fnv1a64(body));
    return body + buf;
}

// Verify trailing checksum line; returns body without it.
std::optional<std::string> stripChecksum(const std::string& data,
                                         std::string* error) {
    auto lines = splitLines(data);
    if (lines.size() < 2 || lines.back().rfind("checksum\t", 0) != 0) {
        if (error) *error = "missing checksum";
        return std::nullopt;
    }
    std::string body;
    for (std::size_t i = 0; i + 1 < lines.size(); ++i) body += lines[i] + "\n";
    char buf[32];
    std::snprintf(buf, sizeof buf, "checksum\t%016llx",
                  (unsigned long long)fnv1a64(body));
    if (lines.back() != buf) {
        if (error) *error = "checksum mismatch";
        return std::nullopt;
    }
    return body;
}
}  // namespace

// -------------------------------------------------- confirmation policy
const char* riskTierName(RiskTier r) {
    switch (r) {
        case RiskTier::Info: return "info";
        case RiskTier::Reversible: return "reversible";
        case RiskTier::Consequential: return "consequential";
        case RiskTier::SafetyCritical: return "safety-critical";
    }
    return "unknown";
}

const char* confirmDecisionName(ConfirmDecision d) {
    switch (d) {
        case ConfirmDecision::Allow: return "allow";
        case ConfirmDecision::ConfirmOnce: return "confirm-once";
        case ConfirmDecision::ConfirmExplicit: return "confirm-explicit";
        case ConfirmDecision::Block: return "block";
    }
    return "unknown";
}

PolicyVerdict evaluateProposal(const ActionProposal& p) {
    double conf = std::clamp(p.confidence, 0.0, 1.0);
    if (p.risk == RiskTier::SafetyCritical)
        return {ConfirmDecision::Block,
                "safety-critical actions are blocked in demo mode"};
    if (p.risk == RiskTier::Info)
        return {ConfirmDecision::Allow, "informational, no state change"};

    int level = 0;  // 0 allow, 1 confirm-once, 2 confirm-explicit
    std::string why;
    if (p.risk == RiskTier::Consequential) {
        level = 1;
        why = "consequential change";
        if (p.irreversible) { level = 2; why += ", irreversible"; }
        if (p.liveShow) { level = 2; why += ", live show"; }
        if (p.affectsMany) { level = 2; why += ", wide scope"; }
    } else {  // Reversible
        why = "reversible change";
        if (p.liveShow || p.affectsMany) {
            level = 1;
            why += p.liveShow ? ", live show" : ", wide scope";
        }
    }
    if (conf < 0.5) {
        level = 2;
        why += ", low confidence";
    } else if (conf < 0.8 && level < 2) {
        ++level;
        why += ", uncertain interpretation";
    }
    ConfirmDecision d = level == 0 ? ConfirmDecision::Allow
                        : level == 1 ? ConfirmDecision::ConfirmOnce
                                     : ConfirmDecision::ConfirmExplicit;
    return {d, why};
}

ConfirmationReply parseConfirmation(const std::string& text,
                                    bool explicitRequired) {
    std::string f = foldText(trim(text));
    if (f.empty()) return ConfirmationReply::None;
    static const char* kDeny[] = {
        "no", "annulla", "cancel", "stop", "ferma", "fermati",
        "non farlo", "non confermo", "lascia perdere", "forget it",
        "do not", "don't", "dont", "aspetta", "wait", "negativo",
    };
    // "no" alone or leading "no," denies; a bare "no" phrase anywhere is
    // too aggressive ("si, no problem" style), so handle it specially.
    bool deny = f == "no" || f.rfind("no,", 0) == 0 ||
                f.rfind("no ", 0) == 0;
    for (const char* d : kDeny) {
        if (std::string(d) == "no") continue;
        if (containsPhrase(f, d)) deny = true;
    }
    if (deny) return ConfirmationReply::Denied;

    static const char* kExplicit[] = {
        "confermo", "confirm", "confermato", "confirmed",
        "si confermo", "yes confirm", "procedi pure", "go ahead",
        "autorizzo", "i confirm", "conferma",
    };
    for (const char* e : kExplicit)
        if (containsPhrase(f, e)) return ConfirmationReply::Confirmed;

    static const char* kSoft[] = {
        "ok", "si", "yes", "vai", "procedi", "certo", "sure", "yep",
        "va bene", "d'accordo", "fallo", "do it", "perfetto",
    };
    for (const char* s : kSoft)
        if (containsPhrase(f, s))
            return explicitRequired ? ConfirmationReply::Ambiguous
                                    : ConfirmationReply::Confirmed;
    return ConfirmationReply::Ambiguous;
}

PolicyVerdict ConfirmationGate::request(const ActionProposal& p,
                                        std::int64_t now,
                                        std::int64_t ttlSec) {
    PolicyVerdict v = evaluateProposal(p);
    ambiguous_ = 0;
    if (v.decision == ConfirmDecision::ConfirmOnce ||
        v.decision == ConfirmDecision::ConfirmExplicit) {
        pending_ = p;
        explicitRequired_ = v.requiresTypedPhrase();
        expiresAt_ = now + std::max<std::int64_t>(ttlSec, 1);
    } else {
        pending_.reset();
    }
    return v;
}

GateOutcome ConfirmationGate::resolve(const std::string& reply,
                                      std::int64_t now) {
    if (!pending_) return GateOutcome::NoPending;
    if (now > expiresAt_) {
        cancel();
        return GateOutcome::Expired;
    }
    switch (parseConfirmation(reply, explicitRequired_)) {
        case ConfirmationReply::Confirmed:
            cancel();
            return GateOutcome::Approved;
        case ConfirmationReply::Denied:
            cancel();
            return GateOutcome::Denied;
        case ConfirmationReply::None:
        case ConfirmationReply::Ambiguous:
            if (++ambiguous_ >= kMaxAmbiguous) {
                cancel();
                return GateOutcome::Denied;  // ambiguity budget spent
            }
            return GateOutcome::AmbiguousKept;
    }
    return GateOutcome::AmbiguousKept;
}

// --------------------------------------------------------- consent
const char* consentScopeName(ConsentScope s) {
    switch (s) {
        case ConsentScope::Memory: return "memory";
        case ConsentScope::Teach: return "teach";
        case ConsentScope::Proactive: return "proactive";
        case ConsentScope::Export: return "export";
        case ConsentScope::VoiceInput: return "voice-input";
        case ConsentScope::Diagnostics: return "diagnostics";
    }
    return "unknown";
}

std::optional<ConsentScope> consentScopeFromName(const std::string& name) {
    for (auto s : {ConsentScope::Memory, ConsentScope::Teach,
                   ConsentScope::Proactive, ConsentScope::Export,
                   ConsentScope::VoiceInput, ConsentScope::Diagnostics})
        if (name == consentScopeName(s)) return s;
    return std::nullopt;
}

void ConsentLedger::grant(ConsentScope s, std::int64_t now,
                          std::int64_t ttlSec) {
    ConsentEvent e;
    e.scope = s;
    e.granted = true;
    e.at = now;
    e.expiresAt = ttlSec > 0 ? now + ttlSec : 0;
    events_.push_back(e);
    if (events_.size() > kMaxEvents)
        events_.erase(events_.begin(),
                      events_.begin() + (events_.size() - kMaxEvents));
}

void ConsentLedger::revoke(ConsentScope s, std::int64_t now) {
    ConsentEvent e;
    e.scope = s;
    e.granted = false;
    e.at = now;
    events_.push_back(e);
    if (events_.size() > kMaxEvents)
        events_.erase(events_.begin(),
                      events_.begin() + (events_.size() - kMaxEvents));
}

bool ConsentLedger::allowed(ConsentScope s, std::int64_t now) const {
    for (auto it = events_.rbegin(); it != events_.rend(); ++it) {
        if (it->scope != s) continue;
        if (!it->granted) return false;
        return it->expiresAt == 0 || now <= it->expiresAt;
    }
    return false;  // opt-in: never granted means denied
}

std::string ConsentLedger::serialize() const {
    std::string body = "lumen-consent5\t1\n";
    for (const auto& e : events_) {
        body += consentScopeName(e.scope);
        body += e.granted ? "\tgrant\t" : "\trevoke\t";
        body += std::to_string(e.at) + "\t" + std::to_string(e.expiresAt) +
                "\n";
    }
    return withChecksum(body);
}

std::optional<ConsentLedger> ConsentLedger::deserialize(
    const std::string& data, std::string* error) {
    auto body = stripChecksum(data, error);
    if (!body) return std::nullopt;
    auto lines = splitLines(*body);
    if (lines.empty() || lines[0] != "lumen-consent5\t1") {
        if (error) *error = "bad header";
        return std::nullopt;
    }
    ConsentLedger out;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        auto f = splitTabs(lines[i]);
        if (f.size() != 4) {
            if (error) *error = "malformed line";
            return std::nullopt;
        }
        auto scope = consentScopeFromName(f[0]);
        if (!scope || (f[1] != "grant" && f[1] != "revoke")) {
            if (error) *error = "malformed line";
            return std::nullopt;
        }
        ConsentEvent e;
        e.scope = *scope;
        e.granted = f[1] == "grant";
        try {
            e.at = std::stoll(f[2]);
            e.expiresAt = std::stoll(f[3]);
        } catch (...) {
            if (error) *error = "malformed number";
            return std::nullopt;
        }
        out.events_.push_back(e);
    }
    return out;
}

}  // namespace lumen::converse5
