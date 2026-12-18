// converse6: incremental ASR stabilisation + domain lexicon repair.
#include "lumen/converse6/converse6.hpp"

#include <algorithm>
#include <cctype>
#include <map>

namespace lumen::converse6 {

// ------------------------------------------------- incremental speech
const char* streamEventName(StreamEvent e) {
    switch (e) {
        case StreamEvent::None: return "none";
        case StreamEvent::Extended: return "extended";
        case StreamEvent::Revised: return "revised";
        case StreamEvent::Final: return "final";
        case StreamEvent::RejectedLowConfidence: return "low-confidence";
        case StreamEvent::RejectedOutOfOrder: return "out-of-order";
    }
    return "unknown";
}

namespace {
std::string joinWords(const std::vector<std::string>& w, std::size_t from) {
    std::string out;
    for (std::size_t i = from; i < w.size(); ++i) {
        if (!out.empty()) out += ' ';
        out += w[i];
    }
    return out;
}
std::size_t commonPrefix(const std::vector<std::string>& a,
                         const std::vector<std::string>& b) {
    std::size_t n = std::min(a.size(), b.size()), i = 0;
    while (i < n && foldText(a[i]) == foldText(b[i])) ++i;
    return i;
}
}  // namespace

void HypothesisStabilizer::reset() {
    prevWords_.clear();
    stableWords_.clear();
    stable_.clear();
    lastAtMs_ = -1;
    revisions_ = 0;
    finished_ = false;
}

bool HypothesisStabilizer::endpointReady(std::int64_t nowMs) const {
    return !finished_ && lastAtMs_ >= 0 && !prevWords_.empty() &&
           nowMs - lastAtMs_ >= endpointSilenceMs_;
}

StreamUpdate HypothesisStabilizer::feed(const PartialHypothesis& h) {
    StreamUpdate u;
    u.revisionCount = revisions_;
    u.stableText = stable_;
    if (finished_ || (lastAtMs_ >= 0 && h.atMs < lastAtMs_)) {
        u.event = StreamEvent::RejectedOutOfOrder;
        return u;
    }
    if (!h.isFinal && clamp01(h.confidence) < minConf_) {
        u.event = StreamEvent::RejectedLowConfidence;
        return u;
    }
    auto words = splitWords(trim(h.text));
    lastAtMs_ = h.atMs;

    std::size_t agree = commonPrefix(stableWords_, words);
    bool revised = agree < stableWords_.size();
    if (revised) {
        ++revisions_;
        stableWords_.resize(agree);
    }
    std::size_t before = stableWords_.size();
    if (h.isFinal) {
        stableWords_ = words;
        finished_ = true;
    } else {
        // Words repeated at the same position as the previous
        // hypothesis become stable (never beyond what both agree on).
        std::size_t stable = commonPrefix(prevWords_, words);
        if (stable > stableWords_.size())
            stableWords_.assign(words.begin(), words.begin() + stable);
    }
    stable_ = joinWords(stableWords_, 0);
    prevWords_ = words;

    u.stableText = stable_;
    u.volatileText = words.size() > stableWords_.size()
                         ? joinWords(words, stableWords_.size())
                         : "";
    u.revisionCount = revisions_;
    u.endpointReady = h.isFinal;
    u.event = h.isFinal ? StreamEvent::Final
              : revised ? StreamEvent::Revised
              : stableWords_.size() > before ? StreamEvent::Extended
                                             : StreamEvent::None;
    return u;
}

// ------------------------------------------------------ lexicon repair
std::size_t levenshtein(const std::string& a, const std::string& b) {
    std::vector<std::size_t> prev(b.size() + 1), cur(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = j;
    for (std::size_t i = 1; i <= a.size(); ++i) {
        cur[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            std::size_t cost = a[i - 1] == b[j - 1] ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1,
                               prev[j - 1] + cost});
        }
        std::swap(prev, cur);
    }
    return prev[b.size()];
}

std::string phoneticKey(const std::string& word) {
    std::string w = foldText(word);
    std::string flat;
    for (char c : w)
        if (std::isalnum(static_cast<unsigned char>(c))) flat += c;
    // Ordered digraph folding (IT + EN habits).
    auto replaceAll = [](std::string s, const std::string& from,
                         const std::string& to) {
        std::size_t pos = 0;
        while ((pos = s.find(from, pos)) != std::string::npos) {
            s.replace(pos, from.size(), to);
            pos += to.size();
        }
        return s;
    };
    flat = replaceAll(flat, "ph", "f");
    flat = replaceAll(flat, "gli", "li");
    flat = replaceAll(flat, "gn", "n");
    flat = replaceAll(flat, "sce", "se");
    flat = replaceAll(flat, "sci", "si");
    flat = replaceAll(flat, "che", "ke");
    flat = replaceAll(flat, "chi", "ki");
    flat = replaceAll(flat, "ghe", "ge");
    flat = replaceAll(flat, "ghi", "gi");
    flat = replaceAll(flat, "qu", "k");
    flat = replaceAll(flat, "ch", "k");
    flat = replaceAll(flat, "ck", "k");
    flat = replaceAll(flat, "x", "ks");
    std::string out;
    for (char c : flat) {
        if (c == 'h') continue;               // silent in IT, weak in EN
        if (c == 'z') c = 's';
        if (c == 'v') c = 'f';
        if (c == 'y') c = 'i';
        if (!out.empty() && out.back() == c &&
            !std::isdigit(static_cast<unsigned char>(c)))
            continue;                          // collapse doubles
        out += c;
    }
    return out;
}

namespace {
std::string squash(const std::string& s) {  // folded, alnum only
    std::string out;
    for (char c : foldText(s))
        if (std::isalnum(static_cast<unsigned char>(c))) out += c;
    return out;
}
double similarity(const std::string& input, const std::string& cand) {
    std::string a = squash(input), b = squash(cand);
    if (a.empty() || b.empty()) return 0.0;
    if (a == b) return 1.0;
    double sim = 1.0 - double(levenshtein(a, b)) /
                           double(std::max(a.size(), b.size()));
    if (phoneticKey(a) == phoneticKey(b)) sim = std::max(sim, 0.92);
    else if (b.rfind(a, 0) == 0 || a.rfind(b, 0) == 0)
        sim = std::max(sim, 0.75);  // prefix / truncated hearing
    return sim;
}
}  // namespace

Correction correctTerm(const std::string& input,
                       const std::vector<LexEntry>& lexicon,
                       std::size_t maxCandidates) {
    Correction c;
    c.input = input;
    std::vector<std::pair<std::string, double>> scored;
    for (const auto& e : lexicon) {
        if (e.canonical.empty()) continue;
        double best = similarity(input, e.canonical);
        for (const auto& a : e.aliases)
            best = std::max(best, similarity(input, a));
        if (best >= 0.45) scored.push_back({e.canonical, best});
    }
    std::sort(scored.begin(), scored.end(),
              [](const auto& x, const auto& y) {
                  return x.second != y.second ? x.second > y.second
                                              : x.first < y.first;
              });
    if (scored.size() > maxCandidates) scored.resize(maxCandidates);
    c.candidates = scored;
    if (!scored.empty()) {
        c.best = scored[0].first;
        c.bestScore = scored[0].second;
        c.exact = c.bestScore >= 0.999;
        if (scored.size() > 1) {
            c.runnerUpScore = scored[1].second;
            c.ambiguous = !c.exact &&
                          c.bestScore - c.runnerUpScore < 0.08;
        }
    }
    return c;
}

std::optional<std::string> parseSpelled(const std::string& text) {
    static const std::map<std::string, char> kNames = {
        // NATO
        {"alfa", 'A'}, {"alpha", 'A'}, {"bravo", 'B'}, {"charlie", 'C'},
        {"delta", 'D'}, {"echo", 'E'}, {"foxtrot", 'F'}, {"golf", 'G'},
        {"hotel", 'H'}, {"india", 'I'}, {"juliet", 'J'}, {"juliett", 'J'},
        {"kilo", 'K'}, {"lima", 'L'}, {"mike", 'M'}, {"november", 'N'},
        {"oscar", 'O'}, {"papa", 'P'}, {"quebec", 'Q'}, {"romeo", 'R'},
        {"sierra", 'S'}, {"tango", 'T'}, {"uniform", 'U'}, {"victor", 'V'},
        {"whiskey", 'W'}, {"whisky", 'W'}, {"xray", 'X'}, {"x-ray", 'X'},
        {"yankee", 'Y'}, {"zulu", 'Z'},
        // Italian letter names
        {"a", 'A'}, {"bi", 'B'}, {"ci", 'C'}, {"di", 'D'}, {"e", 'E'},
        {"effe", 'F'}, {"gi", 'G'}, {"acca", 'H'}, {"i", 'I'},
        {"elle", 'L'}, {"emme", 'M'}, {"enne", 'N'}, {"o", 'O'},
        {"pi", 'P'}, {"cu", 'Q'}, {"erre", 'R'}, {"esse", 'S'},
        {"ti", 'T'}, {"u", 'U'}, {"vu", 'V'}, {"ics", 'X'},
        {"ipsilon", 'Y'}, {"zeta", 'Z'},
    };
    auto words = splitWords(foldText(text));
    if (words.empty()) return std::nullopt;
    std::string out;
    for (std::size_t i = 0; i < words.size(); ++i) {
        std::string w = words[i];
        if ((w == "doppia" || w == "double") && i + 1 < words.size() &&
            words[i + 1] == "vu") {  // doppia vu = W
            out += 'W';
            ++i;
            continue;
        }
        auto it = kNames.find(w);
        if (it != kNames.end()) { out += it->second; continue; }
        if (w.size() == 1 && std::isalpha((unsigned char)w[0])) {
            out += static_cast<char>(std::toupper((unsigned char)w[0]));
            continue;
        }
        return std::nullopt;
    }
    if (out.empty()) return std::nullopt;
    return out;
}

namespace {
const std::map<std::string, char>& digitWords() {
    static const std::map<std::string, char> m = {
        {"zero", '0'}, {"uno", '1'}, {"due", '2'}, {"tre", '3'},
        {"quattro", '4'}, {"cinque", '5'}, {"sei", '6'}, {"sette", '7'},
        {"otto", '8'}, {"nove", '9'},
        {"one", '1'}, {"two", '2'}, {"three", '3'}, {"four", '4'},
        {"five", '5'}, {"six", '6'}, {"seven", '7'}, {"eight", '8'},
        {"nine", '9'}, {"oh", '0'},
    };
    return m;
}
}  // namespace

std::optional<std::string> parseDigitSequence(const std::string& text) {
    auto words = splitWords(foldText(text));
    if (words.empty()) return std::nullopt;
    std::string out;
    bool repeatNext = false;
    for (const auto& w : words) {
        if (w == "doppio" || w == "doppia" || w == "double") {
            if (repeatNext) return std::nullopt;
            repeatNext = true;
            continue;
        }
        std::string digits;
        auto it = digitWords().find(w);
        if (it != digitWords().end()) digits = std::string(1, it->second);
        else if (std::all_of(w.begin(), w.end(), [](char c) {
                     return std::isdigit((unsigned char)c);
                 }))
            digits = w;
        else return std::nullopt;
        out += digits;
        if (repeatNext) {
            if (digits.size() != 1) return std::nullopt;
            out += digits;
            repeatNext = false;
        }
    }
    if (repeatNext || out.empty()) return std::nullopt;
    return out;
}

std::string readbackDigits(const std::string& digits, bool italian) {
    static const char* kIt[] = {"zero", "uno", "due", "tre", "quattro",
                                "cinque", "sei", "sette", "otto", "nove"};
    static const char* kEn[] = {"zero", "one", "two", "three", "four",
                                "five", "six", "seven", "eight", "nine"};
    if (digits.empty()) return "";
    std::string out;
    for (char c : digits) {
        if (!std::isdigit((unsigned char)c)) return "";
        if (!out.empty()) out += ' ';
        out += italian ? kIt[c - '0'] : kEn[c - '0'];
    }
    return out;
}

}  // namespace lumen::converse6
