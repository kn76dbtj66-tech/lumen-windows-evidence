#include "lumen/core23/sequence_alignment.hpp"

#include <algorithm>
#include <limits>

#include "json_util.hpp"

namespace lumen::core23 {
namespace {
using namespace detail;
constexpr const char* kMod = "sequencealignment";
constexpr std::int64_t kNegInf = -(std::int64_t{1} << 50);
bool scoringEq(const AlignmentScoring& a, const AlignmentScoring& b) {
    return a.match == b.match && a.mismatch == b.mismatch &&
           a.gapOpen == b.gapOpen && a.gapExtend == b.gapExtend;
}
}  // namespace

[[noreturn]] void SequenceAlignment::reject(const std::string& m) const {
    ++stats_.rejected;
    fail(kMod, m);
}
void SequenceAlignment::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen)
        reject("sequence id empty or over 128 bytes");
}
void SequenceAlignment::requireTokens(
    const std::vector<std::string>& tokens) const {
    if (tokens.size() > kMaxTokens) reject("sequence over 512 tokens");
    for (const auto& t : tokens)
        if (t.empty() || t.size() > kMaxTokenLen)
            reject("token empty or over 128 bytes");
}
void SequenceAlignment::setScoring(AlignmentScoring s) {
    auto mag = [](std::int64_t x) { return x < 0 ? -x : x; };
    if (mag(s.match) > kMaxScoreMagnitude ||
        mag(s.mismatch) > kMaxScoreMagnitude ||
        mag(s.gapOpen) > kMaxScoreMagnitude ||
        mag(s.gapExtend) > kMaxScoreMagnitude)
        reject("scoring magnitude over 1000000");
    if (s.match <= 0) reject("match score must be positive");
    if (s.mismatch >= s.match) reject("mismatch must score below match");
    if (s.gapExtend > 0) reject("gapExtend must not be positive");
    if (s.gapOpen > s.gapExtend)
        reject("gapOpen must not exceed gapExtend (opening a gap "
               "cannot be cheaper than extending it)");
    scoring_ = s;
}
bool SequenceAlignment::hasSequence(const std::string& id) const {
    return std::any_of(sequences_.begin(), sequences_.end(),
                       [&](const Entry& e) { return e.id == id; });
}
const SequenceAlignment::Entry& SequenceAlignment::find(
    const std::string& id) const {
    for (const auto& e : sequences_)
        if (e.id == id) return e;
    reject("unknown sequence '" + id + "'");
}
void SequenceAlignment::addSequence(const std::string& id,
                                    std::vector<std::string> tokens) {
    requireId(id);
    if (hasSequence(id)) reject("duplicate sequence '" + id + "'");
    if (sequences_.size() >= kMaxSequences) reject("sequence cap exceeded");
    requireTokens(tokens);
    Entry entry{id, std::move(tokens)};
    auto pos = std::lower_bound(
        sequences_.begin(), sequences_.end(), id,
        [](const Entry& e, const std::string& s) { return e.id < s; });
    sequences_.insert(pos, std::move(entry));
    ++stats_.sequencesAdded;
}
void SequenceAlignment::removeSequence(const std::string& id) {
    auto it = std::find_if(sequences_.begin(), sequences_.end(),
                           [&](const Entry& e) { return e.id == id; });
    if (it == sequences_.end()) reject("unknown sequence '" + id + "'");
    sequences_.erase(it);
    ++stats_.sequencesRemoved;
}
std::vector<std::string> SequenceAlignment::sequence(
    const std::string& id) const {
    return find(id).tokens;
}
std::vector<std::string> SequenceAlignment::sequenceIds() const {
    std::vector<std::string> out;
    for (const auto& e : sequences_) out.push_back(e.id);
    return out;
}

AlignmentResult SequenceAlignment::align(const std::vector<std::string>& a,
                                         const std::vector<std::string>& b,
                                         bool local) const {
    ++stats_.queries;
    requireTokens(a);
    requireTokens(b);
    const std::size_t n = a.size(), m = b.size();
    const AlignmentScoring& s = scoring_;
    // M: ends with a diagonal column (or start). E: gap in B
    // (Delete). F: gap in A (Insert).
    std::vector<std::vector<std::int64_t>> M(n + 1, std::vector<std::int64_t>(m + 1, kNegInf)),
        E = M, F = M;
    M[0][0] = 0;
    if (local) {
        for (std::size_t i = 0; i <= n; ++i) M[i][0] = 0;
        for (std::size_t j = 0; j <= m; ++j) M[0][j] = 0;
    } else {
        for (std::size_t i = 1; i <= n; ++i)
            E[i][0] = s.gapOpen + static_cast<std::int64_t>(i - 1) * s.gapExtend;
        for (std::size_t j = 1; j <= m; ++j)
            F[0][j] = s.gapOpen + static_cast<std::int64_t>(j - 1) * s.gapExtend;
    }
    auto best3 = [](std::int64_t x, std::int64_t y, std::int64_t z) {
        return std::max({x, y, z});
    };
    for (std::size_t i = 1; i <= n; ++i) {
        for (std::size_t j = 1; j <= m; ++j) {
            std::int64_t diag = (a[i - 1] == b[j - 1] ? s.match : s.mismatch) +
                                best3(M[i - 1][j - 1], E[i - 1][j - 1],
                                      F[i - 1][j - 1]);
            M[i][j] = local ? std::max<std::int64_t>(0, diag) : diag;
            E[i][j] = best3(M[i - 1][j] + s.gapOpen,
                            E[i - 1][j] + s.gapExtend,
                            F[i - 1][j] + s.gapOpen);
            F[i][j] = best3(M[i][j - 1] + s.gapOpen,
                            F[i][j - 1] + s.gapExtend,
                            E[i][j - 1] + s.gapOpen);
        }
    }
    // Global boundary rows/columns for E/F along the far edges
    // (single-sequence remainder after a diagonal start).
    if (!local) {
        for (std::size_t i = 1; i <= n; ++i)
            if (m > 0)
                E[i][m] = std::max(E[i][m],
                                   best3(M[i - 1][m] + s.gapOpen,
                                         E[i - 1][m] + s.gapExtend,
                                         F[i - 1][m] + s.gapOpen));
        for (std::size_t j = 1; j <= m; ++j)
            if (n > 0)
                F[n][j] = std::max(F[n][j],
                                   best3(M[n][j - 1] + s.gapOpen,
                                         F[n][j - 1] + s.gapExtend,
                                         E[n][j - 1] + s.gapOpen));
    }

    AlignmentResult out;
    out.local = local;
    out.scoring = s;
    std::size_t i = n, j = m;
    enum State { kM, kE, kF } state = kM;
    if (local) {
        std::int64_t best = 0;
        i = j = 0;
        for (std::size_t x = 1; x <= n; ++x)
            for (std::size_t y = 1; y <= m; ++y)
                if (M[x][y] > best) {  // earliest i, then j, on ties
                    best = M[x][y];
                    i = x;
                    j = y;
                }
        out.score = best;
        out.endA = i;
        out.endB = j;
        if (best == 0) return out;  // empty local alignment
    } else {
        out.score = best3(M[n][m], E[n][m], F[n][m]);
        state = out.score == M[n][m] ? kM : (out.score == E[n][m] ? kE : kF);
        out.endA = n;
        out.endB = m;
    }

    std::vector<std::string> ra, rb;
    std::vector<AlignOp> rops;
    while (true) {
        if (state == kM) {
            if (i == 0 && j == 0) break;
            if (local && M[i][j] == 0) break;
            // Global M on a boundary cannot occur (kNegInf).
            std::int64_t step = a[i - 1] == b[j - 1] ? s.match : s.mismatch;
            ra.push_back(a[i - 1]);
            rb.push_back(b[j - 1]);
            rops.push_back(a[i - 1] == b[j - 1] ? AlignOp::Match
                                                 : AlignOp::Substitute);
            std::int64_t pm = M[i - 1][j - 1], pe = E[i - 1][j - 1],
                         pf = F[i - 1][j - 1];
            std::int64_t pbest = best3(pm, pe, pf);
            --i;
            --j;
            if (local && M[i + 1][j + 1] == step && pbest <= 0) break;
            state = pbest == pm ? kM : (pbest == pe ? kE : kF);
        } else if (state == kE) {  // Delete: consume A
            ra.push_back(a[i - 1]);
            rb.push_back("");
            rops.push_back(AlignOp::Delete);
            std::int64_t vm = M[i - 1][j] + s.gapOpen;
            std::int64_t ve = E[i - 1][j] + s.gapExtend;
            std::int64_t vf = F[i - 1][j] + s.gapOpen;
            --i;
            // Extension preferred over re-opening on ties.
            state = (ve >= vm && ve >= vf) ? kE : (vm >= vf ? kM : kF);
            if (local && state == kM && M[i][j] == 0) break;
        } else {  // Insert: consume B
            ra.push_back("");
            rb.push_back(b[j - 1]);
            rops.push_back(AlignOp::Insert);
            std::int64_t vm = M[i][j - 1] + s.gapOpen;
            std::int64_t vf = F[i][j - 1] + s.gapExtend;
            std::int64_t ve = E[i][j - 1] + s.gapOpen;
            --j;
            state = (vf >= vm && vf >= ve) ? kF : (vm >= ve ? kM : kE);
            if (local && state == kM && M[i][j] == 0) break;
        }
    }
    std::reverse(ra.begin(), ra.end());
    std::reverse(rb.begin(), rb.end());
    std::reverse(rops.begin(), rops.end());
    out.alignedA = std::move(ra);
    out.alignedB = std::move(rb);
    out.ops = std::move(rops);
    out.beginA = i;
    out.beginB = j;
    if (!local) {
        out.beginA = 0;
        out.beginB = 0;
    }
    for (std::size_t c = 0; c < out.ops.size(); ++c) {
        switch (out.ops[c]) {
            case AlignOp::Match: ++out.matches; break;
            case AlignOp::Substitute: ++out.substitutions; break;
            case AlignOp::Delete:
            case AlignOp::Insert:
                ++out.gapResidues;
                if (c == 0 || out.ops[c - 1] != out.ops[c]) ++out.gapRuns;
                break;
        }
    }
    if (!out.ops.empty())
        out.identityPermille = static_cast<std::int64_t>(
            out.matches * 1000 / out.ops.size());
    return out;
}
AlignmentResult SequenceAlignment::alignGlobal(const std::string& idA,
                                               const std::string& idB) const {
    return align(find(idA).tokens, find(idB).tokens, false);
}
AlignmentResult SequenceAlignment::alignLocal(const std::string& idA,
                                              const std::string& idB) const {
    return align(find(idA).tokens, find(idB).tokens, true);
}
AlignmentResult SequenceAlignment::alignGlobalTokens(
    const std::vector<std::string>& a, const std::vector<std::string>& b) const {
    return align(a, b, false);
}
AlignmentResult SequenceAlignment::alignLocalTokens(
    const std::vector<std::string>& a, const std::vector<std::string>& b) const {
    return align(a, b, true);
}

bool SequenceAlignment::verifyAlignment(const std::vector<std::string>& a,
                                        const std::vector<std::string>& b,
                                        const AlignmentResult& r) const {
    ++stats_.queries;
    if (!scoringEq(r.scoring, scoring_)) return false;
    if (r.alignedA.size() != r.alignedB.size() ||
        r.alignedA.size() != r.ops.size())
        return false;
    if (r.beginA > r.endA || r.endA > a.size() || r.beginB > r.endB ||
        r.endB > b.size())
        return false;
    if (!r.local && (r.beginA != 0 || r.endA != a.size() || r.beginB != 0 ||
                     r.endB != b.size()))
        return false;
    if (r.ops.empty())
        return r.score == 0 && r.beginA == r.endA && r.beginB == r.endB &&
               r.matches == 0 && r.substitutions == 0 && r.gapRuns == 0 &&
               r.gapResidues == 0 && r.identityPermille == 0 &&
               (r.local || (a.empty() && b.empty()));
    std::vector<std::string> ua, ub;
    std::int64_t score = 0;
    std::uint64_t matches = 0, subs = 0, runs = 0, residues = 0;
    for (std::size_t c = 0; c < r.ops.size(); ++c) {
        const std::string& x = r.alignedA[c];
        const std::string& y = r.alignedB[c];
        switch (r.ops[c]) {
            case AlignOp::Match:
                if (x.empty() || x != y) return false;
                score += scoring_.match;
                ++matches;
                ua.push_back(x);
                ub.push_back(y);
                break;
            case AlignOp::Substitute:
                if (x.empty() || y.empty() || x == y) return false;
                score += scoring_.mismatch;
                ++subs;
                ua.push_back(x);
                ub.push_back(y);
                break;
            case AlignOp::Delete:
                if (x.empty() || !y.empty()) return false;
                ua.push_back(x);
                break;
            case AlignOp::Insert:
                if (!x.empty() || y.empty()) return false;
                ub.push_back(y);
                break;
        }
        if (r.ops[c] == AlignOp::Delete || r.ops[c] == AlignOp::Insert) {
            ++residues;
            if (c == 0 || r.ops[c - 1] != r.ops[c]) {
                ++runs;
                score += scoring_.gapOpen;
            } else {
                score += scoring_.gapExtend;
            }
        }
    }
    std::vector<std::string> wantA(a.begin() + static_cast<long>(r.beginA),
                                   a.begin() + static_cast<long>(r.endA));
    std::vector<std::string> wantB(b.begin() + static_cast<long>(r.beginB),
                                   b.begin() + static_cast<long>(r.endB));
    if (ua != wantA || ub != wantB) return false;
    if (r.local && score < 0) return false;
    std::int64_t ident =
        static_cast<std::int64_t>(matches * 1000 / r.ops.size());
    return score == r.score && matches == r.matches &&
           subs == r.substitutions && runs == r.gapRuns &&
           residues == r.gapResidues && ident == r.identityPermille;
}
bool SequenceAlignment::verifyResult(const std::vector<std::string>& a,
                                     const std::vector<std::string>& b,
                                     const AlignmentResult& r) const {
    AlignmentResult want = align(a, b, r.local);
    return r.score == want.score && r.alignedA == want.alignedA &&
           r.alignedB == want.alignedB && r.ops == want.ops &&
           r.beginA == want.beginA && r.endA == want.endA &&
           r.beginB == want.beginB && r.endB == want.endB &&
           r.matches == want.matches &&
           r.substitutions == want.substitutions &&
           r.gapRuns == want.gapRuns && r.gapResidues == want.gapResidues &&
           r.identityPermille == want.identityPermille &&
           scoringEq(r.scoring, want.scoring);
}
void SequenceAlignment::clear() {
    stats_.sequencesRemoved += sequences_.size();
    sequences_.clear();
}
std::string SequenceAlignment::explain() const {
    return "Exact affine-gap alignment (Gotoh DP), global and "
           "local: a gap of length L costs gapOpen+(L-1)*gapExtend. "
           "The score is the optimum for the stated scheme; the "
           "returned alignment is one witness under the stated "
           "tie-break (diagonal over gap, Delete over Insert, gap "
           "extension over re-opening, earliest best local end). "
           "Local alignment may be empty with score 0 when nothing "
           "aligns positively. Degenerate scoring (match<=0, "
           "mismatch>=match, gapOpen>gapExtend, gapExtend>0) is "
           "refused. Planning tokens only; no physical output.";
}
core::json::Value SequenceAlignment::toJson() const {
    namespace json = core::json;
    json::Value sc(json::Value::Object{});
    sc.set("match", num(scoring_.match));
    sc.set("mismatch", num(scoring_.mismatch));
    sc.set("gapOpen", num(scoring_.gapOpen));
    sc.set("gapExtend", num(scoring_.gapExtend));
    json::Value arr(json::Value::Array{});
    for (const auto& e : sequences_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(e.id));
        o.set("tokens", strArray(e.tokens));
        arr.push(std::move(o));
    }
    json::Value st(json::Value::Object{});
    st.set("sequencesAdded", num(stats_.sequencesAdded));
    st.set("sequencesRemoved", num(stats_.sequencesRemoved));
    st.set("queries", num(stats_.queries));
    st.set("rejected", num(stats_.rejected));
    json::Value root(json::Value::Object{});
    root.set("schema", json::Value("lumen-core23-sequencealignment/1"));
    root.set("scoring", std::move(sc));
    root.set("sequences", std::move(arr));
    root.set("stats", std::move(st));
    return root;
}
SequenceAlignment SequenceAlignment::fromJson(const core::json::Value& v) {
    namespace json = core::json;
    strictKeys(kMod, v, {"schema", "scoring", "sequences", "stats"},
               "sequencealignment");
    if (stringField(kMod, v, "schema", "sequencealignment") !=
        "lumen-core23-sequencealignment/1")
        fail(kMod, "unknown schema");
    const auto* sc = v.find("scoring");
    const auto* seqs = v.find("sequences");
    const auto* st = v.find("stats");
    strictKeys(kMod, *sc, {"match", "mismatch", "gapOpen", "gapExtend"},
               "sequencealignment.scoring");
    if (!seqs->isArray()) fail(kMod, "sequences not an array");
    strictKeys(kMod, *st,
               {"sequencesAdded", "sequencesRemoved", "queries", "rejected"},
               "sequencealignment.stats");
    SequenceAlignment out;
    out.setScoring({intField(kMod, *sc, "match", "scoring"),
                    intField(kMod, *sc, "mismatch", "scoring"),
                    intField(kMod, *sc, "gapOpen", "scoring"),
                    intField(kMod, *sc, "gapExtend", "scoring")});
    std::string prev;
    bool first = true;
    for (const auto& e : seqs->asArray()) {
        strictKeys(kMod, e, {"id", "tokens"}, "sequencealignment.sequence");
        std::string id = stringField(kMod, e, "id", "sequence");
        if (!first && !(prev < id)) fail(kMod, "sequences not strictly sorted");
        first = false;
        prev = id;
        const auto* toks = e.find("tokens");
        if (!toks->isArray()) fail(kMod, "tokens not an array");
        std::vector<std::string> tokens;
        for (const auto& t : toks->asArray()) {
            if (!t.isString()) fail(kMod, "token not a string");
            tokens.push_back(t.asString());
        }
        out.addSequence(id, std::move(tokens));
    }
    AlignmentStats s;
    s.sequencesAdded = countField(kMod, *st, "sequencesAdded", "stats");
    s.sequencesRemoved = countField(kMod, *st, "sequencesRemoved", "stats");
    s.queries = countField(kMod, *st, "queries", "stats");
    s.rejected = countField(kMod, *st, "rejected", "stats");
    if (s.sequencesAdded < s.sequencesRemoved ||
        s.sequencesAdded - s.sequencesRemoved != out.sequences_.size())
        fail(kMod, "stats identities do not hold");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core23
