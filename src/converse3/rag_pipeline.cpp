// converse3: grounded RAG pipeline (retrieve -> extractive -> optional
// validated LM rephrase -> fallback), with a bounded LRU answer cache.
#include "lumen/converse3/converse3.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace lumen::converse3 {
namespace {
std::string lowerFold(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower((unsigned char)c));
    return s;
}
std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}
std::vector<std::string> sentences(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : text) {
        cur += c;
        if (c == '.' || c == '!' || c == '?' || c == '\n') {
            if (!trim(cur).empty()) out.push_back(trim(cur));
            cur.clear();
        }
    }
    if (!trim(cur).empty()) out.push_back(trim(cur));
    return out;
}
// Cut to a char budget at the last sentence boundary that keeps at
// least half the budget; otherwise hard-cut with an ellipsis marker.
std::string trimToChars(const std::string& text, std::size_t maxChars,
                        bool& trimmed) {
    trimmed = false;
    if (text.size() <= maxChars) return text;
    trimmed = true;
    std::size_t cut = text.rfind(". ", maxChars);
    if (cut == std::string::npos || cut < maxChars / 2)
        cut = text.rfind(' ', maxChars);
    if (cut == std::string::npos || cut == 0) cut = maxChars;
    return trim(text.substr(0, cut + 1)) + " …";
}
std::set<std::string> numbersIn(const std::string& text) {
    std::set<std::string> out;
    for (std::size_t i = 0; i < text.size();) {
        if (std::isdigit((unsigned char)text[i])) {
            std::size_t j = i;
            std::string n;
            while (j < text.size() &&
                   (std::isdigit((unsigned char)text[j]) || text[j] == '.' ||
                    text[j] == ','))
                n += text[j++];
            while (!n.empty() && (n.back() == '.' || n.back() == ','))
                n.pop_back();
            // Normalise decimal separator + leading zeros.
            std::replace(n.begin(), n.end(), ',', '.');
            const auto dot = n.find('.');
            std::string whole = dot == std::string::npos ? n : n.substr(0, dot);
            const auto nz = whole.find_first_not_of('0');
            whole = nz == std::string::npos ? "0" : whole.substr(nz);
            out.insert(dot == std::string::npos
                           ? whole
                           : whole + n.substr(dot));
            i = j;
        } else {
            ++i;
        }
    }
    return out;
}
bool containsAny(const std::string& hay,
                 std::initializer_list<const char*> needles) {
    for (const char* n : needles)
        if (hay.find(n) != std::string::npos) return true;
    return false;
}
}  // namespace

std::size_t estimateTokens(const std::string& text) {
    return (text.size() + 3) / 4;
}

Retrieval retrieve(const copilot::HybridIndex& index,
                   const std::string& query, const TierPlan& plan,
                   double minScore) {
    Retrieval out;
    out.expandedQuery = converse2::expandQuery(query);
    const std::size_t want = std::max<std::size_t>(plan.ragChunks, 1);
    // Over-fetch, then dedupe/diversify down to the plan depth.
    auto hits = index.search(out.expandedQuery, want * 3);
    if (hits.empty()) return out;
    out.bestScore = hits.front().tfidf;
    if (out.bestScore < minScore) return out;  // abstain: weak evidence

    std::set<std::string> seenSection;
    std::map<std::string, int> perSource;
    std::size_t budgetChars =
        plan.evidenceTokens ? plan.evidenceTokens * 4 : 0;
    for (const auto& hit : hits) {
        if (out.evidence.size() >= want) break;
        const copilot::Chunk& c = index.chunks()[hit.chunkIndex];
        const std::string key = c.source + "\n" + c.heading;
        if (!seenSection.insert(key).second) continue;
        if (perSource[c.source] >= 2) continue;  // diversity cap
        Evidence ev;
        ev.chunk = c;
        ev.score = hit.score;
        if (budgetChars) {
            if (budgetChars < 160) break;  // no room for a useful chunk
            const std::size_t share =
                std::max<std::size_t>(budgetChars / (want - out.evidence.size()),
                                      160);
            ev.chunk.text = trimToChars(c.text, share, ev.trimmed);
            budgetChars -= std::min(budgetChars, ev.chunk.text.size());
        }
        ++perSource[c.source];
        ev.citation = static_cast<int>(out.evidence.size()) + 1;
        out.evidence.push_back(std::move(ev));
    }
    out.abstained = out.evidence.empty();
    return out;
}

std::string extractiveAnswer(const std::string& query,
                             const std::vector<Evidence>& evidence) {
    const auto qtoks = copilot::tokenize(converse2::expandQuery(query));
    const std::set<std::string> qset(qtoks.begin(), qtoks.end());
    std::vector<std::string> parts;
    for (const auto& ev : evidence) {
        if (parts.size() >= 3) break;
        std::string best;
        int bestOverlap = -1;
        for (const auto& s : sentences(ev.chunk.text)) {
            if (s.size() < 25) continue;  // headings/fragments
            const auto toks = copilot::tokenize(s);
            int overlap = 0;
            for (const auto& t : toks)
                if (qset.count(t)) ++overlap;
            if (overlap > bestOverlap) {
                bestOverlap = overlap;
                best = s;
            }
        }
        if (best.empty()) continue;
        if (best.back() != '.' && best.back() != '!' && best.back() != '?')
            best += '.';
        parts.push_back(best + " [" + std::to_string(ev.citation) + "]");
    }
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) out += ' ';
        out += parts[i];
    }
    return out;
}

std::vector<copilot::Citation> citationsOf(
    const std::vector<Evidence>& evidence) {
    std::vector<copilot::Citation> out;
    for (const auto& ev : evidence) {
        copilot::Citation c;
        c.n = ev.citation;
        c.source = ev.chunk.source;
        c.heading = ev.chunk.heading;
        c.lineStart = ev.chunk.lineStart;
        c.lineEnd = ev.chunk.lineEnd;
        c.score = ev.score;
        out.push_back(std::move(c));
    }
    return out;
}

PromptAssembly assemblePrompt(const std::string& question,
                              const std::vector<Evidence>& evidence,
                              const std::vector<HistoryTurn>& history,
                              const TierPlan& plan, const std::string& lang) {
    PromptAssembly out;
    const std::string system =
        "You are LUMEN Copilot, offline. Rephrase ONLY the evidence "
        "below, keep every [n] citation, invent no numbers or facts, "
        "say 'not in the docs' if the evidence does not answer. Never "
        "propose physical DMX/Art-Net/sACN output; changes are drafts "
        "needing explicit confirmation. Answer in " +
        std::string(lang == "it" ? "Italian" : "English") + ".\n";
    const std::size_t context = plan.contextTokens ? plan.contextTokens : 4096;
    const std::size_t reserve = plan.maxReplyTokens + 64;
    std::size_t budget =
        context > reserve ? context - reserve : context / 2;
    auto fits = [&](const std::string& piece) {
        return estimateTokens(piece) <= budget;
    };
    std::string prompt = system;
    budget -= std::min(budget, estimateTokens(system));

    std::string evBlock = "Evidence:\n";
    for (const auto& ev : evidence) {
        const std::string piece = "[" + std::to_string(ev.citation) + "] (" +
                                  ev.chunk.source + " :: " +
                                  ev.chunk.heading + ")\n" + ev.chunk.text +
                                  "\n";
        if (!fits(piece)) {
            out.truncated = true;
            continue;  // lower-ranked evidence drops first
        }
        evBlock += piece;
        budget -= estimateTokens(piece);
        ++out.evidenceUsed;
    }
    // History newest-first into the remaining budget, emitted in order.
    std::vector<const HistoryTurn*> kept;
    for (auto it = history.rbegin(); it != history.rend(); ++it) {
        const std::string piece =
            "User: " + it->first + "\nAssistant: " + it->second + "\n";
        if (!fits(piece)) {
            out.truncated = true;
            break;
        }
        budget -= estimateTokens(piece);
        kept.push_back(&*it);
    }
    out.historyTurnsUsed = kept.size();
    if (!kept.empty()) {
        prompt += "Conversation so far:\n";
        for (auto it = kept.rbegin(); it != kept.rend(); ++it)
            prompt += "User: " + (*it)->first + "\nAssistant: " + (*it)->second + "\n";
    }
    prompt += evBlock + "Question: " + question + "\nAnswer:";
    out.prompt = std::move(prompt);
    out.promptTokensEst = estimateTokens(out.prompt);
    return out;
}

std::vector<std::string> validateGenerated(
    const std::string& text, const std::vector<Evidence>& evidence,
    const std::string& question, std::size_t maxChars) {
    copilot::Answer probe;
    probe.citations = citationsOf(evidence);
    auto errors = copilot::validateLmOutput(text, probe);
    if (trim(text).empty()) errors.push_back("LM answer is empty");
    if (text.size() > maxChars) errors.push_back("LM answer too long");
    // No invented numbers: every number must appear in evidence/question.
    std::set<std::string> allowed = numbersIn(question);
    for (const auto& ev : evidence) {
        for (auto& n : numbersIn(ev.chunk.text)) allowed.insert(n);
        allowed.insert(std::to_string(ev.citation));
    }
    for (const auto& n : numbersIn(text)) {
        // Citation markers [n] are already checked above.
        if (!allowed.count(n))
            errors.push_back("LM invented number " + n);
    }
    const std::string lf = lowerFold(text);
    if (containsAny(lf, {"enable output", "transmit dmx", "attiva l'uscita",
                         "attiva uscita", "trasmetti dmx", "manda dmx",
                         "physical output", "uscita fisica"}) &&
        std::find_if(errors.begin(), errors.end(), [](const std::string& e) {
            return e.find("E301") != std::string::npos;
        }) == errors.end())
        errors.push_back("LUMEN-E301 LM proposed physical output (blocked)");
    return errors;
}

// ------------------------------ pipeline ----------------------------
RagPipeline::RagPipeline(const copilot::HybridIndex* index, TierPlan plan,
                         Config cfg)
    : index_(index), plan_(plan), cfg_(cfg) {}
void RagPipeline::setPlan(TierPlan plan) {
    plan_ = plan;
    clearCache();
}
void RagPipeline::setBackend(std::shared_ptr<ILmBackend> backend) {
    backend_ = std::move(backend);
    clearCache();
}
void RagPipeline::clearCache() {
    cache_.clear();
    lru_.clear();
}

PipelineResult RagPipeline::ask(const std::string& question,
                               const AskOptions& opts) {
    PipelineResult r;
    r.tier = plan_.tier;
    const std::string q = trim(question);
    r.language = opts.lang.empty()
                     ? (converse2::detectLanguage(q) == converse2::Lang::It
                            ? "it"
                            : "en")
                     : opts.lang;
    if (q.empty()) {
        r.abstained = true;
        r.text = r.language == "it" ? "Dimmi pure: cosa ti serve?"
                                    : "Go ahead: what do you need?";
        return r;
    }
    // Safety route short-circuits before retrieval or generation.
    if (converse2::routeTechHelp(q).route ==
        converse2::TechRoute::SafetyRefusal) {
        r.refused = true;
        r.abstained = true;
        r.text = r.language == "it"
                     ? "Non posso attivare uscite fisiche: LUMEN è in "
                       "modalità demo, uscita solo virtuale. Posso però "
                       "preparare una bozza da confermare."
                     : "I cannot enable physical output: LUMEN is in demo "
                       "mode, virtual output only. I can prepare a draft "
                       "for you to confirm instead.";
        r.notes.push_back("safety refusal route; no retrieval, no LM");
        return r;
    }
    const std::string cacheKey =
        lowerFold(q) + "|" + perfprofile::aiTierName(plan_.tier) + "|" +
        (backend_ ? backend_->id() : std::string("none")) + "|" + r.language;
    if (cfg_.cacheEntries > 0) {
        auto it = cache_.find(cacheKey);
        if (it != cache_.end()) {
            const bool fresh =
                opts.nowSeconds <= 0 || it->second.storedAt <= 0 ||
                opts.nowSeconds - it->second.storedAt <= cfg_.cacheTtlSeconds;
            if (fresh) {
                lru_.remove(cacheKey);
                lru_.push_front(cacheKey);
                PipelineResult hit = it->second.result;
                hit.cacheHit = true;
                if (opts.onToken && !hit.text.empty()) opts.onToken(hit.text);
                return hit;
            }
            cache_.erase(it);
            lru_.remove(cacheKey);
        }
    }
    if (!index_) {
        r.abstained = true;
        r.text = r.language == "it"
                     ? "Indice documentale non disponibile: non invento "
                       "risposte."
                     : "Document index unavailable: I will not invent an "
                       "answer.";
        r.notes.push_back("no RAG index bound");
        return r;
    }
    const Retrieval ret = retrieve(*index_, q, plan_, cfg_.minScore);
    r.evidenceUsed = ret.evidence.size();
    r.confidence = std::clamp(ret.bestScore, 0.0, 1.0);
    if (ret.abstained) {
        r.abstained = true;
        r.text = r.language == "it"
                     ? "Non ho trovato nulla di affidabile nei documenti "
                       "locali su questo. Prova a riformulare."
                     : "I found nothing reliable in the local docs on "
                       "that. Try rephrasing, or check the manual.";
        r.notes.push_back("abstained: weak/no evidence; LM not called");
        return r;  // abstentions are not cached (docs may be re-indexed)
    }
    r.citations = citationsOf(ret.evidence);
    const std::string extractive = extractiveAnswer(q, ret.evidence);
    r.text = extractive;

    const bool wantLm = opts.useLm && plan_.lmAllowed && backend_ &&
                        backend_->available();
    if (opts.useLm && plan_.lmAllowed && !wantLm) {
        r.degraded = true;
        r.notes.push_back("LM tier planned but backend unavailable; "
                          "extractive answer served");
    }
    if (wantLm) {
        r.backendId = backend_->id();
        const PromptAssembly pa =
            assemblePrompt(q, ret.evidence, opts.history, plan_, r.language);
        r.promptTokensEst = pa.promptTokensEst;
        if (pa.truncated)
            r.notes.push_back("prompt trimmed to context budget");
        if (pa.evidenceUsed == 0) {
            r.degraded = true;
            r.notes.push_back("no evidence fits context; extractive served");
        } else {
            GenerationRequest req;
            req.prompt = pa.prompt;
            req.maxTokens = plan_.maxReplyTokens;
            req.temperature = plan_.temperature;
            req.topP = plan_.topP;
            req.repeatPenalty = plan_.repeatPenalty;
            req.timeoutMs = plan_.timeoutMs;
            if (plan_.streamingAllowed) req.onToken = opts.onToken;
            if (!backend_->loaded()) backend_->load();
            const GenerationResult gen = backend_->generate(req, opts.cancel);
            r.latencyMs = gen.latencyMs;
            r.generatedTokens = gen.generatedTokens;
            if (!gen.ok()) {
                r.degraded = true;
                r.notes.push_back(std::string("LM ") + toString(gen.finish) +
                                  (gen.error.empty() ? "" : ": " + gen.error) +
                                  "; extractive fallback");
            } else {
                auto errors = validateGenerated(gen.text, ret.evidence, q);
                if (errors.empty()) {
                    r.text = trim(gen.text);
                    r.lmUsed = true;
                } else {
                    r.degraded = true;
                    for (auto& e : errors)
                        r.notes.push_back("LM output rejected: " + e);
                    r.notes.push_back("extractive fallback served");
                }
            }
        }
    }
    if (cfg_.cacheEntries > 0) {
        cache_[cacheKey] = CacheEntry{r, opts.nowSeconds};
        lru_.remove(cacheKey);
        lru_.push_front(cacheKey);
        while (cache_.size() > cfg_.cacheEntries && !lru_.empty()) {
            cache_.erase(lru_.back());
            lru_.pop_back();
        }
    }
    return r;
}

}  // namespace lumen::converse3
