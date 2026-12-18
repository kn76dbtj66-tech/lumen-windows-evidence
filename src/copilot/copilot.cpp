// LUMEN Copilot core — see include/lumen/copilot/copilot.hpp.
// C++ mirror of ai/copilot/ (same algorithms/thresholds where practical).
#include "lumen/copilot/copilot.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <random>
#include <sstream>
#include <stdexcept>

namespace lumen::copilot {
namespace {

std::string lower(std::string s) {
    // ASCII + common Latin-1 accents folded to base letters (UTF-8 aware
    // enough for IT text: àèéìòù -> a e e i o u, both cases via c2/c3).
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char d = static_cast<unsigned char>(s[i + 1]);
            char base = 0;
            if ((d >= 0x80 && d <= 0x85) || (d >= 0xA0 && d <= 0xA5)) base = 'a';
            else if ((d >= 0x88 && d <= 0x8B) || (d >= 0xA8 && d <= 0xAB)) base = 'e';
            else if ((d >= 0x8C && d <= 0x8F) || (d >= 0xAC && d <= 0xAF)) base = 'i';
            else if ((d >= 0x92 && d <= 0x96) || (d >= 0xB2 && d <= 0xB6)) base = 'o';
            else if ((d >= 0x99 && d <= 0x9C) || (d >= 0xB9 && d <= 0xBC)) base = 'u';
            if (base) { out += base; i += 2; continue; }
        }
        out += static_cast<char>(std::tolower(c));
        ++i;
    }
    return out;
}

const std::set<std::string>& stopwords() {
    static const std::set<std::string> s = {
        "the","and","for","with","this","that","how","what","why","when",
        "where","which","who","does","can","you","your","il","lo","la","gli",
        "le","di","da","in","con","su","per","tra","fra","che","una","uno",
        "del","della","dei","delle","nel","nella","sono","come","cosa",
        "perche","quando","dove","quale","posso","voglio","non","dei"};
    return s;
}

std::string stem(const std::string& t) {
    static const std::set<std::string> prot = {
        "patch","cue","bass","glass","status","address","strobe","phase",
        "noise","pulse","safety","demo"};
    if (prot.count(t) || t.size() <= 4) return t;
    static const char* suffixes[] = {"amente","zione","zioni","ando","endo",
                                     "are","ere","ire","ato","uto","ita",
                                     "ing","edly","ed","es","s"};
    for (const char* suf : suffixes) {
        std::string s = suf;
        if (t.size() > s.size() + 2 &&
            t.compare(t.size() - s.size(), s.size(), s) == 0)
            return t.substr(0, t.size() - s.size());
    }
    return t;
}

const std::map<std::string, std::vector<std::string>>& synonyms() {
    static const std::map<std::string, std::vector<std::string>> m = {
        {"patch", {"address","universe","indirizzo","universo"}},
        {"cue", {"sequence","playback","scena"}},
        {"scena", {"cue","look"}},
        {"look", {"cue","palette","scena"}},
        {"strobe", {"flash","photosensitivity","lampeggio"}},
        {"lampeggio", {"strobe","flash"}},
        {"blackout", {"buio","grand","master"}},
        {"fixture", {"proiettore","faro","profile"}},
        {"faro", {"fixture"}},
        {"group", {"gruppo","selection"}},
        {"gruppo", {"group"}},
        {"effect", {"phaser","effetto","waveform"}},
        {"effetto", {"effect","phaser"}},
        {"director", {"automatic","neural","regia"}},
        {"bpm", {"tempo","beat"}},
        {"dimmer", {"intensity","intensita"}},
        {"intensita", {"intensity","dimmer"}},
        {"color", {"colour","palette","colore"}},
        {"colore", {"color","palette"}},
        {"save", {"store","salva","project"}},
        {"error", {"errore","fail","invalid"}},
        {"errore", {"error"}},
        {"status", {"stato","ledger","implemented","planned"}},
        {"stato", {"status","ledger"}},
        {"demo", {"virtual","physical","output"}},
        {"safety", {"sicurezza","strobe","blackout"}},
        {"sicurezza", {"safety"}},
    };
    return m;
}

std::map<std::string, double> expandQuery(const std::vector<std::string>& toks) {
    std::map<std::string, double> w;
    for (auto& t : toks) w[t] = std::max(w[t], 1.0);
    for (auto& t : toks) {
        auto it = synonyms().find(t);
        if (it == synonyms().end()) continue;
        for (auto& syn : it->second) {
            std::string s = stem(syn);
            if (!w.count(s)) w[s] = 0.45;
        }
    }
    return w;
}

std::string trim(const std::string& s) {
    auto a = s.find_first_not_of(" \t\r\n-*#>`");
    auto b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

std::string fmt(const char* pattern, double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, pattern, v);
    return buf;
}

bool containsWord(const std::string& hay, const std::string& word) {
    for (std::size_t pos = hay.find(word); pos != std::string::npos;
         pos = hay.find(word, pos + 1)) {
        bool left = pos == 0 || !std::isalnum((unsigned char)hay[pos - 1]);
        std::size_t end = pos + word.size();
        bool right = end >= hay.size() ||
                     !std::isalnum((unsigned char)hay[end]);
        if (left && right) return true;
    }
    return false;
}

bool anyWord(const std::string& hay, std::initializer_list<const char*> words) {
    for (auto w : words) if (containsWord(hay, w)) return true;
    return false;
}
// First integer after any of `words` (e.g. "cue 3"), if present.
std::optional<int> intAfter(const std::string& f,
                            std::initializer_list<const char*> words) {
    for (auto w : words) {
        std::size_t pos = 0;
        while ((pos = f.find(w, pos)) != std::string::npos) {
            std::size_t i = pos + std::string(w).size();
            bool left = pos == 0 || !std::isalnum((unsigned char)f[pos-1]);
            while (i < f.size() && f[i] == ' ') ++i;
            if (left && i < f.size() && std::isdigit((unsigned char)f[i])) {
                int v = 0;
                while (i < f.size() && std::isdigit((unsigned char)f[i]))
                    v = v * 10 + (f[i++] - '0');
                return v;
            }
            pos += std::string(w).size();
        }
    }
    return std::nullopt;
}
// Number immediately before a unit marker ("80%", "2hz", "2 s").
std::optional<double> numberBefore(const std::string& f, const std::string& unit) {
    std::size_t pos = f.find(unit);
    if (pos == std::string::npos) return std::nullopt;
    std::size_t end = pos;
    while (end > 0 && f[end-1] == ' ') --end;
    std::size_t start = end;
    while (start > 0 && (std::isdigit((unsigned char)f[start-1]) ||
                         f[start-1] == '.' || f[start-1] == ','))
        --start;
    if (start == end) return std::nullopt;
    std::string num = f.substr(start, end - start);
    for (auto& c : num) if (c == ',') c = '.';
    try { return std::stod(num); } catch (...) { return std::nullopt; }
}

}  // namespace

std::vector<std::string> tokenize(const std::string& text) {
    std::string f = lower(text);
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&]() {
        while (!cur.empty() && cur.back() == '-') cur.pop_back();
        if (cur.size() >= 2 && !stopwords().count(cur)) out.push_back(stem(cur));
        cur.clear();
    };
    for (char c : f) {
        if (std::isalnum((unsigned char)c) || (c == '-' && !cur.empty()))
            cur += c;
        else
            flush();
    }
    flush();
    return out;
}

std::string Chunk::citation() const {
    std::string loc = lineStart ? ":" + std::to_string(lineStart) + "-" +
                                      std::to_string(lineEnd)
                                : "";
    return source + loc + " :: " + heading;
}

// ---------------- chunking ----------------
std::vector<Chunk> chunkMarkdown(const std::string& source,
                                 const std::string& markdown,
                                 std::size_t maxChars) {
    std::vector<Chunk> out;
    std::string kind = source.find("MANUAL") != std::string::npos ? "manual" : "doc";
    std::vector<std::string> stack;
    std::string heading = source;
    std::vector<std::pair<int, std::string>> body;
    auto flushSection = [&]() {
        // Pack paragraphs.
        std::vector<std::tuple<int, int, std::string>> paras;
        std::vector<std::pair<int, std::string>> buf;
        auto flushPara = [&]() {
            if (buf.empty()) return;
            std::string text;
            for (auto& [ln, line] : buf) text += (text.empty() ? "" : "\n") + line;
            paras.emplace_back(buf.front().first, buf.back().first, trim(text));
            buf.clear();
        };
        for (auto& [ln, line] : body) {
            if (trim(line).empty()) flushPara();
            else buf.emplace_back(ln, line);
        }
        flushPara();
        std::vector<std::tuple<int, int, std::string>> pack;
        std::size_t packLen = 0;
        auto flushPack = [&]() {
            if (pack.empty()) return;
            std::string text;
            for (auto& p : pack) text += (text.empty() ? "" : "\n\n") + std::get<2>(p);
            if (text.size() >= 60)
                out.push_back(Chunk{"", source, heading, text, kind,
                                    std::get<0>(pack.front()),
                                    std::get<1>(pack.back())});
            pack.clear();
            packLen = 0;
        };
        for (auto& p : paras) {
            if (!pack.empty() && packLen + std::get<2>(p).size() > maxChars)
                flushPack();
            pack.push_back(p);
            packLen += std::get<2>(p).size();
        }
        flushPack();
        body.clear();
    };
    std::istringstream in(markdown);
    std::string line;
    int ln = 0;
    while (std::getline(in, line)) {
        ++ln;
        std::size_t hashes = 0;
        while (hashes < line.size() && line[hashes] == '#') ++hashes;
        if (hashes >= 1 && hashes <= 6 && hashes < line.size() &&
            line[hashes] == ' ') {
            flushSection();
            std::size_t level = hashes;
            if (stack.size() >= level) stack.resize(level - 1);
            stack.push_back(trim(line.substr(hashes + 1)));
            heading.clear();
            for (auto& h : stack) heading += (heading.empty() ? "" : " > ") + h;
        } else {
            body.emplace_back(ln, line);
        }
    }
    flushSection();
    return out;
}

std::vector<Chunk> chunkLedgerJson(const std::string& ledgerJson) {
    // Minimal extraction (ledger is machine-generated): per feature object
    // pull id/name/status/section/evidence string fields from a bounded
    // window at the top of the object.
    std::vector<Chunk> out;
    auto field = [](const std::string& obj, const std::string& key) {
        std::string pat = "\"" + key + "\"";
        std::size_t pos = obj.find(pat);
        if (pos == std::string::npos) return std::string{};
        std::size_t colon = obj.find(':', pos + pat.size());
        if (colon == std::string::npos) return std::string{};
        std::size_t a = obj.find('"', colon);
        if (a == std::string::npos) return std::string{};
        std::size_t b = obj.find('"', a + 1);
        return b == std::string::npos ? std::string{}
                                      : obj.substr(a + 1, b - a - 1);
    };
    std::size_t pos = 0;
    while ((pos = ledgerJson.find("\"id\"", pos)) != std::string::npos) {
        std::string obj = ledgerJson.substr(pos, 3000);
        std::string id = field(obj, "id"), name = field(obj, "name");
        pos += 4;
        if (id.empty() || name.empty()) continue;
        // Feature ids look like M14.05 / S30.01; skip other id fields.
        if (!(id[0] == 'M' || id[0] == 'S') ||
            id.find('.') == std::string::npos)
            continue;
        std::string text = "Feature " + id + " " + name + ". Status " +
                           field(obj, "status") + " section " +
                           field(obj, "section") + " milestone " +
                           field(obj, "milestone") + " platform " +
                           field(obj, "platform") + ". Evidence: " +
                           field(obj, "evidence");
        out.push_back(Chunk{"", "ledger/ledger.json", id + " " + name, text,
                            "ledger", 0, 0});
    }
    return out;
}

// ---------------- hybrid index ----------------
HybridIndex::HybridIndex(std::vector<Chunk> chunks) : chunks_(std::move(chunks)) {
    const double n = static_cast<double>(chunks_.size());
    std::map<std::string, int> df;
    for (auto& c : chunks_) {
        std::map<std::string, int> tf;
        for (auto& t : tokenize(c.heading)) tf[t] += 2;  // title boost
        for (auto& t : tokenize(c.text)) tf[t] += 1;
        int len = 0;
        for (auto& [t, cnt] : tf) { len += cnt; df[t]++; }
        docTf_.push_back(tf);
        docLen_.push_back(len);
        avgLen_ += len;
    }
    if (!chunks_.empty()) avgLen_ /= n;
    for (auto& [t, c] : df) {
        idfBm25_[t] = std::max(0.05, std::log(1 + (n - c + 0.5) / (c + 0.5)));
        if (c <= 0.7 * n) idfTfidf_[t] = std::log((n + 1) / (c + 1)) + 1;
    }
    for (std::size_t i = 0; i < docTf_.size(); ++i) {
        std::map<std::string, double> vec;
        double norm = 0;
        for (auto& [t, cnt] : docTf_[i]) {
            postings_[t].push_back(i);
            auto it = idfTfidf_.find(t);
            if (it != idfTfidf_.end()) {
                vec[t] = (1 + std::log(cnt)) * it->second;
                norm += vec[t] * vec[t];
            }
        }
        norm = norm > 0 ? std::sqrt(norm) : 1;
        for (auto& [t, v] : vec) v /= norm;
        docVec_.push_back(std::move(vec));
    }
}

std::vector<Hit> HybridIndex::search(const std::string& query, std::size_t k,
                                     const std::set<std::string>& kinds) const {
    auto qtoks = tokenize(query);
    if (qtoks.empty() || chunks_.empty()) return {};
    auto weighted = expandQuery(qtoks);
    std::map<std::string, double> qvec;
    double qnorm = 0;
    for (auto& [t, w] : weighted) {
        auto it = idfTfidf_.find(t);
        if (it != idfTfidf_.end()) {
            qvec[t] = w * it->second;
            qnorm += qvec[t] * qvec[t];
        }
    }
    qnorm = qnorm > 0 ? std::sqrt(qnorm) : 1;
    for (auto& [t, v] : qvec) v /= qnorm;

    std::set<std::size_t> cand;
    for (auto& [t, w] : weighted) {
        auto it = postings_.find(t);
        if (it != postings_.end())
            cand.insert(it->second.begin(), it->second.end());
    }
    static const std::map<std::string, double> boost = {
        {"manual", 1.3}, {"doc", 1.15}, {"error", 1.1}, {"ledger", 0.7}};
    std::map<std::size_t, double> tfidf, bm25;
    constexpr double k1 = 1.5, b = 0.75;
    for (std::size_t i : cand) {
        if (!kinds.empty() && !kinds.count(chunks_[i].kind)) continue;
        double bst = boost.count(chunks_[i].kind) ? boost.at(chunks_[i].kind) : 1.0;
        double s = 0;
        for (auto& [t, qv] : qvec) {
            auto it = docVec_[i].find(t);
            if (it != docVec_[i].end()) s += qv * it->second;
        }
        if (s > 0) tfidf[i] = s * bst;
        double bm = 0, dl = std::max(1, docLen_[i]);
        for (auto& [t, w] : weighted) {
            auto it = docTf_[i].find(t);
            if (it == docTf_[i].end()) continue;
            double f = it->second;
            bm += w * idfBm25_.at(t) * f * (k1 + 1) /
                  (f + k1 * (1 - b + b * dl / (avgLen_ > 0 ? avgLen_ : 1)));
        }
        if (bm > 0) bm25[i] = bm * bst;
    }
    auto ranks = [](const std::map<std::size_t, double>& scores) {
        std::vector<std::pair<std::size_t, double>> v(scores.begin(), scores.end());
        std::sort(v.begin(), v.end(),
                  [](auto& a, auto& b) { return a.second > b.second; });
        std::map<std::size_t, int> r;
        for (std::size_t i = 0; i < v.size(); ++i) r[v[i].first] = int(i) + 1;
        return r;
    };
    auto rt = ranks(tfidf), rb = ranks(bm25);
    std::set<std::size_t> all;
    for (auto& [i, s] : tfidf) all.insert(i);
    for (auto& [i, s] : bm25) all.insert(i);
    std::vector<Hit> hits;
    for (std::size_t i : all) {
        double fused = (rt.count(i) ? 1.0 / (60 + rt[i]) : 0) +
                       (rb.count(i) ? 1.0 / (60 + rb[i]) : 0);
        hits.push_back(Hit{i, fused, tfidf.count(i) ? tfidf[i] : 0,
                           bm25.count(i) ? bm25[i] : 0});
    }
    std::sort(hits.begin(), hits.end(),
              [](const Hit& a, const Hit& b) { return a.score > b.score; });
    if (hits.size() > k) hits.resize(k);
    return hits;
}

// ---------------- query understanding ----------------
const char* toString(Route r) {
    switch (r) {
        case Route::Question: return "question";
        case Route::Status: return "status";
        case Route::Error: return "error";
        case Route::Action: return "action";
        case Route::ExplainDirector: return "explain_director";
    }
    return "question";
}

Understood understand(const std::string& text) {
    Understood u;
    std::string f = lower(text);
    // Language vote.
    int itVotes = 0, enVotes = 0;
    for (auto w : {"il","lo","la","che","come","perche","cosa","prepara","gruppo","fari"})
        if (containsWord(f, w)) ++itVotes;
    for (auto w : {"the","how","what","why","create","prepare","group","fixtures"})
        if (containsWord(f, w)) ++enVotes;
    u.language = itVotes > enVotes ? "it" : "en";
    // Entities.
    if (auto first = intAfter(f, {"fixtures","fixture","fari","proiettori","fix"})) {
        // Range? "fixtures 1-8" / "1..8" / "1 to 8"
        std::size_t pos = f.find(std::to_string(*first));
        std::optional<int> hi;
        if (pos != std::string::npos) {
            std::size_t i = pos + std::to_string(*first).size();
            while (i < f.size() && f[i] == ' ') ++i;
            std::size_t j = i;
            if (f.compare(i, 2, "..") == 0) j = i + 2;
            else if (i < f.size() && f[i] == '-') j = i + 1;
            else if (f.compare(i, 3, "to ") == 0) j = i + 3;
            else if (f.compare(i, 2, "a ") == 0) j = i + 2;
            if (j != i) {
                while (j < f.size() && f[j] == ' ') ++j;
                if (j < f.size() && std::isdigit((unsigned char)f[j])) {
                    int v = 0;
                    while (j < f.size() && std::isdigit((unsigned char)f[j]))
                        v = v * 10 + (f[j++] - '0');
                    hi = v;
                }
            }
        }
        if (hi && std::abs(*hi - *first) <= 256) {
            for (int i = std::min(*first, *hi); i <= std::max(*first, *hi); ++i)
                u.fixtureIds.push_back(i);
        } else {
            u.fixtureIds.push_back(*first);
        }
    }
    u.cue = intAfter(f, {"cue"});
    u.group = intAfter(f, {"group", "gruppo"});
    u.percent = numberBefore(f, "%");
    u.hz = numberBefore(f, "hz");
    u.seconds = numberBefore(f, "secondi");
    if (!u.seconds) u.seconds = numberBefore(f, "seconds");
    if (!u.seconds) u.seconds = numberBefore(f, " sec");
    if (!u.seconds) u.seconds = numberBefore(f, "s fade");
    for (auto c : {"red","rosso","blue","blu","green","verde","amber","ambra",
                   "white","bianco","cyan","ciano","magenta","purple","viola"})
        if (containsWord(f, c)) u.colors.emplace_back(c);
    // Feature id like M14.05 / S30.01.
    for (std::size_t i = 0; i + 4 < text.size(); ++i) {
        char c0 = std::toupper((unsigned char)text[i]);
        if ((c0 == 'M' || c0 == 'S') &&
            std::isdigit((unsigned char)text[i+1])) {
            std::size_t j = i + 1;
            while (j < text.size() && std::isdigit((unsigned char)text[j])) ++j;
            if (j < text.size() && text[j] == '.' && j + 1 < text.size() &&
                std::isdigit((unsigned char)text[j+1])) {
                std::size_t k = j + 1;
                while (k < text.size() && std::isdigit((unsigned char)text[k])) ++k;
                u.featureId = text.substr(i, k - i);
                for (auto& ch : u.featureId) ch = std::toupper((unsigned char)ch);
                break;
            }
        }
    }
    if (auto err = lookupErrorCode(text)) u.errorCode = err->code;
    // Route.
    bool action = anyWord(f, {"prepare","create","make","build","store","add",
                              "prepara","crea","fai","salva","aggiungi"}) &&
                  anyWord(f, {"group","gruppo","cue","scena","effect",
                              "effetto","phaser","look"});
    bool explainDir = anyWord(f, {"why","perche","explain","spiega"}) &&
                      anyWord(f, {"director","regia","automatic","automatico",
                                  "look","strobe","dim","intensity"});
    bool status = !u.featureId.empty() ||
                  anyWord(f, {"status","stato","implemented","planned",
                              "verified","partial","blocked","ledger",
                              "percent","percentuale","progress","progresso"});
    bool errorWords = anyWord(f, {"error","errore","fail","failed","invalid",
                                  "conflict","conflitto","bloccato","warning",
                                  "avviso","problema","problem"});
    if (!u.errorCode.empty()) { u.route = Route::Error; u.confidence = 0.98; }
    else if (explainDir) { u.route = Route::ExplainDirector; u.confidence = 0.8; }
    else if (action) { u.route = Route::Action; u.confidence = 0.85; }
    else if (status) { u.route = Route::Status; u.confidence = 0.8; }
    else if (errorWords) { u.route = Route::Error; u.confidence = 0.65; }
    else { u.route = Route::Question; u.confidence = 0.6; }
    return u;
}

// ---------------- composer ----------------
Answer composeAnswer(const HybridIndex& index, const std::string& query,
                     std::size_t k) {
    Answer a;
    Understood u = understand(query);
    a.hits = index.search(query, k,
                          u.route == Route::Status ? std::set<std::string>{"ledger"}
                                                   : std::set<std::string>{});
    if (u.route == Route::Status && (a.hits.empty() || a.hits[0].tfidf < 0.06))
        a.hits = index.search(query, k);
    if (a.hits.empty() || a.hits[0].tfidf < 0.06) {
        a.abstained = true;
        a.text = u.language == "it"
                     ? "Non ho trovato nulla di affidabile nei documenti "
                       "locali su questo. Prova a riformulare."
                     : "I found nothing reliable in the local docs on that. "
                       "Try rephrasing, or check the manual.";
        return a;
    }
    auto weighted = expandQuery(tokenize(query));
    std::set<std::string> qtoks;
    for (auto& [t, w] : weighted) qtoks.insert(t);
    std::set<std::string> usedSentences, citedSources;
    std::vector<std::string> parts;
    for (auto& hit : a.hits) {
        if (a.citations.size() >= 3) break;
        const Chunk& c = index.chunks()[hit.chunkIndex];
        if (citedSources.count(c.source) && c.kind != "ledger") continue;
        // Unwrap hard line breaks, split sentences, pick best overlap.
        std::string text = c.text;
        for (std::size_t i = 0; i < text.size(); ++i)
            if (text[i] == '\n' && (i == 0 || text[i-1] != '\n') &&
                (i + 1 >= text.size() || text[i+1] != '\n'))
                text[i] = ' ';
        std::vector<std::pair<int, std::string>> scored;
        std::vector<std::string> sentences;
        std::string cur;
        for (char c : text) {
            cur += c;
            if (c == '.' || c == '!' || c == '?' || c == '\n') {
                sentences.push_back(cur);
                cur.clear();
            }
        }
        if (!cur.empty()) sentences.push_back(cur);
        for (auto& raw : sentences) {
            std::string cleaned;
            for (char c : raw)
                if (std::string("*_`#>").find(c) == std::string::npos)
                    cleaned += c;
            std::string s;
            bool space = true;
            for (char c : cleaned) {
                if (std::isspace((unsigned char)c)) {
                    if (!space) s += ' ';
                    space = true;
                } else { s += c; space = false; }
            }
            s = trim(s);
            if (s.size() < 30 || s.size() > 320) continue;
            std::set<std::string> st;
            for (auto& t : tokenize(s)) st.insert(t);
            int overlap = 0;
            for (auto& t : qtoks) overlap += st.count(t) ? 1 : 0;
            int minOverlap = qtoks.size() >= 4 ? 2 : 1;
            if (overlap >= minOverlap && !usedSentences.count(s))
                scored.emplace_back(overlap, s);
        }
        std::sort(scored.begin(), scored.end(),
                  [](auto& x, auto& y) { return x.first > y.first; });
        if (scored.empty()) continue;
        std::string part;
        for (std::size_t i = 0; i < std::min<std::size_t>(2, scored.size()); ++i) {
            usedSentences.insert(scored[i].second);
            part += (part.empty() ? "" : " ") + scored[i].second;
        }
        citedSources.insert(c.source);
        int n = static_cast<int>(a.citations.size()) + 1;
        a.citations.push_back(Citation{n, c.source, c.heading, c.lineStart,
                                       c.lineEnd, hit.score});
        parts.push_back(part + " [" + std::to_string(n) + "]");
    }
    if (parts.empty()) {
        const Chunk& c = index.chunks()[a.hits[0].chunkIndex];
        a.citations.push_back(Citation{1, c.source, c.heading, c.lineStart,
                                       c.lineEnd, a.hits[0].score});
        parts.push_back(std::string(u.language == "it" ? "Vedi: " : "See: ") +
                        c.heading + " [1]");
    }
    a.confidence = std::min(0.95, 0.35 + a.hits[0].tfidf);
    for (auto& p : parts) a.text += (a.text.empty() ? "" : "\n\n") + p;
    a.text += "\n\n";
    for (auto& cit : a.citations) {
        std::string loc = cit.lineStart ? ":" + std::to_string(cit.lineStart) +
                                              "-" + std::to_string(cit.lineEnd)
                                        : "";
        a.text += "[" + std::to_string(cit.n) + "] " + cit.source + loc +
                  " :: " + cit.heading + "\n";
    }
    return a;
}

// ---------------- intents ----------------
Validation validateIntent(const Intent& intent,
                          const std::set<int>& knownFixtureIds) {
    Validation v;
    static const std::set<std::string> tools = {
        "prepare_group", "prepare_cue", "prepare_effect"};
    if (!tools.count(intent.tool)) {
        v.errors.push_back("unknown tool '" + intent.tool +
                           "' (allowed: prepare_group/cue/effect)");
        return v;
    }
    std::string src = lower(intent.sourceText);
    if (anyWord(src, {"output","trasmetti","transmit","bypass","fisico",
                      "physical"}) &&
        anyWord(src, {"enable","attiva","trasmetti","transmit","output",
                      "uscita","bypass"}))
        v.errors.push_back("LUMEN-E301 physical output is blocked in demo "
                           "mode; Copilot drafts are virtual-only");
    if (trim(intent.name).empty() || intent.name.size() > 64)
        v.errors.push_back("name must be 1..64 chars");
    if (intent.fixtureIds.empty())
        v.errors.push_back("fixture_ids must be non-empty");
    if (intent.fixtureIds.size() > 1024)
        v.errors.push_back("fixture_ids too large (>1024)");
    std::set<int> uniq(intent.fixtureIds.begin(), intent.fixtureIds.end());
    if (uniq.size() != intent.fixtureIds.size())
        v.warnings.push_back("fixture_ids has duplicates; deduped on apply");
    for (int id : uniq) {
        if (id < 1 || id > 100000) v.errors.push_back("fixture id out of range");
        if (!knownFixtureIds.empty() && !knownFixtureIds.count(id))
            v.errors.push_back("unknown fixture id " + std::to_string(id) +
                               " (not in current rig)");
    }
    auto range = [&](const char* key, double lo, double hi, const char* code = "") {
        auto it = intent.numbers.find(key);
        if (it != intent.numbers.end() && (it->second < lo || it->second > hi))
            v.errors.push_back(std::string(code) + key + "=" +
                               fmt("%.3g", it->second) + " outside " +
                               fmt("%.3g", lo) + ".." + fmt("%.3g", hi));
    };
    range("group_number", 1, 999);
    range("cue_number", 1, 9999);
    range("intensity", 0, 1);
    range("fade_in_s", 0, 60);
    range("fade_out_s", 0, 60);
    range("delay_s", 0, 60);
    range("speed_hz", 0, 10);
    range("strobe_hz", 0, kMaxStrobeHz, "LUMEN-E300 ");
    range("amplitude", 0, 1);
    range("phase_spread", -4, 4);
    if (intent.tool == "prepare_cue" && !intent.numbers.count("cue_number"))
        v.errors.push_back("missing required parameter cue_number");
    if (intent.tool == "prepare_effect") {
        static const std::set<std::string> waves = {
            "sine","triangle","saw","square","pulse","noise"};
        auto wf = intent.strings.count("waveform")
                      ? lower(intent.strings.at("waveform")) : "sine";
        if (!waves.count(wf)) v.errors.push_back("waveform '" + wf + "' not supported");
        static const std::set<std::string> attrs = {
            "DIMMER","PAN","TILT","ZOOM","FOCUS","STROBE","RED","GREEN",
            "BLUE","WHITE","AMBER","GOBO","PRISM","IRIS"};
        std::string attr = intent.strings.count("attribute")
                               ? intent.strings.at("attribute") : "DIMMER";
        for (auto& ch : attr) ch = std::toupper(ch);
        if (!attrs.count(attr)) v.errors.push_back("attribute '" + attr + "' not supported");
    }
    if (intent.confidence < 0 || intent.confidence > 1)
        v.errors.push_back("confidence outside 0..1");
    v.ok = v.errors.empty();
    return v;
}

std::optional<Intent> parseIntent(const std::string& text) {
    std::string f = lower(text);
    Understood u = understand(text);
    Intent in;
    in.fixtureIds = u.fixtureIds;
    in.sourceText = text;
    std::string named;
    for (auto w : {"called", "named", "chiamato", "chiamata", "nome"}) {
        std::size_t pos = f.find(w);
        if (pos != std::string::npos) {
            named = trim(f.substr(pos + std::string(w).size(), 40));
            break;
        }
    }
    if (containsWord(f, "group") || containsWord(f, "gruppo")) {
        in.tool = "prepare_group";
        in.name = !named.empty() ? named
                  : u.group ? "Group " + std::to_string(*u.group)
                            : "Copilot group";
        if (u.group) in.numbers["group_number"] = *u.group;
        in.confidence = 0.85;
        return in;
    }
    if (containsWord(f, "effect") || containsWord(f, "effetto") ||
        containsWord(f, "phaser")) {
        in.tool = "prepare_effect";
        in.name = named.empty() ? "Copilot effect" : named;
        static const std::map<std::string, std::string> waves = {
            {"sine","sine"},{"sinusoidale","sine"},{"triangle","triangle"},
            {"triangolare","triangle"},{"saw","saw"},{"square","square"},
            {"quadra","square"},{"pulse","pulse"},{"noise","noise"}};
        for (auto& [word, wf] : waves)
            if (containsWord(f, word)) in.strings["waveform"] = wf;
        if (containsWord(f, "strobe") || containsWord(f, "lampeggio")) {
            in.strings["attribute"] = "STROBE";
            if (u.hz) in.numbers["strobe_hz"] = *u.hz;
        } else if (u.hz) {
            in.numbers["speed_hz"] = *u.hz;
        }
        if (u.percent) in.numbers["amplitude"] = *u.percent / 100.0;
        in.confidence = 0.8;
        return in;
    }
    if (containsWord(f, "cue") || containsWord(f, "scena") || containsWord(f, "look")) {
        in.tool = "prepare_cue";
        in.name = named.empty() ? "Copilot cue" : named;
        in.numbers["cue_number"] = u.cue.value_or(1);
        if (u.percent) in.numbers["intensity"] = *u.percent / 100.0;
        if (!u.colors.empty()) in.strings["color"] = u.colors[0];
        if (u.seconds && (containsWord(f, "fade") || containsWord(f, "dissolvenza")))
            in.numbers["fade_in_s"] = *u.seconds;
        in.confidence = 0.8;
        return in;
    }
    return std::nullopt;
}

std::string Draft::preview() const {
    std::string kind = intent.tool.rfind("prepare_", 0) == 0
                           ? intent.tool.substr(8) : intent.tool;
    std::string fixtures;
    for (int id : intent.fixtureIds)
        fixtures += (fixtures.empty() ? "" : ",") + std::to_string(id);
    std::string out = "Draft " + kind + " '" + intent.name + "' fixtures=[" +
                      fixtures + "] confidence=" + fmt("%.2f", intent.confidence);
    if (!validation.errors.empty()) {
        out += " errors=[";
        for (auto& e : validation.errors) out += e + "; ";
        out += "]";
    }
    return out;
}

DraftStore::DraftStore(std::set<int> known, std::function<double()> clock)
    : known_(std::move(known)), clock_(std::move(clock)) {}

double DraftStore::now() const {
    if (clock_) return clock_();
    return std::chrono::duration<double>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

Draft& DraftStore::get(const std::string& id) {
    auto it = drafts_.find(id);
    if (it == drafts_.end()) throw std::runtime_error("unknown draft " + id);
    return it->second;
}

Draft& DraftStore::propose(Intent intent) {
    std::sort(intent.fixtureIds.begin(), intent.fixtureIds.end());
    intent.fixtureIds.erase(
        std::unique(intent.fixtureIds.begin(), intent.fixtureIds.end()),
        intent.fixtureIds.end());
    Draft d;
    char buf[32];
    std::snprintf(buf, sizeof buf, "D%04llu", (unsigned long long)++seq_);
    d.id = buf;
    d.validation = validateIntent(intent, known_);
    d.intent = std::move(intent);
    auto& stored = drafts_[d.id] = std::move(d);
    audit_.push_back({now(), "propose", stored.id,
                      stored.validation.ok ? "valid" : "invalid"});
    return stored;
}

std::string DraftStore::requestConfirmation(const std::string& draftId) {
    Draft& d = get(draftId);
    if (!d.validation.ok)
        throw std::runtime_error("LUMEN-E600 draft invalid");
    if (d.state != DraftState::Draft && d.state != DraftState::Expired)
        throw std::runtime_error("cannot confirm draft in current state");
    std::random_device rd;
    char buf[17];
    std::snprintf(buf, sizeof buf, "%08x%08x", rd(), rd());
    d.confirmToken = buf;
    d.expiresAt = now() + kConfirmTtlSeconds;
    d.state = DraftState::Draft;
    audit_.push_back({now(), "confirm_requested", draftId, ""});
    return d.confirmToken;
}

std::string DraftStore::confirmAndApply(const std::string& draftId,
                                        const std::string& token) {
    Draft& d = get(draftId);
    if (d.confirmToken.empty() || token != d.confirmToken)
        throw std::runtime_error("LUMEN-E601 bad confirmation token");
    if (now() > d.expiresAt) {
        d.state = DraftState::Expired;
        d.confirmToken.clear();
        audit_.push_back({now(), "expired", draftId, ""});
        throw std::runtime_error("LUMEN-E601 confirmation expired");
    }
    if (!d.validation.ok) throw std::runtime_error("LUMEN-E600 draft invalid");
    d.confirmToken.clear();  // single use
    d.state = DraftState::Applied;
    std::string obj = d.preview();
    auto prior = applied_.count(draftId)
                     ? std::optional<std::string>(applied_[draftId])
                     : std::nullopt;
    undoStack_.emplace_back(draftId, prior);
    applied_[draftId] = obj;
    audit_.push_back({now(), "apply", draftId, obj});
    return obj;
}

void DraftStore::reject(const std::string& draftId, const std::string& note) {
    Draft& d = get(draftId);
    if (d.state == DraftState::Applied)
        throw std::runtime_error("applied draft: use undo(), not reject()");
    d.state = DraftState::Rejected;
    d.confirmToken.clear();
    audit_.push_back({now(), "reject", draftId, note});
}

std::optional<std::string> DraftStore::undo() {
    if (undoStack_.empty()) return std::nullopt;
    auto [draftId, prior] = undoStack_.back();
    undoStack_.pop_back();
    if (prior) applied_[draftId] = *prior;
    else applied_.erase(draftId);
    drafts_[draftId].state = DraftState::Undone;
    audit_.push_back({now(), "undo", draftId, ""});
    return draftId;
}

// ---------------- error knowledge ----------------
// Registry defined by this slice (LUMEN had no app-wide codes before);
// wiring the core to emit them is integration work, not claimed here.
const std::vector<ErrorInfo>& errorRegistry() {
    static const std::vector<ErrorInfo> reg = {
        {"LUMEN-E100","Patch address conflict","error",
         "Two fixtures claim overlapping DMX channels in one universe.","FIXTURE_FORMAT.md",
         {"same start address patched twice","mode wider than the gap to the next fixture"},
         {"Sort patch by address","Move one fixture or change its mode","Re-run the show checker"}},
        {"LUMEN-E101","Fixture not patched","warning",
         "A fixture exists in the show but has no universe/address.","USER_MANUAL.md",
         {"patch step skipped","profile mode not selected"},
         {"Patch the fixture or remove it from groups/cues"}},
        {"LUMEN-E102","Universe overflow","error",
         "Start address + channel count exceeds 512.","FIXTURE_FORMAT.md",
         {"wide mode patched near the end of a universe"},
         {"Move to the next universe or a lower address"}},
        {"LUMEN-E200","Cue timing smell","warning",
         "Fade/delay/follow values look unintended.","USER_MANUAL.md",
         {"follow time below fade-in","zero fade on a crossfade look"},
         {"Review cue timing in the sequence editor"}},
        {"LUMEN-E201","Empty cue / group","warning",
         "A cue or group references no fixtures or no values.","USER_MANUAL.md",
         {"fixtures unpatched after storing","group stored with empty selection"},
         {"Re-store with a selection, or delete the empty item"}},
        {"LUMEN-E300","Strobe above safety cap","safety",
         "Requested strobe exceeds the photosensitivity cap (default 3 Hz); clamped.","SAFETY.md",
         {"effect speed or director intent above cap"},
         {"Lower strobe Hz; AI intents cannot bypass the cap"}},
        {"LUMEN-E301","Physical output blocked (demo mode)","safety",
         "An action tried to enable physical DMX/network output in demo mode.","SAFETY.md",
         {"adapter output enable attempted","external intent requested transmit"},
         {"Stay on the virtual adapter; unblocking needs Antonio's decision + safety review"}},
        {"LUMEN-E302","Blackout / override active","info",
         "Blackout or manual override wins over AI output, by design.","SAFETY.md",
         {"operator pressed blackout","manual override engaged"},
         {"Release blackout/override when ready"}},
        {"LUMEN-E400","Low director confidence","info",
         "Audio confidence below threshold; conservative looks (dim, no strobe).","AI_ARCHITECTURE.md",
         {"silence or noisy input","unknown section / weak beat"},
         {"Check audio input level and source"}},
        {"LUMEN-E401","No audio input","warning",
         "Automatic mode has no usable audio signal.","AI_ARCHITECTURE.md",
         {"wrong input device","muted interface channel"},
         {"Select the interface input and check levels"}},
        {"LUMEN-E500","Project file invalid","error",
         "The .lumen project failed validation and was not loaded.","PROJECT_FORMAT.md",
         {"truncated or hand-edited file","version mismatch"},
         {"Restore from autosave/backup"}},
        {"LUMEN-E501","Fixture profile invalid","error",
         "A fixture profile failed validation (channel chart / ranges).","FIXTURE_FORMAT.md",
         {"overlapping channels in a mode","missing attribute ranges"},
         {"Fix the profile in Fixture Studio and re-validate"}},
        {"LUMEN-E600","Copilot intent rejected","warning",
         "A proposed intent failed validation and was not applied.","AI_ARCHITECTURE.md",
         {"out-of-range parameter","unknown fixture/group","safety cap violation"},
         {"Fix parameters on the draft and re-propose; nothing was mutated"}},
        {"LUMEN-E601","Confirmation required / expired","info",
         "A draft needs explicit confirmation, or its window expired.","AI_ARCHITECTURE.md",
         {"draft not confirmed in time"},
         {"Review the diff and confirm again for a fresh token"}},
    };
    return reg;
}

std::optional<ErrorInfo> lookupErrorCode(const std::string& text) {
    std::string f = lower(text);
    std::size_t pos = 0;
    while ((pos = f.find("lumen", pos)) != std::string::npos) {
        std::size_t i = pos + 5;
        if (i < f.size() && (f[i] == '-' || f[i] == ' ')) ++i;
        if (i + 3 < f.size() && f[i] == 'e' &&
            std::isdigit((unsigned char)f[i+1]) &&
            std::isdigit((unsigned char)f[i+2]) &&
            std::isdigit((unsigned char)f[i+3])) {
            std::string code = "LUMEN-E" + f.substr(i + 1, 3);
            for (auto& e : errorRegistry())
                if (e.code == code) return e;
            return std::nullopt;
        }
        pos += 5;
    }
    return std::nullopt;
}

std::vector<ErrorInfo> searchErrors(const std::string& query, std::size_t k) {
    if (auto exact = lookupErrorCode(query)) return {*exact};
    std::set<std::string> qt;
    for (auto& t : tokenize(query)) qt.insert(t);
    std::vector<std::pair<double, ErrorInfo>> scored;
    for (auto& e : errorRegistry()) {
        std::set<std::string> et;
        std::string all = e.title + " " + e.meaning;
        for (auto& c : e.causes) all += " " + c;
        for (auto& t : tokenize(all)) et.insert(t);
        int overlap = 0;
        for (auto& t : qt) overlap += et.count(t) ? 1 : 0;
        if (overlap) scored.emplace_back(double(overlap) / std::max<std::size_t>(1, qt.size()), e);
    }
    std::sort(scored.begin(), scored.end(),
              [](auto& a, auto& b) { return a.first > b.first; });
    std::vector<ErrorInfo> out;
    for (auto& [s, e] : scored) {
        if (out.size() >= k) break;
        out.push_back(e);
    }
    return out;
}

std::string explainError(const ErrorInfo& e) {
    std::string out = e.code + " — " + e.title + " [" + e.severity + "]\n" +
                      e.meaning + "\nLikely causes: ";
    for (std::size_t i = 0; i < e.causes.size(); ++i)
        out += (i ? "; " : "") + e.causes[i];
    out += "\nFix: ";
    for (std::size_t i = 0; i < e.fixes.size(); ++i)
        out += (i ? " -> " : "") + e.fixes[i];
    return out + "\nSee " + e.doc + ".";
}

// ---------------- director explanation ----------------
Explanation explainDirector(const DirectorDecision& d) {
    Explanation x;
    if (d.blackout) {
        x.summary = "Blackout is active: it wins over everything, director included.";
        x.safety.push_back("LUMEN-E302 blackout/override");
        x.counterfactuals.push_back("Release blackout to resume automatic looks.");
        return x;
    }
    if (d.manualOverride) {
        x.summary = "Manual override active: director proposes, you decide.";
        x.reasons.push_back("mode=" + d.mode);
        x.safety.push_back("LUMEN-E302 manual override");
        x.counterfactuals.push_back("Release override to hand control back.");
        return x;
    }
    x.summary = d.section + " @ " + fmt("%.0f", d.bpm) + " BPM -> " +
                d.movement + "/" + d.spatial + ", intensity " +
                fmt("%.0f%%", d.intensity * 100) + ", confidence " +
                fmt("%.0f%%", d.confidence * 100) +
                (d.provenance.empty() ? "" : " (" + d.provenance + ")");
    x.reasons.push_back("section '" + d.section + "' detected with " +
                        fmt("%.0f%%", d.sectionConfidence * 100) + " confidence");
    if (d.bpm > 0)
        x.reasons.push_back("tempo " + fmt("%.1f", d.bpm) +
                            " BPM drives movement '" + d.movement + "'");
    x.reasons.push_back("audio energy " + fmt("%.0f%%", d.energy * 100) +
                        " -> intensity " + fmt("%.0f%%", d.intensity * 100));
    if (!d.palette.empty()) {
        std::string p = "palette: ";
        for (std::size_t i = 0; i < d.palette.size(); ++i)
            p += (i ? ", " : "") + d.palette[i];
        x.reasons.push_back(p);
    }
    if (d.confidence < 0.35) {
        x.reasons.push_back("confidence " + fmt("%.0f%%", d.confidence * 100) +
                            " < 35%: conservative look (dim, no strobe) "
                            "by policy (LUMEN-E400)");
        x.counterfactuals.push_back(
            "A clearer section/beat (higher confidence) would allow full "
            "intensity and movement.");
    }
    if (d.strobeHz > 0)
        x.reasons.push_back("strobe " + fmt("%.1f", d.strobeHz) + " Hz requested");
    if (d.strobeHz > kMaxStrobeHz)
        x.safety.push_back("LUMEN-E300 strobe " + fmt("%.1f", d.strobeHz) +
                           " Hz clamped to 3 Hz photosensitivity cap");
    if (d.intensity > 0.9)
        x.safety.push_back("intensity above 90% cap");
    for (auto& v : d.violations) x.safety.push_back("safety limiter: " + v);
    if ((d.section == "chorus" || d.section == "drop") && d.movement == "static")
        x.counterfactuals.push_back(
            "Chorus/drop usually moves; static here suggests low energy or "
            "a calm Teach profile.");
    if (d.provenance.empty())
        x.counterfactuals.push_back(
            "Provenance missing from the decision record — cannot attribute "
            "rule vs model.");
    return x;
}

std::string Explanation::render(const std::string& lang) const {
    bool it = lang == "it";
    std::string out = summary + "\n" + (it ? "Perché:" : "Why:");
    for (auto& r : reasons) out += "\n  - " + r;
    if (!safety.empty()) {
        out += std::string("\n") + (it ? "Sicurezza:" : "Safety:");
        for (auto& s : safety) out += "\n  - " + s;
    }
    if (!counterfactuals.empty()) {
        out += std::string("\n") + (it ? "Cosa cambierebbe:" : "What would change it:");
        for (auto& c : counterfactuals) out += "\n  - " + c;
    }
    return out;
}

// ---------------- offline LM ----------------
std::string NullLm::generate(const std::string&, std::size_t) {
    throw std::runtime_error("no local LM installed; use extractive composer");
}

bool LlamaCppLm::available() const {
#ifdef LUMEN_WITH_LLAMACPP
    if (spec_.sha256.empty() || modelPath_.empty()) return false;
    std::ifstream in(modelPath_, std::ios::binary);
    return in.good();  // checksum verify at load time in the backend slice
#else
    return false;  // backend not bundled; extractive path is the default
#endif
}

std::string LlamaCppLm::generate(const std::string&, std::size_t) {
    throw std::runtime_error(
        "llama.cpp backend unavailable (not bundled / no verified GGUF "
        "model); Copilot stays on the extractive path");
}

std::string groundedPrompt(const std::string& question, const Answer& answer) {
    std::string evidence;
    for (auto& c : answer.citations)
        evidence += "[" + std::to_string(c.n) + "] (" + c.source + " :: " +
                    c.heading + ")\n";
    return "You are LUMEN Copilot, offline. Answer ONLY from the evidence "
           "below, keep [n] citations, say 'not in the docs' if unsure. "
           "Never propose physical DMX output; drafts need confirmation.\n"
           "Evidence:\n" + answer.text + "\nCitations:\n" + evidence +
           "Question: " + question + "\nAnswer:";
}

std::vector<std::string> validateLmOutput(const std::string& text,
                                          const Answer& answer) {
    std::vector<std::string> errors;
    std::set<int> valid, cited;
    for (auto& c : answer.citations) valid.insert(c.n);
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '[') continue;
        std::size_t j = i + 1;
        int v = 0;
        bool any = false;
        while (j < text.size() && std::isdigit((unsigned char)text[j])) {
            v = v * 10 + (text[j++] - '0');
            any = true;
        }
        if (any && j < text.size() && text[j] == ']') cited.insert(v);
    }
    for (int n : cited)
        if (!valid.count(n))
            errors.push_back("LM cited unknown source [" + std::to_string(n) + "]");
    if (!valid.empty() && cited.empty())
        errors.push_back("LM answer has no citations");
    {
        std::string lf = lower(text);
        if (anyWord(lf, {"enable", "transmit"}) &&
            anyWord(lf, {"output", "dmx", "art-net", "artnet"}))
            errors.push_back("LUMEN-E301 LM proposed physical output (blocked)");
    }
    return errors;
}

}  // namespace lumen::copilot
