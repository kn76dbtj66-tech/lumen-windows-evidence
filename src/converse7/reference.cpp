// converse7: referring-expression resolution + set expressions.
#include "lumen/converse7/converse7.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::converse7 {

const char* refStatusName(RefStatus s) {
    switch (s) {
        case RefStatus::Resolved: return "resolved";
        case RefStatus::Ambiguous: return "ambiguous";
        case RefStatus::None: return "none";
    }
    return "none";
}

namespace {
bool anyOf(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps)
        if (containsPhrase(f, p)) return true;
    return false;
}

std::optional<int> ordinalOf(const std::string& f) {
    static const std::pair<const char*, int> ord[] = {
        {"primo", 1}, {"prima", 1}, {"first", 1},
        {"secondo", 2}, {"seconda", 2}, {"second", 2},
        {"terzo", 3}, {"terza", 3}, {"third", 3},
        {"quarto", 4}, {"quarta", 4}, {"fourth", 4},
        {"quinto", 5}, {"quinta", 5}, {"fifth", 5},
        {"sesto", 6}, {"sesta", 6}, {"sixth", 6},
        {"settimo", 7}, {"settima", 7}, {"seventh", 7},
        {"ottavo", 8}, {"ottava", 8}, {"eighth", 8},
        {"nono", 9}, {"nona", 9}, {"ninth", 9},
        {"decimo", 10}, {"decima", 10}, {"tenth", 10},
    };
    for (auto& [w, n] : ord)
        if (containsPhrase(f, w)) return n;
    return std::nullopt;
}

double dist(const Candidate& a, double x, double y, double z) {
    double dx = a.x - x, dy = a.y - y, dz = a.z - z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// Longest label/group mention in the text wins as the anchor.
const Candidate* mentioned(const std::string& f,
                           const std::vector<Candidate>& cs,
                           const std::string& excludeId = "") {
    const Candidate* best = nullptr;
    std::size_t bestLen = 0;
    for (const auto& c : cs) {
        if (c.id == excludeId) continue;
        for (const std::string& name : {foldText(c.label), foldText(c.group)}) {
            if (name.size() > bestLen && containsPhrase(f, name)) {
                best = &c;
                bestLen = name.size();
            }
        }
    }
    return best;
}
}  // namespace

RefResult resolveReference(const std::string& text,
                           const std::vector<Candidate>& candidates,
                           const std::string& focusId) {
    RefResult out;
    std::string f = foldText(trim(text));
    if (f.empty() || candidates.empty()) return out;

    // Working pool of indices; explicit constraints filter it.
    std::vector<std::size_t> pool;
    for (std::size_t i = 0; i < candidates.size(); ++i) pool.push_back(i);
    auto filter = [&](auto pred, const char* reason) {
        std::vector<std::size_t> kept;
        for (auto i : pool)
            if (pred(candidates[i])) kept.push_back(i);
        if (!kept.empty() && kept.size() < pool.size()) {
            pool = kept;
            out.reasons.push_back(reason);
        } else if (kept.empty()) {
            pool.clear();
            out.reasons.push_back(std::string("no-match:") + reason);
        }
    };

    if (anyOf(f, {"selezionato", "selezionata", "selezionati", "selected"}))
        filter([](const Candidate& c) { return c.selected; }, "selected");
    if (anyOf(f, {"evidenziato", "evidenziata", "highlighted"}))
        filter([](const Candidate& c) { return c.highlighted; }, "highlighted");
    if (pool.empty()) return out;

    // Relational anchors: "accanto a X" / "next to X", "tra X e Y".
    bool relational = anyOf(f, {"accanto", "vicino a", "next to", "beside",
                                "a fianco"});
    bool between = anyOf(f, {"tra", "fra", "between"});
    const Candidate* anchor = nullptr;
    const Candidate* anchor2 = nullptr;
    if (relational || between) {
        // Anchors are mentioned candidates; the referent is not one.
        std::vector<const Candidate*> hits;
        for (const auto& c : candidates) {
            std::string label = foldText(c.label);
            if (!label.empty() && containsPhrase(f, label)) hits.push_back(&c);
        }
        if (between && hits.size() >= 2) {
            anchor = hits[0];
            anchor2 = hits[1];
        } else if (relational && !hits.empty()) {
            anchor = hits[0];
        }
        if (anchor) {
            std::string a1 = anchor->id;
            std::string a2 = anchor2 ? anchor2->id : "";
            filter([&](const Candidate& c) { return c.id != a1 && c.id != a2; },
                   "relational-excludes-anchor");
            if (pool.empty()) return out;
        }
    }

    // Label/group mention as a plain constraint (not relational).
    if (!anchor) {
        if (const Candidate* m = mentioned(f, candidates)) {
            std::string g = foldText(m->group);
            std::string l = foldText(m->label);
            bool labelHit = !l.empty() && containsPhrase(f, l);
            if (labelHit && !g.empty() && containsPhrase(f, g) && g != l) {
                // Both mentioned: prefer the exact label.
                filter([&](const Candidate& c) { return foldText(c.label) == l; },
                       "label");
            } else if (labelHit) {
                // A label shared by several candidates stays a pool.
                filter([&](const Candidate& c) { return foldText(c.label) == l; },
                       "label");
            } else {
                filter([&](const Candidate& c) { return foldText(c.group) == g; },
                       "group");
            }
            if (pool.empty()) return out;
        }
    }

    // Ordinal picks from display order within the pool.
    bool last = anyOf(f, {"ultimo", "ultima", "last"});
    auto ord = ordinalOf(f);
    if (ord || last) {
        std::vector<std::size_t> sorted = pool;
        std::stable_sort(sorted.begin(), sorted.end(), [&](std::size_t a,
                                                            std::size_t b) {
            return candidates[a].order < candidates[b].order;
        });
        std::size_t idx = last ? sorted.size() - 1
                               : static_cast<std::size_t>(*ord - 1);
        if (idx >= sorted.size()) {
            out.reasons.push_back("ordinal-out-of-range");
            return out;
        }
        out.status = RefStatus::Resolved;
        out.ids = {candidates[sorted[idx]].id};
        out.score = 1.0;
        out.reasons.push_back(last ? "last" : "ordinal");
        return out;
    }

    // Spatial / proximity ranking.
    struct Scored { std::size_t i; double score; };
    std::vector<Scored> scored;
    double minX = 1e18, maxX = -1e18, minY = 1e18, maxY = -1e18;
    for (auto i : pool) {
        minX = std::min(minX, candidates[i].x);
        maxX = std::max(maxX, candidates[i].x);
        minY = std::min(minY, candidates[i].y);
        maxY = std::max(maxY, candidates[i].y);
    }
    auto norm = [](double v, double lo, double hi) {
        return hi > lo ? (v - lo) / (hi - lo) : 0.5;
    };
    // Spatial words inside an anchor's own label ("Wash Left") must
    // not act as spatial cues for the referent.
    std::string fs = f;
    for (const Candidate* a : {anchor, anchor2}) {
        if (!a) continue;
        std::string label = foldText(a->label);
        for (auto pos = fs.find(label); pos != std::string::npos;
             pos = fs.find(label))
            fs.replace(pos, label.size(), " ");
    }
    bool left = anyOf(fs, {"sinistra", "left"});
    bool right = anyOf(fs, {"destra", "right"});
    bool center = anyOf(fs, {"centro", "centrale", "center", "centre",
                            "middle"});
    bool top = anyOf(fs, {"alto", "alta", "sopra", "top", "upper", "above"});
    bool bottom = anyOf(fs, {"basso", "bassa", "sotto", "bottom", "lower",
                            "below"});
    bool near = anyOf(fs, {"vicino", "vicina", "nearest", "closest", "near"});
    bool far = anyOf(fs, {"lontano", "lontana", "farthest", "furthest", "far"});
    bool anySpatial = left || right || center || top || bottom || near || far;

    double fx = 0, fy = 0, fz = 0;
    if (anchor2) {
        fx = (anchor->x + anchor2->x) / 2;
        fy = (anchor->y + anchor2->y) / 2;
        fz = (anchor->z + anchor2->z) / 2;
        near = true;
        anySpatial = true;
        out.reasons.push_back("between");
    } else if (anchor) {
        fx = anchor->x; fy = anchor->y; fz = anchor->z;
        near = true;
        anySpatial = true;
        out.reasons.push_back("next-to");
    } else if (!focusId.empty()) {
        for (const auto& c : candidates)
            if (c.id == focusId) { fx = c.x; fy = c.y; fz = c.z; }
    }
    double maxDist = 0;
    for (auto i : pool) maxDist = std::max(maxDist, dist(candidates[i], fx, fy, fz));

    for (auto i : pool) {
        const auto& c = candidates[i];
        double s = 0.0;
        int terms = 0;
        if (left) { s += 1.0 - norm(c.x, minX, maxX); ++terms; }
        if (right) { s += norm(c.x, minX, maxX); ++terms; }
        if (center) {
            s += 1.0 - std::fabs(norm(c.x, minX, maxX) - 0.5) * 2;
            ++terms;
        }
        if (top) { s += norm(c.y, minY, maxY); ++terms; }
        if (bottom) { s += 1.0 - norm(c.y, minY, maxY); ++terms; }
        if (near) {
            s += maxDist > 0 ? 1.0 - dist(c, fx, fy, fz) / maxDist : 1.0;
            ++terms;
        }
        if (far) {
            s += maxDist > 0 ? dist(c, fx, fy, fz) / maxDist : 0.0;
            ++terms;
        }
        scored.push_back({i, terms ? s / terms : 0.0});
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const Scored& a, const Scored& b) {
                         return a.score > b.score;
                     });

    if (pool.size() == 1) {
        out.status = RefStatus::Resolved;
        out.ids = {candidates[pool[0]].id};
        out.score = anySpatial ? scored[0].score : 1.0;
        if (out.reasons.empty()) out.reasons.push_back("only-candidate");
        return out;
    }
    if (!anySpatial) {
        // Several fit and nothing distinguishes them: say so.
        out.status = RefStatus::Ambiguous;
        for (auto i : pool) out.ids.push_back(candidates[i].id);
        out.reasons.push_back("no-distinguishing-cue");
        return out;
    }
    if (left) out.reasons.push_back("left");
    if (right) out.reasons.push_back("right");
    if (center) out.reasons.push_back("center");
    if (top) out.reasons.push_back("top");
    if (bottom) out.reasons.push_back("bottom");
    if (near && !anchor) out.reasons.push_back("near");
    if (far) out.reasons.push_back("far");
    out.score = scored[0].score;
    if (scored.size() > 1 && scored[0].score - scored[1].score < 0.05) {
        out.status = RefStatus::Ambiguous;
        out.ids = {candidates[scored[0].i].id, candidates[scored[1].i].id};
        out.reasons.push_back("spatial-tie");
        return out;
    }
    out.status = RefStatus::Resolved;
    out.ids = {candidates[scored[0].i].id};
    return out;
}

// -------------------------------------------------------- set expressions
namespace {
bool itemInGroup(const SetItem& it, const std::string& foldedGroup) {
    for (const auto& g : it.groups)
        if (foldText(g) == foldedGroup) return true;
    return false;
}
// Group names mentioned in the text, longest first.
std::vector<std::string> mentionedGroups(const std::string& f,
                                         const std::vector<SetItem>& items) {
    std::set<std::string> all;
    for (const auto& it : items)
        for (const auto& g : it.groups) all.insert(foldText(g));
    std::vector<std::string> hits;
    for (const auto& g : all)
        if (!g.empty() && containsPhrase(f, g)) hits.push_back(g);
    std::sort(hits.begin(), hits.end(),
              [](const std::string& a, const std::string& b) {
                  return a.size() > b.size();
              });
    return hits;
}
// First count after a marker phrase ("almeno tre", "first 3").
std::optional<int> countAfter(const std::string& f,
                              std::initializer_list<const char*> markers) {
    auto words = splitWords(f);
    for (const char* m : markers) {
        auto mw = splitWords(m);
        for (std::size_t i = 0; i + mw.size() < words.size(); ++i) {
            bool match = true;
            for (std::size_t j = 0; j < mw.size(); ++j)
                if (words[i + j] != mw[j]) match = false;
            if (!match) continue;
            if (auto n = parseSmallNumber(words[i + mw.size()]))
                return static_cast<int>(*n);
        }
    }
    return std::nullopt;
}
}  // namespace

SetResult applySetExpression(const std::string& text,
                             const std::vector<SetItem>& items) {
    SetResult out;
    std::string f = foldText(trim(text));
    if (f.empty() || items.empty()) {
        out.operation = "none-recognised";
        return out;
    }
    auto groups = mentionedGroups(f, items);
    auto allIds = [&] {
        std::vector<std::string> ids;
        for (const auto& it : items) ids.push_back(it.id);
        return ids;
    };
    auto groupIds = [&](const std::string& g) {
        std::vector<std::string> ids;
        for (const auto& it : items)
            if (itemInGroup(it, g)) ids.push_back(it.id);
        return ids;
    };
    auto cap = [&](std::vector<std::string> ids, int n, bool exact) {
        if (static_cast<int>(ids.size()) > n) {
            ids.resize(static_cast<std::size_t>(std::max(n, 0)));
            out.truncated = true;
        } else if (static_cast<int>(ids.size()) < n) {
            out.underfilled = true;
            if (exact) { /* still return what exists, flagged */ }
        }
        return ids;
    };

    if (anyOf(f, {"nessuno", "nessuna", "none", "nobody", "nothing"})) {
        out.operation = "none";
        return out;
    }
    // Base set: selected / group / all.
    std::vector<std::string> base;
    std::string baseOp;
    if (anyOf(f, {"selezionati", "selezionate", "selected"})) {
        for (const auto& it : items)
            if (it.selected) base.push_back(it.id);
        baseOp = "selected";
    } else if (!groups.empty() &&
               !anyOf(f, {"tranne", "except", "senza", "without",
                          "esclusi", "excluding"})) {
        base = groupIds(groups[0]);
        baseOp = anyOf(f, {"solo", "only", "soltanto"}) ? "only" : "group";
    } else {
        base = allIds();
        baseOp = "all";
    }
    // Exclusions subtract mentioned groups from the base.
    if (anyOf(f, {"tranne", "except", "senza", "without", "esclusi",
                  "excluding"}) &&
        !groups.empty()) {
        for (const auto& g : groups) base = setDifference(base, groupIds(g));
        // Preserve input order after the sorted difference.
        std::set<std::string> keep(base.begin(), base.end());
        base.clear();
        for (const auto& it : items)
            if (keep.count(it.id)) base.push_back(it.id);
        out.operation = "all-except";
        out.ids = base;
        return out;
    }
    if (auto n = countAfter(f, {"i primi", "le prime", "first"})) {
        out.operation = "first-n";
        out.ids = cap(base, *n, false);
        return out;
    }
    if (auto n = countAfter(f, {"almeno", "at least", "minimo"})) {
        out.operation = "at-least";
        out.ids = cap(base, *n, false);
        return out;
    }
    if (auto n = countAfter(f, {"al massimo", "at most", "massimo"})) {
        out.operation = "at-most";
        out.ids = cap(base, *n, false);
        return out;
    }
    if (auto n = countAfter(f, {"esattamente", "exactly", "precisamente"})) {
        out.operation = "exactly";
        out.ids = cap(base, *n, true);
        return out;
    }
    bool recognised = baseOp != "all" ||
                      anyOf(f, {"tutti", "tutte", "all", "every", "ogni"});
    if (!recognised) {
        out.operation = "none-recognised";
        return out;
    }
    out.operation = baseOp;
    out.ids = base;
    return out;
}

std::vector<std::string> setUnion(const std::vector<std::string>& a,
                                  const std::vector<std::string>& b) {
    std::set<std::string> s(a.begin(), a.end());
    s.insert(b.begin(), b.end());
    return {s.begin(), s.end()};
}
std::vector<std::string> setIntersect(const std::vector<std::string>& a,
                                      const std::vector<std::string>& b) {
    std::set<std::string> sb(b.begin(), b.end()), out;
    for (const auto& x : a)
        if (sb.count(x)) out.insert(x);
    return {out.begin(), out.end()};
}
std::vector<std::string> setDifference(const std::vector<std::string>& a,
                                       const std::vector<std::string>& b) {
    std::set<std::string> sb(b.begin(), b.end()), out;
    for (const auto& x : a)
        if (!sb.count(x)) out.insert(x);
    return {out.begin(), out.end()};
}

}  // namespace lumen::converse7
