#include "lumen/converse4/converse4.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::converse4 {

const char* entityKindName(EntityKind k) {
    switch (k) {
        case EntityKind::FixtureGroup: return "fixture_group";
        case EntityKind::Colour: return "colour";
        case EntityKind::Phase: return "phase";
        case EntityKind::Effect: return "effect";
        case EntityKind::Place: return "place";
        case EntityKind::Person: return "person";
        case EntityKind::Other: return "other";
    }
    return "other";
}

namespace {
bool wordBoundaryAt(const std::string& hay, std::size_t pos, std::size_t len) {
    auto word = [](char c) { return std::isalnum((unsigned char)c) || c == '_'; };
    if (pos > 0 && word(hay[pos - 1])) return false;
    if (pos + len < hay.size() && word(hay[pos + len])) return false;
    return true;
}
bool mentionsFolded(const std::string& foldedText, const std::string& term) {
    std::string t = foldText(term);
    if (t.empty()) return false;
    std::size_t p = 0;
    while ((p = foldedText.find(t, p)) != std::string::npos) {
        if (wordBoundaryAt(foldedText, p, t.size())) return true;
        ++p;
    }
    return false;
}
bool containsPhrase(const std::string& folded, const char* phrase) {
    return mentionsFolded(folded, phrase);
}
}  // namespace

bool EntityMemory::registerEntity(Entity e) {
    if (e.id.empty() || e.name.empty()) return false;
    for (auto& x : entities_) {
        if (x.id == e.id) {
            int mentions = x.mentions;
            std::int64_t last = x.lastMentionTurn;
            x = std::move(e);
            x.mentions = mentions;
            x.lastMentionTurn = last;
            return true;
        }
    }
    if (entities_.size() >= kMaxEntities) return false;
    entities_.push_back(std::move(e));
    return true;
}

std::vector<std::string> EntityMemory::observe(const std::string& text,
                                               std::int64_t turnId) {
    std::string folded = foldText(text);
    std::vector<std::string> matched;
    for (auto& e : entities_) {
        bool hit = mentionsFolded(folded, e.name);
        for (const auto& a : e.aliases)
            if (!hit) hit = mentionsFolded(folded, a);
        if (hit) {
            ++e.mentions;
            e.lastMentionTurn = turnId;
            matched.push_back(e.id);
        }
    }
    return matched;
}

double EntityMemory::salience(const std::string& id,
                              std::int64_t atTurn) const {
    for (const auto& e : entities_) {
        if (e.id != id) continue;
        if (e.mentions == 0) return 0.0;
        std::int64_t age = atTurn - e.lastMentionTurn;
        if (age < 0) age = 0;
        return e.mentions / (1.0 + 0.25 * (double)age);
    }
    return 0.0;
}

std::vector<Entity> EntityMemory::ranked(
    std::int64_t atTurn, std::optional<EntityKind> kind) const {
    std::vector<Entity> out;
    for (const auto& e : entities_)
        if ((!kind || e.kind == *kind) && e.mentions > 0) out.push_back(e);
    std::sort(out.begin(), out.end(), [&](const Entity& a, const Entity& b) {
        double sa = salience(a.id, atTurn), sb = salience(b.id, atTurn);
        if (sa != sb) return sa > sb;
        return a.lastMentionTurn > b.lastMentionTurn;
    });
    return out;
}

Resolution EntityMemory::resolve(const std::string& text,
                                 std::int64_t atTurn,
                                 std::optional<EntityKind> kind) const {
    Resolution r;
    std::string folded = foldText(text);
    // Direct naming wins over pronouns.
    std::vector<std::string> named;
    for (const auto& e : entities_) {
        if (kind && e.kind != *kind) continue;
        bool hit = mentionsFolded(folded, e.name);
        for (const auto& a : e.aliases)
            if (!hit) hit = mentionsFolded(folded, a);
        if (hit) named.push_back(e.id);
    }
    static const char* kRefs[] = {
        // IT
        "quelli", "quelle", "quello", "quella", "questi", "queste",
        "questo", "questa", "lo stesso", "la stessa", "gli stessi",
        "le stesse", "stesso colore", "stessa cosa", "loro", "essi",
        "come prima", "uguale a prima",
        // EN
        "them", "those", "these", "that one", "this one", "the same",
        "same colour", "same color", "same as before", "like before",
        "it", "they",
    };
    for (const char* p : kRefs)
        if (containsPhrase(folded, p)) { r.referenceDetected = true; break; }

    if (named.size() == 1) {
        r.status = ResolutionStatus::Resolved;
        r.entityId = named[0];
        r.candidates = named;
        r.confidence = 0.95;
        r.explanation = "entity named explicitly";
        return r;
    }
    if (named.size() > 1) {
        r.status = ResolutionStatus::Ambiguous;
        r.candidates = named;
        r.confidence = 0.4;
        r.explanation = "multiple entities named";
        return r;
    }
    if (!r.referenceDetected) {
        r.explanation = "no reference phrase";
        return r;
    }
    auto cand = ranked(atTurn, kind);
    for (const auto& e : cand) r.candidates.push_back(e.id);
    if (cand.empty()) {
        r.explanation = "reference with no remembered entity";
        return r;
    }
    double top = salience(cand[0].id, atTurn);
    if (cand.size() > 1) {
        double second = salience(cand[1].id, atTurn);
        if (top > 0 && second >= 0.85 * top) {
            r.status = ResolutionStatus::Ambiguous;
            r.confidence = 0.45;
            r.explanation = "top candidates too close in salience";
            return r;
        }
    }
    r.status = ResolutionStatus::Resolved;
    r.entityId = cand[0].id;
    r.confidence = std::min(0.9, 0.55 + 0.1 * top);
    r.explanation = "most salient remembered entity";
    return r;
}

std::size_t EntityMemory::prune(std::int64_t atTurn, std::int64_t maxAge) {
    std::size_t before = entities_.size();
    entities_.erase(
        std::remove_if(entities_.begin(), entities_.end(),
                       [&](const Entity& e) {
                           return e.lastMentionTurn >= 0 &&
                                  atTurn - e.lastMentionTurn > maxAge;
                       }),
        entities_.end());
    return before - entities_.size();
}

}  // namespace lumen::converse4
