// LUMEN play10 implementation. Pure functions, demo-mode safe.
#include "lumen/play10/play10.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <numeric>
#include <sstream>
#include <unordered_map>

namespace lumen::play10 {
namespace {

bool finite(double v) { return std::isfinite(v); }
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

std::string fmt(double v, int prec = 3) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", prec, v);
    return buf;
}
std::string cueFmt(double n) {
    if (std::abs(n - std::round(n)) < 1e-9)
        return std::to_string(static_cast<long long>(std::round(n)));
    return fmt(n, 2);
}

// Incremental settled states (same semantics as
// Sequence::trackedValues, O(cues x params) instead of O(cues^2)).
std::vector<ValueMap> settledStates(const Sequence& seq) {
    std::vector<ValueMap> out;
    out.reserve(seq.cues.size());
    ValueMap current;
    for (const Cue& cue : seq.cues) {
        if (!seq.tracking) {
            out.push_back(cue.values);
            continue;
        }
        if (cue.block) current.clear();
        for (auto& [p, v] : cue.values) current[p] = v;
        out.push_back(current);
    }
    return out;
}

// Dwell per cue (play9 circuit-load model).
std::vector<double> dwells(const Sequence& seq, double manualDwell) {
    std::vector<double> d(seq.cues.size(), manualDwell);
    for (std::size_t i = 0; i + 1 < seq.cues.size(); ++i) {
        const auto& t = seq.cues[i].timing;
        if (t.trigger == pb::TriggerMode::Follow && t.followTime >= 0)
            d[i] = t.delayIn + t.fadeIn + t.followTime;
        else if (t.trigger == pb::TriggerMode::Timecode &&
                 t.timecodeSec >= 0) {
            // Until the next timecode cue, if that is later.
            for (std::size_t j = i + 1; j < seq.cues.size(); ++j) {
                const auto& nt = seq.cues[j].timing;
                if (nt.trigger == pb::TriggerMode::Timecode &&
                    nt.timecodeSec > t.timecodeSec) {
                    d[i] = nt.timecodeSec - t.timecodeSec;
                    break;
                }
            }
        }
        if (!(d[i] >= 0) || !finite(d[i])) d[i] = manualDwell;
    }
    return d;
}

double valueOf(const ValueMap& m, ParamId p) {
    auto it = m.find(p);
    return it == m.end() ? 0.0 : it->second.value;
}

// Mean |diff| over the union of params (absent = 0). If clsFilter is
// set, only params of that class on either side count.
double meanDiff(const ValueMap& a, const ValueMap& b,
                bool intensityOnly = false, int* counted = nullptr) {
    std::set<ParamId> ids;
    for (auto& [k, v] : a)
        if (!intensityOnly || v.cls == AttrClass::Intensity) ids.insert(k);
    for (auto& [k, v] : b)
        if (!intensityOnly || v.cls == AttrClass::Intensity) ids.insert(k);
    if (counted) *counted = static_cast<int>(ids.size());
    if (ids.empty()) return 0.0;
    double sum = 0;
    for (ParamId p : ids) sum += std::abs(valueOf(a, p) - valueOf(b, p));
    return sum / static_cast<double>(ids.size());
}

}  // namespace

const char* toString(CollisionPolicy p) {
    switch (p) {
        case CollisionPolicy::Error: return "error";
        case CollisionPolicy::KeepFirst: return "keep-first";
        case CollisionPolicy::KeepLast: return "keep-last";
        case CollisionPolicy::HtpIntensityElseLast: return "htp-intensity";
        case CollisionPolicy::Average: return "average";
    }
    return "?";
}
const char* toString(UnmappedPolicy p) {
    switch (p) {
        case UnmappedPolicy::Keep: return "keep";
        case UnmappedPolicy::Drop: return "drop";
        case UnmappedPolicy::Error: return "error";
    }
    return "?";
}

// ------------------------------------------------------------------ remap
RemapResult remapParams(const Sequence& seq,
                        const std::map<ParamId, ParamId>& mapping,
                        const RemapOptions& opts) {
    RemapResult r;
    r.sequence = seq;
    std::set<ParamId> storedIds, unmapped;
    bool classMismatch = false;

    for (std::size_t ci = 0; ci < seq.cues.size(); ++ci) {
        const Cue& cue = seq.cues[ci];
        // target -> list of (source, value) in source-id order.
        std::map<ParamId, std::vector<std::pair<ParamId, ParamValue>>> byTarget;
        for (auto& [src, val] : cue.values) {
            storedIds.insert(src);
            if (!finite(val.value)) {
                r.error = "non-finite stored value for param " +
                          std::to_string(src) + " in cue " +
                          cueFmt(cue.number);
                return r;
            }
            auto it = mapping.find(src);
            if (it == mapping.end()) {
                unmapped.insert(src);
                if (opts.unmapped == UnmappedPolicy::Error) {
                    r.error = "unmapped param " + std::to_string(src) +
                              " in cue " + cueFmt(cue.number);
                    return r;
                }
                if (opts.unmapped == UnmappedPolicy::Drop) {
                    ++r.dropped;
                    continue;
                }
                ++r.kept;
                byTarget[src].push_back({src, val});
            } else {
                if (it->second == src) ++r.identity; else ++r.remapped;
                byTarget[it->second].push_back({src, val});
            }
        }
        ValueMap out;
        for (auto& [target, srcs] : byTarget) {
            if (srcs.size() == 1) {
                out[target] = srcs[0].second;
                continue;
            }
            ++r.collisionCount;
            for (std::size_t k = 1; k < srcs.size(); ++k)
                if (srcs[k].second.cls != srcs[0].second.cls)
                    classMismatch = true;
            if (opts.collisions == CollisionPolicy::Error) {
                r.error = "collision on target param " +
                          std::to_string(target) + " in cue " +
                          cueFmt(cue.number) + " (" +
                          std::to_string(srcs.size()) + " sources)";
                return r;
            }
            ParamValue winner = srcs[0].second;
            switch (opts.collisions) {
                case CollisionPolicy::KeepFirst: break;
                case CollisionPolicy::KeepLast:
                    winner = srcs.back().second; break;
                case CollisionPolicy::HtpIntensityElseLast:
                    if (srcs[0].second.cls == AttrClass::Intensity) {
                        for (auto& s : srcs)
                            if (s.second.value > winner.value)
                                winner = s.second;
                    } else {
                        winner = srcs.back().second;
                    }
                    break;
                case CollisionPolicy::Average: {
                    double sum = 0;
                    for (auto& s : srcs) sum += s.second.value;
                    winner.value = sum / static_cast<double>(srcs.size());
                    break;
                }
                case CollisionPolicy::Error: break;  // handled above
            }
            out[target] = winner;
        }
        r.sequence.cues[ci].values = std::move(out);
    }

    r.unmappedParams.assign(unmapped.begin(), unmapped.end());
    for (auto& [src, dst] : mapping)
        if (!storedIds.count(src)) r.unusedMappings.push_back(src);
    if (classMismatch)
        r.warnings.push_back(
            "colliding values had different attribute classes");
    if (!r.unusedMappings.empty())
        r.warnings.push_back(std::to_string(r.unusedMappings.size()) +
                             " mapping(s) never used");
    if (opts.unmapped == UnmappedPolicy::Keep && !unmapped.empty())
        r.warnings.push_back(std::to_string(unmapped.size()) +
                             " unmapped param(s) kept as-is");

    // Settled-state proof, only when the transform is unambiguous.
    if (r.collisionCount == 0 && !classMismatch) {
        auto before = settledStates(seq);
        auto after = settledStates(r.sequence);
        r.verified = before.size() == after.size();
        for (std::size_t i = 0; r.verified && i < before.size(); ++i) {
            ValueMap expected;
            for (auto& [src, val] : before[i]) {
                auto it = mapping.find(src);
                if (it == mapping.end()) {
                    if (opts.unmapped == UnmappedPolicy::Keep)
                        expected[src] = val;
                } else {
                    expected[it->second] = val;
                }
            }
            if (expected.size() != after[i].size()) { r.verified = false; break; }
            for (auto& [p, val] : expected) {
                auto it = after[i].find(p);
                if (it == after[i].end() ||
                    std::abs(it->second.value - val.value) > 1e-9 ||
                    it->second.cls != val.cls) {
                    r.verified = false;
                    break;
                }
            }
        }
    }
    r.valid = true;
    return r;
}

std::string RemapResult::describe() const {
    if (!valid) return "remap invalid: " + error;
    std::ostringstream os;
    os << "remap: " << remapped << " remapped, " << identity
       << " identity, " << kept << " kept, " << dropped << " dropped, "
       << collisionCount << " collision(s), verified="
       << (verified ? "yes" : "no");
    return os.str();
}

// ------------------------------------------------------------ fingerprint
namespace {
struct Fnv {
    std::uint64_t h = 1469598103934665603ull;
    void add(const std::string& s) {
        for (unsigned char c : s) {
            h ^= c;
            h *= 1099511628211ull;
        }
    }
    void addInt(long long v) { add(std::to_string(v)); add(";"); }
};
long long quantize(double v, double quantum) {
    if (!(quantum > 0) || !finite(v)) return 0;
    return std::llround(v / quantum);
}
}  // namespace

SeqFingerprint fingerprintSequence(const Sequence& seq,
                                   const FingerprintOptions& opts) {
    Fnv f;
    f.add(seq.tracking ? "T" : "C");
    f.add(seq.loop ? "L" : "-");
    if (opts.includeNames) { f.add(seq.name); f.add("|"); }
    auto settled = opts.settled ? settledStates(seq)
                                : std::vector<ValueMap>{};
    std::set<ParamId> params;
    for (std::size_t i = 0; i < seq.cues.size(); ++i) {
        const Cue& cue = seq.cues[i];
        f.addInt(quantize(cue.number, 1e-6));
        f.add(cue.block ? "B" : "-");
        if (opts.includeNames) { f.add(cue.name); f.add("|"); }
        if (opts.includeTiming) {
            const auto& t = cue.timing;
            f.addInt(quantize(t.delayIn, 0.001));
            f.addInt(quantize(t.fadeIn, 0.001));
            f.addInt(quantize(t.delayOut, 0.001));
            f.addInt(quantize(t.fadeOut, 0.001));
            f.addInt(quantize(t.followTime, 0.001));
            f.addInt(quantize(t.timecodeSec, 0.001));
            f.addInt(static_cast<int>(t.trigger));
            f.addInt(static_cast<int>(t.curveIn.kind));
            f.addInt(static_cast<int>(t.curveOut.kind));
        }
        const ValueMap& values = opts.settled ? settled[i] : cue.values;
        for (auto& [p, v] : values) {
            params.insert(p);
            f.addInt(p);
            f.addInt(static_cast<int>(v.cls));
            f.addInt(quantize(clamp01(v.value), opts.valueQuantum));
        }
        f.add("/");
    }
    SeqFingerprint out;
    out.hash = f.h;
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx",
                  static_cast<unsigned long long>(f.h));
    out.hex = buf;
    out.cues = seq.cues.size();
    out.params = params.size();
    return out;
}

SeqSimilarity sequenceSimilarity(const Sequence& a, const Sequence& b) {
    SeqSimilarity s;
    if (a.cues.empty() && b.cues.empty()) {
        s.score = s.cueJaccard = s.valueScore = 1.0;
        return s;
    }
    if (a.cues.empty() || b.cues.empty()) return s;
    auto sa = settledStates(a), sb = settledStates(b);
    std::map<double, std::size_t> bIndex;
    for (std::size_t j = 0; j < b.cues.size(); ++j)
        bIndex[b.cues[j].number] = j;
    std::set<double> aNums, bNums;
    for (auto& c : a.cues) aNums.insert(c.number);
    for (auto& c : b.cues) bNums.insert(c.number);
    std::set<double> uni = aNums;
    uni.insert(bNums.begin(), bNums.end());
    double diffSum = 0;
    int diffCues = 0;
    for (std::size_t i = 0; i < a.cues.size(); ++i) {
        auto it = bIndex.find(a.cues[i].number);
        if (it == bIndex.end()) continue;
        ++s.commonCues;
        diffSum += meanDiff(sa[i], sb[it->second]);
        ++diffCues;
    }
    s.cueJaccard = uni.empty() ? 1.0
        : static_cast<double>(s.commonCues) / static_cast<double>(uni.size());
    s.meanValueDiff = diffCues ? diffSum / diffCues : 1.0;
    s.valueScore = diffCues ? 1.0 - std::clamp(s.meanValueDiff, 0.0, 1.0)
                            : 0.0;
    s.score = 0.5 * s.cueJaccard + 0.5 * s.valueScore;
    return s;
}

LibraryReport analyzeLibrary(const std::vector<Sequence>& seqs,
                             double threshold,
                             const FingerprintOptions& opts) {
    LibraryReport r;
    threshold = clamp01(threshold);
    const int n = static_cast<int>(seqs.size());
    std::vector<std::string> hexes(n);
    for (int i = 0; i < n; ++i) {
        auto fp = fingerprintSequence(seqs[i], opts);
        hexes[i] = fp.hex;
        r.entries.push_back({i, seqs[i].id, seqs[i].name, fp.hex, fp.cues});
    }
    // Union-find over pairs at/above threshold (or identical hash).
    std::vector<int> parent(n);
    std::iota(parent.begin(), parent.end(), 0);
    std::function<int(int)> find = [&](int x) {
        return parent[x] == x ? x : parent[x] = find(parent[x]);
    };
    std::map<std::pair<int, int>, double> sims;
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
            ++r.pairsCompared;
            double sim = (hexes[i] == hexes[j])
                             ? 1.0
                             : sequenceSimilarity(seqs[i], seqs[j]).score;
            sims[{i, j}] = sim;
            if (sim >= threshold) {
                ++r.pairsAboveThreshold;
                parent[find(i)] = find(j);
            }
        }
    std::map<int, std::vector<int>> byRoot;
    for (int i = 0; i < n; ++i) byRoot[find(i)].push_back(i);
    for (auto& [root, idx] : byRoot) {
        if (idx.size() < 2) continue;
        DuplicateGroup g;
        g.indices = idx;
        g.exact = true;
        g.minSimilarity = 1.0;
        for (std::size_t a = 0; a < idx.size(); ++a)
            for (std::size_t b = a + 1; b < idx.size(); ++b) {
                if (hexes[idx[a]] != hexes[idx[b]]) g.exact = false;
                g.minSimilarity =
                    std::min(g.minSimilarity, sims[{idx[a], idx[b]}]);
            }
        r.groups.push_back(std::move(g));
    }
    std::sort(r.groups.begin(), r.groups.end(),
              [](const DuplicateGroup& a, const DuplicateGroup& b) {
                  return a.indices.front() < b.indices.front();
              });
    if (!r.groups.empty())
        r.warnings.push_back(std::to_string(r.groups.size()) +
                             " duplicate group(s) in library");
    return r;
}

std::string LibraryReport::describe() const {
    std::ostringstream os;
    os << "library: " << entries.size() << " sequence(s), "
       << pairsCompared << " pair(s), " << groups.size()
       << " duplicate group(s)";
    for (auto& g : groups) {
        os << " [";
        for (std::size_t i = 0; i < g.indices.size(); ++i)
            os << (i ? "," : "") << g.indices[i];
        os << (g.exact ? " exact" : " near") << "]";
    }
    return os.str();
}

// ------------------------------------------------------------ GO schedule
GoScheduleReport analyzeGoSchedule(const std::vector<GoEvent>& events,
                                   const GoScheduleOptions& opts) {
    GoScheduleReport r;
    if (!(opts.reactionSec >= 0) || !finite(opts.reactionSec) ||
        !(opts.windowSec > 0) || !finite(opts.windowSec)) {
        r.error = "invalid schedule options";
        return r;
    }
    for (auto& e : events) {
        if (!finite(e.timeSec) || e.timeSec < 0 || !finite(e.fadeSec) ||
            e.fadeSec < 0 || !finite(e.cueNumber)) {
            r.error = "invalid GO event (time/fade/cue)";
            return r;
        }
    }
    std::vector<int> order(events.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const auto& ea = events[a];
        const auto& eb = events[b];
        if (ea.timeSec != eb.timeSec) return ea.timeSec < eb.timeSec;
        if (ea.executor != eb.executor) return ea.executor < eb.executor;
        return ea.cueNumber < eb.cueNumber;
    });
    for (int idx : order) r.sorted.push_back(events[idx]);

    for (std::size_t i = 0; i < order.size(); ++i)
        for (std::size_t j = i + 1; j < order.size(); ++j) {
            double gap = events[order[j]].timeSec - events[order[i]].timeSec;
            if (gap >= opts.reactionSec) break;
            r.collisions.push_back(
                {order[i], order[j], gap,
                 events[order[i]].executor == events[order[j]].executor});
        }

    // Peak concurrent fades: sweep [t, t+fade); snap counts at its t.
    std::vector<std::pair<double, int>> sweep;  // (time, delta)
    for (auto& e : events) {
        sweep.push_back({e.timeSec, +1});
        sweep.push_back({e.timeSec + std::max(e.fadeSec, 1e-9), -1});
    }
    std::sort(sweep.begin(), sweep.end(),
              [](auto& a, auto& b) {
                  if (a.first != b.first) return a.first < b.first;
                  return a.second < b.second;  // ends before starts
              });
    int cur = 0;
    for (auto& [t, delta] : sweep) {
        cur += delta;
        if (cur > r.peakConcurrentFades) {
            r.peakConcurrentFades = cur;
            r.peakTimeSec = t;
        }
    }

    // Busiest window (GOs in [t, t+window) anchored at each GO).
    std::size_t lo = 0;
    for (std::size_t hi = 0; hi < r.sorted.size(); ++hi) {
        while (r.sorted[hi].timeSec - r.sorted[lo].timeSec >= opts.windowSec)
            ++lo;
        int count = static_cast<int>(hi - lo + 1);
        if (count > r.peakGoInWindow) {
            r.peakGoInWindow = count;
            r.busiestWindowStartSec = r.sorted[lo].timeSec;
        }
    }

    double prev = -std::numeric_limits<double>::infinity();
    for (auto& e : r.sorted) {
        double t = std::max(e.timeSec, prev + opts.reactionSec);
        r.suggestedTimes.push_back(t);
        r.totalStaggerDelaySec += t - e.timeSec;
        prev = t;
    }
    if (!r.collisions.empty())
        r.warnings.push_back(std::to_string(r.collisions.size()) +
                             " GO collision(s) inside reaction window");
    if (r.peakConcurrentFades > opts.maxConcurrentFades)
        r.warnings.push_back("peak concurrent fades " +
                             std::to_string(r.peakConcurrentFades) +
                             " exceeds " +
                             std::to_string(opts.maxConcurrentFades));
    r.valid = true;
    return r;
}

std::string GoScheduleReport::describe() const {
    if (!valid) return "go-schedule invalid: " + error;
    std::ostringstream os;
    os << "go-schedule: " << sorted.size() << " GO(s), "
       << collisions.size() << " collision(s), peak fades "
       << peakConcurrentFades << " @ " << fmt(peakTimeSec, 2)
       << "s, busiest window " << peakGoInWindow << " GO(s), stagger +"
       << fmt(totalStaggerDelaySec, 2) << "s";
    return os.str();
}

// ------------------------------------------------------------- utilization
UtilizationReport paramUtilization(const Sequence& seq,
                                   const UtilizationOptions& opts) {
    UtilizationReport r;
    if (seq.cues.empty()) {
        r.warnings.push_back("empty sequence");
        return r;
    }
    auto settled = settledStates(seq);
    auto dwell = dwells(seq, std::max(0.0, opts.manualDwellSec));
    r.totalDwellSec = std::accumulate(dwell.begin(), dwell.end(), 0.0);

    std::map<ParamId, ParamUtil> acc;
    std::map<ParamId, double> weighted, activeDwell, satDwell;
    std::map<ParamId, int> lastSign;
    for (std::size_t i = 0; i < seq.cues.size(); ++i) {
        for (auto& [p, v] : seq.cues[i].values) acc[p].cuesStored++;
        // Every known param contributes to this cue (absent = 0), so
        // first collect the full id set lazily via settled + stored.
        for (auto& [p, v] : settled[i]) {
            auto& u = acc[p];
            u.param = p;
            u.cls = v.cls;
            ++u.cuesPresent;
            if (u.firstCue < 0) u.firstCue = seq.cues[i].number;
            u.lastCue = seq.cues[i].number;
        }
    }
    // Second pass over all ids for dwell-weighted stats and travel.
    for (auto& [p, u] : acc) {
        double prev = 0.0;
        bool havePrev = false;
        u.minValue = std::numeric_limits<double>::infinity();
        u.maxValue = -std::numeric_limits<double>::infinity();
        int aboveLit = 0;
        for (std::size_t i = 0; i < seq.cues.size(); ++i) {
            double v = valueOf(settled[i], p);
            u.minValue = std::min(u.minValue, v);
            u.maxValue = std::max(u.maxValue, v);
            weighted[p] += v * dwell[i];
            if (v > opts.litThreshold) {
                activeDwell[p] += dwell[i];
                ++aboveLit;
            }
            if (v >= opts.saturationThreshold) satDwell[p] += dwell[i];
            if (havePrev) {
                double step = v - prev;
                u.travel += std::abs(step);
                if (std::abs(step) > opts.moveEpsilon) {
                    ++u.moves;
                    int sign = step > 0 ? 1 : -1;
                    if (lastSign[p] != 0 && lastSign[p] != sign)
                        ++u.reversals;
                    lastSign[p] = sign;
                }
            }
            prev = v;
            havePrev = true;
        }
        if (r.totalDwellSec > 0) {
            u.meanValue = weighted[p] / r.totalDwellSec;
            u.activeFraction = activeDwell[p] / r.totalDwellSec;
            u.saturatedFraction = satDwell[p] / r.totalDwellSec;
        }
        u.neverLit = u.cls == AttrClass::Intensity &&
                     u.maxValue <= opts.litThreshold;
        u.alwaysOn = aboveLit == static_cast<int>(seq.cues.size());
        r.totalTravel += u.travel;
        if (u.neverLit) r.neverLit.push_back(p);
        if (u.alwaysOn) r.alwaysOn.push_back(p);
        r.params.push_back(u);
    }
    std::sort(r.params.begin(), r.params.end(),
              [](const ParamUtil& a, const ParamUtil& b) {
                  if (a.travel != b.travel) return a.travel > b.travel;
                  return a.param < b.param;
              });
    if (!r.neverLit.empty())
        r.warnings.push_back(std::to_string(r.neverLit.size()) +
                             " intensity param(s) never lit");
    return r;
}

std::string UtilizationReport::describe() const {
    std::ostringstream os;
    os << "utilization: " << params.size() << " param(s), dwell "
       << fmt(totalDwellSec, 1) << "s, total travel "
       << fmt(totalTravel, 2);
    if (!params.empty())
        os << ", most travel param " << params[0].param << " ("
           << fmt(params[0].travel, 2) << ")";
    os << ", never-lit " << neverLit.size() << ", always-on "
       << alwaysOn.size();
    return os.str();
}

// ---------------------------------------------------------------- thinning
ThinResult thinSequence(const Sequence& seq, const ThinOptions& opts) {
    ThinResult r;
    if (opts.keepEvery < 2) {
        r.error = "keepEvery must be >= 2";
        return r;
    }
    r.sequence = seq;
    r.sequence.cues.clear();
    auto settled = settledStates(seq);
    const std::size_t n = seq.cues.size();
    std::vector<bool> keep(n, false);
    for (std::size_t i = 0; i < n; ++i) {
        keep[i] = (i % static_cast<std::size_t>(opts.keepEvery) == 0) ||
                  (opts.keepLast && i + 1 == n) ||
                  (opts.keepBlock && seq.cues[i].block) ||
                  (opts.keepAutoTrigger &&
                   seq.cues[i].timing.trigger != pb::TriggerMode::Go);
    }
    std::size_t lastKept = n;  // index of previous kept cue, n = none
    for (std::size_t i = 0; i < n; ++i) {
        if (!keep[i]) {
            r.removedCues.push_back(seq.cues[i].number);
            if (lastKept != n)
                r.maxRemovedDeviation = std::max(
                    r.maxRemovedDeviation,
                    meanDiff(settled[i], settled[lastKept]));
            continue;
        }
        Cue cue = seq.cues[i];
        if (seq.tracking) {
            cue.values = settled[i];  // full settled state...
            cue.block = true;         // ...as a block cue: exact look
        }
        // Absorb follow dwell of removed cues after this one.
        if (cue.timing.trigger == pb::TriggerMode::Follow &&
            cue.timing.followTime >= 0) {
            for (std::size_t j = i + 1; j < n && !keep[j]; ++j) {
                const auto& t = seq.cues[j].timing;
                cue.timing.followTime += t.delayIn + t.fadeIn +
                                         std::max(0.0, t.followTime);
            }
        }
        r.sequence.cues.push_back(std::move(cue));
        r.keptCues.push_back(seq.cues[i].number);
        lastKept = i;
    }
    // Proof: retained settled states equal the originals.
    auto after = settledStates(r.sequence);
    r.settledPreserved = after.size() == r.keptCues.size();
    std::size_t k = 0;
    for (std::size_t i = 0; r.settledPreserved && i < n; ++i) {
        if (!keep[i]) continue;
        if (meanDiff(settled[i], after[k]) > 1e-9 ||
            settled[i].size() != after[k].size())
            r.settledPreserved = false;
        ++k;
    }
    if (r.removedCues.empty())
        r.warnings.push_back("nothing thinned (all cues kept)");
    r.valid = true;
    return r;
}

std::string ThinResult::describe() const {
    if (!valid) return "thin invalid: " + error;
    std::ostringstream os;
    os << "thin: kept " << keptCues.size() << ", removed "
       << removedCues.size() << ", settled preserved="
       << (settledPreserved ? "yes" : "no") << ", max removed deviation "
       << fmt(maxRemovedDeviation);
    return os.str();
}

// ----------------------------------------------------------- fade synthesis
FadeSynthResult synthesizeFade(const ValueMap& from, const ValueMap& to,
                               const FadeSynthOptions& opts) {
    FadeSynthResult r;
    if (!(opts.maxVelocity > 0) || !finite(opts.maxVelocity) ||
        !(opts.deadlineSec >= 0) || !finite(opts.deadlineSec) ||
        !(opts.maxFadeSec >= 0) || opts.minFadeSec < 0 ||
        opts.minFadeSec > opts.maxFadeSec || !(opts.gridSec > 0)) {
        r.error = "invalid fade synthesis options";
        return r;
    }
    for (auto& [cls, cap] : opts.classVelocity)
        if (!(cap > 0) || !finite(cap)) {
            r.error = "invalid per-class velocity cap";
            return r;
        }
    // Per-class largest delta over the union.
    std::map<AttrClass, ClassFadePlan> byClass;
    std::set<ParamId> ids;
    for (auto& [p, v] : from) ids.insert(p);
    for (auto& [p, v] : to) ids.insert(p);
    double fromIntensity = 0, toIntensity = 0;
    for (ParamId p : ids) {
        auto fi = from.find(p), ti = to.find(p);
        AttrClass cls = ti != to.end() ? ti->second.cls : fi->second.cls;
        double a = valueOf(from, p), b = valueOf(to, p);
        if (!finite(a) || !finite(b)) {
            r.error = "non-finite value in from/to look";
            return r;
        }
        if (cls == AttrClass::Intensity) {
            fromIntensity += a;
            toIntensity += b;
        }
        double delta = std::abs(b - a);
        if (delta <= opts.changeEpsilon) continue;
        auto& plan = byClass[cls];
        plan.cls = cls;
        plan.maxDelta = std::max(plan.maxDelta, delta);
        ++plan.params;
    }
    r.feasible = true;
    auto capFor = [&](AttrClass cls) {
        auto it = opts.classVelocity.find(cls);
        return it == opts.classVelocity.end() ? opts.maxVelocity
                                              : it->second;
    };
    for (auto& [cls, plan] : byClass) {
        double required = plan.maxDelta / capFor(cls);
        double fade = std::ceil(required / opts.gridSec - 1e-9) *
                      opts.gridSec;
        fade = std::max(fade, opts.minFadeSec);
        if (fade > opts.maxFadeSec + 1e-9) {
            r.feasible = false;
            r.warnings.push_back(
                std::string("velocity cap for ") + pb::toString(cls) +
                " needs " + fmt(fade, 2) + "s fade, above max " +
                fmt(opts.maxFadeSec, 2) + "s");
            fade = opts.maxFadeSec;
        }
        plan.fadeSec = fade;
        plan.peakVelocity = fade > 0
            ? plan.maxDelta / fade
            : std::numeric_limits<double>::infinity();
    }
    // MIB-style stagger: dimming + non-intensity move -> delay the
    // non-intensity classes until intensity has faded, if it fits.
    auto settleOf = [&] {
        double s = 0;
        for (auto& [cls, plan] : byClass)
            s = std::max(s, plan.delaySec + plan.fadeSec);
        return s;
    };
    bool dimming = toIntensity < fromIntensity - opts.changeEpsilon;
    auto intIt = byClass.find(AttrClass::Intensity);
    if (opts.staggerNonIntensity && dimming && intIt != byClass.end() &&
        byClass.size() > 1) {
        double delay = intIt->second.fadeSec;
        bool fits = true;
        for (auto& [cls, plan] : byClass)
            if (cls != AttrClass::Intensity &&
                delay + plan.fadeSec > opts.deadlineSec + 1e-9)
                fits = false;
        if (fits) {
            for (auto& [cls, plan] : byClass)
                if (cls != AttrClass::Intensity) plan.delaySec = delay;
        } else {
            r.warnings.push_back(
                "non-intensity stagger skipped: would miss deadline");
        }
    }
    r.settleSec = settleOf();
    if (r.settleSec > opts.deadlineSec + 1e-9) {
        r.feasible = false;
        r.warnings.push_back("settle " + fmt(r.settleSec, 2) +
                             "s misses deadline " +
                             fmt(opts.deadlineSec, 2) + "s");
    }
    // Intensity first, then enum order (map order already is enum).
    if (intIt != byClass.end()) r.classes.push_back(intIt->second);
    for (auto& [cls, plan] : byClass)
        if (cls != AttrClass::Intensity) r.classes.push_back(plan);

    // CueTiming: base = slowest class, per-class entries for all.
    double slowestFade = 0, slowestDelay = 0;
    for (auto& plan : r.classes) {
        slowestFade = std::max(slowestFade, plan.fadeSec);
        slowestDelay = std::max(slowestDelay, plan.delaySec);
        pb::ClassTiming ct;
        ct.delayIn = plan.delaySec;
        ct.fadeIn = plan.fadeSec;
        r.timing.perClass[plan.cls] = ct;
    }
    r.timing.delayIn = slowestDelay;
    r.timing.fadeIn = slowestFade;

    // Sampled intensity dip under linear per-class interpolation.
    if (r.settleSec > 0) {
        double minTotal = std::numeric_limits<double>::infinity();
        for (int s = 0; s <= 100; ++s) {
            double t = r.settleSec * s / 100.0;
            double total = 0;
            for (ParamId p : ids) {
                auto fi = from.find(p), ti = to.find(p);
                AttrClass cls =
                    ti != to.end() ? ti->second.cls : fi->second.cls;
                if (cls != AttrClass::Intensity) continue;
                double a = valueOf(from, p), b = valueOf(to, p);
                auto pit = byClass.find(cls);
                double prog = 1.0;
                if (pit != byClass.end()) {
                    const auto& plan = pit->second;
                    prog = plan.fadeSec > 0
                        ? clamp01((t - plan.delaySec) / plan.fadeSec)
                        : (t >= plan.delaySec ? 1.0 : 0.0);
                }
                total += a + (b - a) * prog;
            }
            minTotal = std::min(minTotal, total);
        }
        r.intensityDip = std::max(
            0.0, std::min(fromIntensity, toIntensity) - minTotal);
    }
    r.valid = true;
    return r;
}

std::string FadeSynthResult::describe() const {
    if (!valid) return "fade-synth invalid: " + error;
    std::ostringstream os;
    os << "fade-synth: feasible=" << (feasible ? "yes" : "no")
       << ", settle " << fmt(settleSec, 2) << "s, dip "
       << fmt(intensityDip);
    for (auto& c : classes)
        os << " [" << pb::toString(c.cls) << " delay "
           << fmt(c.delaySec, 2) << " fade " << fmt(c.fadeSec, 2) << "]";
    return os.str();
}

// ---------------------------------------------------------------- recovery
RecoveryPlan planRecovery(const Sequence& seq, const ValueMap& current,
                          double failedCueNumber,
                          const RecoveryOptions& opts) {
    RecoveryPlan r;
    if (seq.cues.empty() && !opts.allowBlackout) {
        r.error = "no cues and blackout candidate disabled";
        return r;
    }
    for (auto& [p, v] : current)
        if (!finite(v.value)) {
            r.error = "non-finite value in current look";
            return r;
        }
    auto settled = settledStates(seq);
    double nextCue = std::numeric_limits<double>::infinity();
    for (auto& c : seq.cues)
        if (c.number > failedCueNumber) nextCue = std::min(nextCue, c.number);

    auto addCandidate = [&](double cueNumber, bool blackout,
                            const ValueMap& target,
                            const std::string& reason) {
        RecoveryCandidate c;
        c.cueNumber = cueNumber;
        c.blackout = blackout;
        c.jump = meanDiff(current, target);
        c.intensityJump = meanDiff(current, target, true);
        c.score = opts.jumpWeight * c.jump +
                  opts.intensityWeight * c.intensityJump;
        if (!blackout && cueNumber == failedCueNumber)
            c.score -= opts.resumeBonus;
        if (!blackout && cueNumber == nextCue) c.score -= opts.nextBonus;
        c.reason = reason;
        r.candidates.push_back(std::move(c));
    };
    for (std::size_t i = 0; i < seq.cues.size(); ++i) {
        std::string reason = "goto cue " + cueFmt(seq.cues[i].number);
        if (seq.cues[i].number == failedCueNumber)
            reason += " (resume failed cue)";
        else if (seq.cues[i].number == nextCue)
            reason += " (next cue)";
        addCandidate(seq.cues[i].number, false, settled[i], reason);
    }
    if (opts.allowBlackout) {
        ValueMap dark = current;
        for (auto& [p, v] : dark)
            if (v.cls == AttrClass::Intensity) v.value = 0.0;
        addCandidate(-1.0, true, dark, "blackout (hold position/color)");
    }
    std::sort(r.candidates.begin(), r.candidates.end(),
              [](const RecoveryCandidate& a, const RecoveryCandidate& b) {
                  if (a.score != b.score) return a.score < b.score;
                  return a.cueNumber < b.cueNumber;
              });
    if (!r.candidates.empty()) {
        r.hasRecommendation = true;
        r.recommended = r.candidates.front();
        double jump = r.recommended.jump;
        r.suggestedFadeSec =
            jump < 0.01 ? 0.0 : std::clamp(2.0 * jump, 0.5, 5.0);
        r.feasible = opts.maxJump < 0 || jump <= opts.maxJump + 1e-9;
        if (!r.feasible)
            r.warnings.push_back("best jump " + fmt(jump) +
                                 " exceeds maxJump " + fmt(opts.maxJump));
        if (r.recommended.blackout)
            r.warnings.push_back(
                "blackout is the least-jarring recovery");
    }
    r.valid = true;
    return r;
}

std::string RecoveryPlan::describe() const {
    if (!valid) return "recovery invalid: " + error;
    std::ostringstream os;
    os << "recovery: " << candidates.size() << " candidate(s)";
    if (hasRecommendation)
        os << ", recommend " << recommended.reason << " jump "
           << fmt(recommended.jump) << ", fade "
           << fmt(suggestedFadeSec, 2) << "s, feasible="
           << (feasible ? "yes" : "no");
    return os.str();
}

}  // namespace lumen::play10
