#include "lumen/core23/exact_cover.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "json_util.hpp"

namespace lumen::core23 {
namespace {
using namespace detail;
constexpr const char* kMod = "exactcover";
}  // namespace

[[noreturn]] void ExactCover::reject(const std::string& m) const {
    ++stats_.rejected;
    fail(kMod, m);
}
void ExactCover::requireId(const std::string& id, const char* what) const {
    if (id.empty() || id.size() > kMaxIdLen)
        reject(std::string(what) + " id empty or over 128 bytes");
}
bool ExactCover::hasElement(const std::string& id) const {
    return std::binary_search(elements_.begin(), elements_.end(), id);
}
bool ExactCover::hasRow(const std::string& id) const {
    return std::any_of(rows_.begin(), rows_.end(),
                       [&](const ExactCoverRow& r) { return r.id == id; });
}
ExactCoverRow& ExactCover::findRow(const std::string& id) {
    for (auto& r : rows_)
        if (r.id == id) return r;
    reject("unknown row '" + id + "'");
}
const ExactCoverRow& ExactCover::findRow(const std::string& id) const {
    for (const auto& r : rows_)
        if (r.id == id) return r;
    reject("unknown row '" + id + "'");
}
void ExactCover::addElement(const std::string& id) {
    requireId(id, "element");
    if (hasElement(id)) reject("duplicate element '" + id + "'");
    if (elements_.size() >= kMaxElements) reject("element cap exceeded");
    elements_.insert(
        std::lower_bound(elements_.begin(), elements_.end(), id), id);
    ++stats_.elementsAdded;
}
void ExactCover::removeElement(const std::string& id) {
    auto it = std::lower_bound(elements_.begin(), elements_.end(), id);
    if (it == elements_.end() || *it != id)
        reject("unknown element '" + id + "'");
    for (const auto& r : rows_)
        if (std::binary_search(r.elements.begin(), r.elements.end(), id))
            reject("element '" + id + "' still referenced by row '" + r.id +
                   "'");
    elements_.erase(it);
    ++stats_.elementsRemoved;
}
void ExactCover::addRow(const std::string& id,
                        std::vector<std::string> elements, bool mandatory,
                        bool blocked) {
    requireId(id, "row");
    if (hasRow(id)) reject("duplicate row '" + id + "'");
    if (rows_.size() >= kMaxRows) reject("row cap exceeded");
    if (mandatory && blocked)
        reject("row '" + id + "' cannot be both mandatory and blocked");
    if (elements.empty())
        reject("row '" + id + "' is empty; it can never be in an exact cover");
    std::sort(elements.begin(), elements.end());
    for (std::size_t i = 0; i < elements.size(); ++i) {
        if (i && elements[i] == elements[i - 1])
            reject("row '" + id + "' lists element '" + elements[i] +
                   "' twice");
        if (!hasElement(elements[i]))
            reject("row '" + id + "' references unknown element '" +
                   elements[i] + "'");
    }
    ExactCoverRow row{id, std::move(elements), mandatory, blocked};
    auto pos = std::lower_bound(
        rows_.begin(), rows_.end(), id,
        [](const ExactCoverRow& r, const std::string& s) { return r.id < s; });
    rows_.insert(pos, std::move(row));
    ++stats_.rowsAdded;
}
void ExactCover::removeRow(const std::string& id) {
    auto it = std::find_if(rows_.begin(), rows_.end(),
                           [&](const ExactCoverRow& r) { return r.id == id; });
    if (it == rows_.end()) reject("unknown row '" + id + "'");
    rows_.erase(it);
    ++stats_.rowsRemoved;
}
void ExactCover::setMandatory(const std::string& id, bool on) {
    ExactCoverRow& r = findRow(id);
    if (on && r.blocked)
        reject("row '" + id + "' is blocked; unblock before mandating");
    r.mandatory = on;
}
void ExactCover::setBlocked(const std::string& id, bool on) {
    ExactCoverRow& r = findRow(id);
    if (on && r.mandatory)
        reject("row '" + id + "' is mandatory; unmandate before blocking");
    r.blocked = on;
}
std::vector<std::string> ExactCover::elements() const { return elements_; }
std::vector<ExactCoverRow> ExactCover::rows() const { return rows_; }

ExactCoverResult ExactCover::solve(std::uint64_t maxSolutions) const {
    ++stats_.queries;
    if (maxSolutions < 1 || maxSolutions > kMaxSolutionsCap)
        reject("maxSolutions outside 1..10000");
    ExactCoverResult out;
    out.maxSolutions = maxSolutions;

    const std::size_t n = elements_.size();
    std::map<std::string, std::size_t> elemIdx;
    for (std::size_t i = 0; i < n; ++i) elemIdx[elements_[i]] = i;
    struct RowIdx {
        std::string id;
        std::vector<std::size_t> elems;
    };
    std::vector<RowIdx> avail;  // non-blocked, non-mandatory, sorted by id
    std::vector<char> covered(n, 0);
    std::vector<std::string> chosen;  // mandatory first, then search picks
    std::set<std::string> conflict;
    std::map<std::size_t, std::string> coveredBy;
    for (const auto& r : rows_) {
        if (r.blocked) continue;
        RowIdx ri{r.id, {}};
        for (const auto& e : r.elements) ri.elems.push_back(elemIdx[e]);
        if (r.mandatory) {
            for (std::size_t e : ri.elems) {
                auto [it, inserted] = coveredBy.emplace(e, r.id);
                if (!inserted) {
                    conflict.insert(it->second);
                    conflict.insert(r.id);
                }
                covered[e] = 1;
            }
            chosen.push_back(r.id);
        } else {
            avail.push_back(std::move(ri));
        }
    }
    if (!conflict.empty()) {
        out.status = CoverStatus::NoSolution;
        out.exhausted = true;
        out.mandatoryConflict.assign(conflict.begin(), conflict.end());
        return out;
    }
    // Rows touching a mandatory-covered element can never be used.
    std::vector<RowIdx> usable;
    for (auto& ri : avail) {
        bool clash = false;
        for (std::size_t e : ri.elems) clash |= covered[e] != 0;
        if (!clash) usable.push_back(std::move(ri));
    }
    std::vector<std::vector<std::size_t>> rowsFor(n);
    for (std::size_t i = 0; i < usable.size(); ++i)
        for (std::size_t e : usable[i].elems) rowsFor[e].push_back(i);

    std::size_t uncovered = 0;
    for (char c : covered) uncovered += c == 0;
    std::vector<char> rowUsed(usable.size(), 0);
    bool capped = false;

    // Iterative-deepening-free plain recursion; depth <= elements.
    struct Search {
        const ExactCover* self;
        ExactCoverResult* out;
        const std::vector<RowIdx>* usable;
        const std::vector<std::vector<std::size_t>>* rowsFor;
        std::vector<char>* covered;
        std::vector<char>* rowUsed;
        std::vector<std::string>* chosen;
        std::size_t uncovered;
        bool* capped;
        void run() {
            if (*capped) return;
            if (++out->nodesVisited > kMaxSearchNodes)
                self->reject("search node cap exceeded; refusing a "
                             "partial count");
            if (uncovered == 0) {
                if (out->solutionsFound == 0) {
                    out->firstSolution = *chosen;
                    std::sort(out->firstSolution.begin(),
                              out->firstSolution.end());
                }
                ++out->solutionsFound;
                if (out->solutionsFound >= out->maxSolutions) *capped = true;
                return;
            }
            // MRV: uncovered element with fewest currently-usable
            // rows; ties keep the earliest (sorted) element.
            std::size_t bestElem = SIZE_MAX, bestCount = SIZE_MAX;
            std::vector<std::size_t> bestRows;
            for (std::size_t e = 0; e < covered->size(); ++e) {
                if ((*covered)[e]) continue;
                std::vector<std::size_t> cand;
                for (std::size_t ri : (*rowsFor)[e]) {
                    if ((*rowUsed)[ri]) continue;
                    bool clash = false;
                    for (std::size_t x : (*usable)[ri].elems)
                        clash |= (*covered)[x] != 0;
                    if (!clash) cand.push_back(ri);
                }
                if (cand.size() < bestCount) {
                    bestCount = cand.size();
                    bestElem = e;
                    bestRows = std::move(cand);
                    if (bestCount == 0) break;
                }
            }
            (void)bestElem;
            if (bestCount == 0) return;  // dead end, proved
            for (std::size_t ri : bestRows) {
                const RowIdx& row = (*usable)[ri];
                (*rowUsed)[ri] = 1;
                for (std::size_t x : row.elems) (*covered)[x] = 1;
                uncovered -= row.elems.size();
                chosen->push_back(row.id);
                run();
                chosen->pop_back();
                uncovered += row.elems.size();
                for (std::size_t x : row.elems) (*covered)[x] = 0;
                (*rowUsed)[ri] = 0;
                if (*capped) return;
            }
        }
    };
    Search s{this, &out, &usable, &rowsFor, &covered, &rowUsed, &chosen,
             uncovered, &capped};
    s.run();
    out.countCapped = capped;
    // Capped means we stopped early; the space may still have
    // been exhausted exactly at the cap, but we do not claim it.
    out.exhausted = !capped;
    if (out.solutionsFound == 0)
        out.status = CoverStatus::NoSolution;
    else if (out.solutionsFound >= 2)
        out.status = CoverStatus::Multiple;
    else if (out.exhausted)
        out.status = CoverStatus::Unique;
    else
        out.status = CoverStatus::UnknownCapped;  // cap 1, found 1
    return out;
}

bool ExactCover::verifySolution(
    const std::vector<std::string>& selected) const {
    ++stats_.queries;
    std::set<std::string> chosen, covered;
    for (const auto& id : selected) {
        if (!chosen.insert(id).second) return false;
        if (!hasRow(id)) return false;
        const ExactCoverRow& r = findRow(id);
        if (r.blocked) return false;
        for (const auto& e : r.elements)
            if (!covered.insert(e).second) return false;  // double cover
    }
    for (const auto& r : rows_)
        if (r.mandatory && !chosen.count(r.id)) return false;
    return covered.size() == elements_.size();
}
bool ExactCover::verifyResult(const ExactCoverResult& r) const {
    if (r.maxSolutions < 1 || r.maxSolutions > kMaxSolutionsCap) return false;
    ExactCoverResult want = solve(r.maxSolutions);
    return r.status == want.status &&
           r.firstSolution == want.firstSolution &&
           r.solutionsFound == want.solutionsFound &&
           r.countCapped == want.countCapped &&
           r.exhausted == want.exhausted &&
           r.nodesVisited == want.nodesVisited &&
           r.mandatoryConflict == want.mandatoryConflict;
}
void ExactCover::clear() {
    stats_.elementsRemoved += elements_.size();
    stats_.rowsRemoved += rows_.size();
    elements_.clear();
    rows_.clear();
}
std::string ExactCover::explain() const {
    return "Exact cover by MRV backtracking: every element covered "
           "exactly once. solutionsFound is capped at maxSolutions; "
           "countCapped=true means at least that many, and status "
           "UnknownCapped (cap 1, one found) claims neither unique "
           "nor multiple. Mandatory rows are never dropped: overlap "
           "is NoSolution naming them. Blocked rows are what-if "
           "exclusions. Empty rows are refused. Search past "
           "2000000 nodes throws rather than returning a partial "
           "count. Planning names only; no physical output.";
}
core::json::Value ExactCover::toJson() const {
    namespace json = core::json;
    json::Value arr(json::Value::Array{});
    for (const auto& r : rows_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(r.id));
        o.set("elements", strArray(r.elements));
        o.set("mandatory", json::Value(r.mandatory));
        o.set("blocked", json::Value(r.blocked));
        arr.push(std::move(o));
    }
    json::Value st(json::Value::Object{});
    st.set("elementsAdded", num(stats_.elementsAdded));
    st.set("elementsRemoved", num(stats_.elementsRemoved));
    st.set("rowsAdded", num(stats_.rowsAdded));
    st.set("rowsRemoved", num(stats_.rowsRemoved));
    st.set("queries", num(stats_.queries));
    st.set("rejected", num(stats_.rejected));
    json::Value root(json::Value::Object{});
    root.set("schema", json::Value("lumen-core23-exactcover/1"));
    root.set("elements", strArray(elements_));
    root.set("rows", std::move(arr));
    root.set("stats", std::move(st));
    return root;
}
ExactCover ExactCover::fromJson(const core::json::Value& v) {
    namespace json = core::json;
    strictKeys(kMod, v, {"schema", "elements", "rows", "stats"}, "exactcover");
    if (stringField(kMod, v, "schema", "exactcover") !=
        "lumen-core23-exactcover/1")
        fail(kMod, "unknown schema");
    const auto* elems = v.find("elements");
    const auto* rows = v.find("rows");
    const auto* st = v.find("stats");
    if (!elems->isArray() || !rows->isArray())
        fail(kMod, "elements/rows not arrays");
    strictKeys(kMod, *st,
               {"elementsAdded", "elementsRemoved", "rowsAdded", "rowsRemoved",
                "queries", "rejected"},
               "exactcover.stats");
    ExactCover out;
    std::string prev;
    bool first = true;
    for (const auto& e : elems->asArray()) {
        if (!e.isString()) fail(kMod, "element not a string");
        if (!first && !(prev < e.asString()))
            fail(kMod, "elements not strictly sorted");
        first = false;
        prev = e.asString();
        out.addElement(e.asString());
    }
    prev.clear();
    first = true;
    for (const auto& e : rows->asArray()) {
        strictKeys(kMod, e, {"id", "elements", "mandatory", "blocked"},
                   "exactcover.row");
        std::string id = stringField(kMod, e, "id", "row");
        if (!first && !(prev < id)) fail(kMod, "rows not strictly sorted");
        first = false;
        prev = id;
        const auto* re = e.find("elements");
        if (!re->isArray()) fail(kMod, "row elements not an array");
        std::vector<std::string> els;
        std::string rp;
        bool rf = true;
        for (const auto& x : re->asArray()) {
            if (!x.isString()) fail(kMod, "row element not a string");
            if (!rf && !(rp < x.asString()))
                fail(kMod, "row elements not strictly sorted");
            rf = false;
            rp = x.asString();
            els.push_back(x.asString());
        }
        out.addRow(id, std::move(els), boolField(kMod, e, "mandatory", "row"),
                   boolField(kMod, e, "blocked", "row"));
    }
    ExactCoverStats s;
    s.elementsAdded = countField(kMod, *st, "elementsAdded", "stats");
    s.elementsRemoved = countField(kMod, *st, "elementsRemoved", "stats");
    s.rowsAdded = countField(kMod, *st, "rowsAdded", "stats");
    s.rowsRemoved = countField(kMod, *st, "rowsRemoved", "stats");
    s.queries = countField(kMod, *st, "queries", "stats");
    s.rejected = countField(kMod, *st, "rejected", "stats");
    if (s.elementsAdded < s.elementsRemoved ||
        s.elementsAdded - s.elementsRemoved != out.elements_.size() ||
        s.rowsAdded < s.rowsRemoved ||
        s.rowsAdded - s.rowsRemoved != out.rows_.size())
        fail(kMod, "stats identities do not hold");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core23
