// converse6: multi-operator arbitration + accessibility adaptation.
#include "lumen/converse6/converse6.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::converse6 {

// ------------------------------------------------------- multi-operator
const char* partyRoleName(PartyRole r) {
    switch (r) {
        case PartyRole::Guest: return "guest";
        case PartyRole::Performer: return "performer";
        case PartyRole::Operator: return "operator";
        case PartyRole::Designer: return "designer";
        case PartyRole::SafetyOfficer: return "safety-officer";
    }
    return "unknown";
}
int partyRoleRank(PartyRole r) { return static_cast<int>(r); }

const char* arbitrationName(Arbitration a) {
    switch (a) {
        case Arbitration::Allow: return "allow";
        case Arbitration::Queue: return "queue";
        case Arbitration::NeedsConfirmation: return "needs-confirmation";
        case Arbitration::ConflictAsk: return "conflict-ask";
        case Arbitration::DenyAbsent: return "deny-absent";
        case Arbitration::DenySafetyLatch: return "deny-safety-latch";
        case Arbitration::SafetyOverride: return "safety-override";
    }
    return "unknown";
}

const Participant* MultiParty::find(const std::string& id) const {
    for (const auto& p : people_) if (p.id == id) return &p;
    return nullptr;
}

bool MultiParty::addParticipant(Participant p) {
    if (p.id.empty() || find(p.id)) return false;
    people_.push_back(std::move(p));
    return true;
}

bool MultiParty::setPresent(const std::string& id, bool present) {
    for (auto& p : people_)
        if (p.id == id) { p.present = present; return true; }
    return false;
}

Arbitration MultiParty::submit(const FloorProposal& p) {
    const Participant* who = find(p.participantId);
    auto log = [&](Arbitration a) {
        audit_.push_back(p.participantId + " " + p.actionKey + "=" +
                         p.value + " -> " + arbitrationName(a));
        return a;
    };
    if (!who || !who->present) return log(Arbitration::DenyAbsent);
    if (p.isSafetyStop) {
        safetyLatch_ = true;
        active_.clear();
        pendingGuest_.clear();
        return log(Arbitration::SafetyOverride);
    }
    if (safetyLatch_) return log(Arbitration::DenySafetyLatch);
    if (p.actionKey.empty()) return log(Arbitration::ConflictAsk);

    auto it = active_.find(p.actionKey);
    if (it != active_.end() &&
        foldText(it->second.value) == foldText(p.value))
        return log(Arbitration::Allow);  // same value: reinforcement
    if (who->role == PartyRole::Guest) {
        pendingGuest_[p.actionKey] = p;
        return log(Arbitration::NeedsConfirmation);
    }
    if (it == active_.end()) {
        active_[p.actionKey] = p;
        return log(Arbitration::Allow);
    }
    const Participant* holder = find(it->second.participantId);
    int holderRank = holder ? partyRoleRank(holder->role) : -1;
    int myRank = partyRoleRank(who->role);
    if (myRank > holderRank) {
        active_[p.actionKey] = p;
        return log(Arbitration::Allow);
    }
    if (myRank < holderRank) return log(Arbitration::Queue);
    return log(Arbitration::ConflictAsk);
}

Arbitration MultiParty::confirmPending(const std::string& actionKey,
                                       const std::string& confirmerId) {
    auto it = pendingGuest_.find(actionKey);
    const Participant* who = find(confirmerId);
    auto log = [&](Arbitration a) {
        audit_.push_back(confirmerId + " confirm " + actionKey + " -> " +
                         arbitrationName(a));
        return a;
    };
    if (it == pendingGuest_.end()) return log(Arbitration::ConflictAsk);
    if (!who || !who->present) return log(Arbitration::DenyAbsent);
    if (safetyLatch_) return log(Arbitration::DenySafetyLatch);
    if (partyRoleRank(who->role) < partyRoleRank(PartyRole::Operator) ||
        confirmerId == it->second.participantId)
        return log(Arbitration::Queue);  // not entitled to confirm
    active_[actionKey] = it->second;
    pendingGuest_.erase(it);
    return log(Arbitration::Allow);
}

bool MultiParty::clearSafety(const std::string& byId) {
    const Participant* who = find(byId);
    if (!safetyLatch_ || !who || !who->present) return false;
    if (who->role != PartyRole::Operator &&
        who->role != PartyRole::SafetyOfficer)
        return false;
    safetyLatch_ = false;
    audit_.push_back(byId + " clear-safety -> allow");
    return true;
}

std::optional<FloorProposal> MultiParty::active(
    const std::string& key) const {
    auto it = active_.find(key);
    if (it == active_.end()) return std::nullopt;
    return it->second;
}
std::optional<FloorProposal> MultiParty::pendingGuest(
    const std::string& key) const {
    auto it = pendingGuest_.find(key);
    if (it == pendingGuest_.end()) return std::nullopt;
    return it->second;
}

// -------------------------------------------------------- accessibility
AccessProfile normalizedProfile(AccessProfile p) {
    p.maxChunkWords = std::clamp(p.maxChunkWords, 5, 200);
    p.captionMaxChars = std::clamp(p.captionMaxChars, 16, 84);
    p.captionMinMs = std::clamp(p.captionMinMs, 400, 6000);
    if (!(p.captionCharsPerSec >= 5.0)) p.captionCharsPerSec = 5.0;
    if (p.captionCharsPerSec > 40.0) p.captionCharsPerSec = 40.0;
    return p;
}

namespace {
std::vector<std::string> sentencesOf(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (std::size_t i = 0; i < text.size(); ++i) {
        cur += text[i];
        char c = text[i];
        bool end = (c == '.' || c == '!' || c == '?') &&
                   (i + 1 == text.size() ||
                    std::isspace((unsigned char)text[i + 1]));
        if (end || c == '\n') {
            std::string t = trim(cur);
            if (!t.empty()) out.push_back(t);
            cur.clear();
        }
    }
    std::string t = trim(cur);
    if (!t.empty()) out.push_back(t);
    return out;
}
}  // namespace

std::vector<std::string> chunkText(const std::string& text, int maxWords) {
    maxWords = std::clamp(maxWords, 1, 1000);
    std::vector<std::string> chunks;
    std::string cur;
    int curWords = 0;
    auto flush = [&] {
        if (!cur.empty()) chunks.push_back(cur);
        cur.clear();
        curWords = 0;
    };
    for (const auto& s : sentencesOf(text)) {
        auto words = splitWords(s);
        if (static_cast<int>(words.size()) > maxWords) {
            flush();
            for (std::size_t i = 0; i < words.size(); i += maxWords) {
                std::string piece;
                for (std::size_t j = i;
                     j < std::min(words.size(), i + (std::size_t)maxWords);
                     ++j) {
                    if (!piece.empty()) piece += ' ';
                    piece += words[j];
                }
                chunks.push_back(piece);
            }
            continue;
        }
        if (curWords + (int)words.size() > maxWords) flush();
        if (!cur.empty()) cur += ' ';
        cur += s;
        curWords += (int)words.size();
    }
    flush();
    return chunks;
}

std::vector<CaptionCue> captionCues(const std::string& text,
                                    const AccessProfile& profileIn) {
    AccessProfile p = normalizedProfile(profileIn);
    auto words = splitWords(text);
    std::vector<CaptionCue> cues;
    std::int64_t clock = 0;
    std::size_t i = 0;
    while (i < words.size()) {
        // Up to two lines of captionMaxChars.
        std::vector<std::string> lines;
        std::size_t chars = 0;
        while (i < words.size() && lines.size() < 2) {
            std::string line;
            while (i < words.size()) {
                std::size_t need = words[i].size() +
                                   (line.empty() ? 0 : 1);
                if (!line.empty() &&
                    line.size() + need > (std::size_t)p.captionMaxChars)
                    break;
                if (!line.empty()) line += ' ';
                line += words[i];
                chars += need;
                ++i;
                if (line.size() >= (std::size_t)p.captionMaxChars) break;
            }
            if (!line.empty()) lines.push_back(line);
        }
        CaptionCue cue;
        cue.text = lines[0];
        if (lines.size() > 1) cue.text += "\n" + lines[1];
        std::int64_t dwell = static_cast<std::int64_t>(
            std::ceil(1000.0 * double(chars) / p.captionCharsPerSec));
        dwell = std::max<std::int64_t>(dwell, p.captionMinMs);
        cue.startMs = clock;
        cue.endMs = clock + dwell;
        clock = cue.endMs;
        cues.push_back(std::move(cue));
    }
    return cues;
}

std::string simplifyText(const std::string& text) {
    // Drop parentheticals first (they carry the asides).
    std::string noParen;
    int depth = 0;
    for (char c : text) {
        if (c == '(') { ++depth; continue; }
        if (c == ')') { if (depth) --depth; continue; }
        if (!depth) noParen += c;
    }
    static const std::pair<const char*, const char*> kSwap[] = {
        {"utilizzare", "usare"}, {"utilizza", "usa"},
        {"effettuare", "fare"}, {"effettua", "fai"},
        {"successivamente", "poi"}, {"precedentemente", "prima"},
        {"approssimativamente", "circa"}, {"approximately", "about"},
        {"utilize", "use"}, {"utilise", "use"}, {"subsequently", "then"},
        {"previously", "before"}, {"in order to", "to"},
        {"please note that", ""}, {"si prega di notare che", ""},
        {"al fine di", "per"}, {"nel caso in cui", "se"},
        {"in the event that", "if"}, {"a large number of", "many"},
        {"numerosi", "molti"}, {"tuttavia", "ma"}, {"however", "but"},
    };
    std::string out = noParen;
    for (const auto& [from, to] : kSwap) {
        std::string folded = foldText(out);
        std::size_t pos = 0;
        while ((pos = folded.find(from, pos)) != std::string::npos) {
            bool leftOk = pos == 0 ||
                !std::isalpha((unsigned char)folded[pos - 1]);
            std::size_t after = pos + std::string(from).size();
            bool rightOk = after >= folded.size() ||
                !std::isalpha((unsigned char)folded[after]);
            if (!leftOk || !rightOk) { pos = after; continue; }
            bool capital = std::isupper((unsigned char)out[pos]) != 0;
            std::string rep = to;
            if (capital && !rep.empty())
                rep[0] = static_cast<char>(std::toupper((unsigned char)rep[0]));
            out.replace(pos, std::string(from).size(), rep);
            folded = foldText(out);
            pos += rep.size();
        }
    }
    // Normalise whitespace and space-before-punctuation.
    std::string clean;
    for (std::size_t i = 0; i < out.size(); ++i) {
        char c = out[i];
        if (std::isspace((unsigned char)c)) {
            if (!clean.empty() && clean.back() != ' ') clean += ' ';
        } else {
            if ((c == '.' || c == ',' || c == '!' || c == '?') &&
                !clean.empty() && clean.back() == ' ')
                clean.pop_back();
            clean += c;
        }
    }
    return trim(clean);
}

ReadingStats readingStats(const std::string& text) {
    ReadingStats st;
    auto words = splitWords(text);
    st.words = (int)words.size();
    st.sentences = (int)sentencesOf(text).size();
    if (st.words == 0) return st;
    if (st.sentences == 0) st.sentences = 1;
    st.avgWordsPerSentence = double(st.words) / st.sentences;
    int longWords = 0;
    for (const auto& w : words) {
        int letters = 0;
        for (char c : w)
            if (std::isalpha((unsigned char)c)) ++letters;
        if (letters >= 9) ++longWords;
    }
    st.longWordRatio = double(longWords) / st.words;
    double penalty = std::max(0.0, st.avgWordsPerSentence - 12.0) * 2.0 +
                     st.longWordRatio * 60.0;
    st.easeScore = std::clamp(100.0 - penalty, 0.0, 100.0);
    return st;
}

const char* announcePriorityName(AnnouncePriority p) {
    switch (p) {
        case AnnouncePriority::Polite: return "polite";
        case AnnouncePriority::Assertive: return "assertive";
        case AnnouncePriority::Safety: return "safety";
    }
    return "polite";
}

AnnouncePriority announcementPriority(const std::string& text) {
    std::string f = " " + foldText(text) + " ";
    auto has = [&](const char* w) {
        return f.find(std::string(" ") + w + " ") != std::string::npos ||
               f.find(std::string(" ") + w + ".") != std::string::npos ||
               f.find(std::string(" ") + w + "!") != std::string::npos ||
               f.find(std::string(" ") + w + ",") != std::string::npos;
    };
    for (const char* w : {"stop", "emergenza", "emergency", "pericolo",
                          "danger", "blackout", "evacuare", "evacuate"})
        if (has(w)) return AnnouncePriority::Safety;
    for (const char* w : {"errore", "error", "fallito", "failed",
                          "failure", "guasto", "fault", "attenzione",
                          "warning", "allarme", "alarm"})
        if (has(w)) return AnnouncePriority::Assertive;
    return AnnouncePriority::Polite;
}

AdaptedReply adaptReply(const std::string& text,
                        const AccessProfile& profileIn) {
    AccessProfile p = normalizedProfile(profileIn);
    std::string body = p.simplified ? simplifyText(text) : text;
    AdaptedReply r;
    r.chunks = chunkText(body, p.maxChunkWords);
    if (p.captions) r.captions = captionCues(body, p);
    r.priority = announcementPriority(body);
    r.announcement = r.chunks.empty() ? "" : r.chunks[0];
    return r;
}

std::vector<std::vector<std::string>> scanGroups(
    const std::vector<std::string>& options, int groupSize) {
    std::vector<std::vector<std::string>> out;
    if (groupSize < 1) groupSize = 1;
    for (std::size_t i = 0; i < options.size(); i += (std::size_t)groupSize) {
        std::vector<std::string> g;
        for (std::size_t j = i;
             j < std::min(options.size(), i + (std::size_t)groupSize); ++j)
            g.push_back(options[j]);
        out.push_back(std::move(g));
    }
    return out;
}

}  // namespace lumen::converse6
