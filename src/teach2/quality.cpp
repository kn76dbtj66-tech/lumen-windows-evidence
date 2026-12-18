#include "lumen/teach2/quality.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace lumen::teach2 {
namespace {

// Pointwise sign of an example: +1 approved-ish, -1 rejected-ish, 0 n/a.
int labelSign(const PreferenceExample& ex) {
    if (ex.labelA >= 0) return ex.labelA == 1 ? 1 : -1;
    if (ex.rating >= 0) return ex.rating >= 0.5 ? 1 : -1;
    return 0;
}

}  // namespace

QualityReport auditFeedback(const std::vector<PreferenceExample>& examples,
                            const QualityConfig& cfg) {
    QualityReport rep;
    rep.total = examples.size();
    std::vector<const PreferenceExample*> valid;
    for (const auto& ex : examples) {
        if (ex.valid())
            valid.push_back(&ex);
        else
            ++rep.invalid;
    }
    std::set<std::string> tainted;
    // Pairwise scan: duplicates and contradictions. O(n^2) is fine for
    // a Teach inbox; the report says so if it ever is not.
    for (std::size_t i = 0; i < valid.size(); ++i) {
        for (std::size_t j = i + 1; j < valid.size(); ++j) {
            const auto& a = *valid[i];
            const auto& b = *valid[j];
            const double d = sceneDistance(a.sceneA, b.sceneA);
            const int sa = labelSign(a), sb = labelSign(b);
            const bool samePairwise =
                a.isPairwise() && b.isPairwise() && a.sceneB && b.sceneB &&
                sceneDistance(*a.sceneB, *b.sceneB) <= cfg.nearDuplicateDist &&
                d <= cfg.nearDuplicateDist;
            if (d <= cfg.nearDuplicateDist && sa != 0 && sa == sb) {
                rep.duplicatePairs.emplace_back(a.id, b.id);
                tainted.insert(b.id);
            } else if (samePairwise && a.chosen == b.chosen) {
                rep.duplicatePairs.emplace_back(a.id, b.id);
                tainted.insert(b.id);
            }
            if (d <= cfg.contradictionDist && sa != 0 && sb != 0 && sa != sb) {
                rep.contradictions.push_back(
                    {a.id, b.id, d, "near-identical looks, opposite labels"});
                tainted.insert(a.id);
                tainted.insert(b.id);
            } else if (samePairwise && a.chosen != b.chosen) {
                rep.contradictions.push_back(
                    {a.id, b.id, d, "same pair, opposite choice"});
                tainted.insert(a.id);
                tainted.insert(b.id);
            }
        }
    }
    if (!valid.empty())
        rep.cleanFraction =
            1.0 - static_cast<double>(tainted.size()) /
                      static_cast<double>(valid.size());

    // Transitivity: directed graph over quantized looks, count 3-cycles.
    std::map<std::string, std::set<std::string>> beats;
    for (const auto* ex : valid) {
        if (!ex->isPairwise()) continue;
        const auto& win = ex->chosen == 0 ? ex->sceneA : *ex->sceneB;
        const auto& lose = ex->chosen == 0 ? *ex->sceneB : ex->sceneA;
        beats[sceneKey(win)].insert(sceneKey(lose));
    }
    std::set<std::array<std::string, 3>> cycles;
    for (const auto& [a, outs] : beats)
        for (const auto& b : outs)
            for (const auto& c : beats[b])
                if (c != a && beats[c].count(a)) {
                    std::array<std::string, 3> tri{a, b, c};
                    std::sort(tri.begin(), tri.end());
                    cycles.insert(tri);
                }
    rep.transitivityCycles = cycles.size();

    // Per-operator: consensus agreement on shared looks + spam guard.
    std::map<std::string, std::vector<int>> labelsByKey;
    for (const auto* ex : valid)
        if (labelSign(*ex) != 0)
            labelsByKey[sceneKey(ex->sceneA)].push_back(labelSign(*ex));
    std::map<std::string, std::map<std::string, std::size_t>> identical;
    for (const auto* ex : valid) {
        auto& op = rep.operators[ex->operatorPseudonym];
        op.pseudonym = ex->operatorPseudonym;
        ++op.examples;
        const int sign = labelSign(*ex);
        if (sign != 0) {
            const auto& labels = labelsByKey[sceneKey(ex->sceneA)];
            if (labels.size() >= 2) {
                int sum = 0;
                for (int l : labels) sum += l;
                const int consensus = sum >= 0 ? 1 : -1;
                if (sign == consensus)
                    ++op.agreements;
                else
                    ++op.disagreements;
            }
            ++identical[ex->operatorPseudonym]
                       [sceneKey(ex->sceneA) + ":" + std::to_string(sign)];
        }
    }
    for (auto& [name, op] : rep.operators) {
        const std::size_t judged = op.agreements + op.disagreements;
        op.reliability = (static_cast<double>(op.agreements) + 1.0) /
                         (static_cast<double>(judged) + 2.0);
        for (const auto& [_, count] : identical[name])
            if (count >= cfg.spamIdentical) op.spamSuspected = true;
        // Trust: neutral until enough judged examples; spam floors it.
        op.trustWeight =
            judged >= cfg.minForReliability
                ? clampd(0.1 + 0.9 * op.reliability, 0.1, 1.0)
                : 1.0;
        if (op.spamSuspected) op.trustWeight = std::min(op.trustWeight, 0.1);
    }

    if (rep.invalid)
        rep.issues.push_back(std::to_string(rep.invalid) + " invalid examples");
    if (!rep.duplicatePairs.empty())
        rep.issues.push_back(std::to_string(rep.duplicatePairs.size()) +
                             " duplicate pairs");
    if (!rep.contradictions.empty())
        rep.issues.push_back(std::to_string(rep.contradictions.size()) +
                             " contradictions");
    if (rep.transitivityCycles)
        rep.issues.push_back(std::to_string(rep.transitivityCycles) +
                             " transitivity cycles (inconsistent taste?)");
    for (const auto& [name, op] : rep.operators)
        if (op.spamSuspected)
            rep.issues.push_back("operator " + name +
                                 " suspected of identical-feedback spam");
    return rep;
}

double cohensKappa(const std::vector<int>& a, const std::vector<int>& b) {
    if (a.empty() || a.size() != b.size()) return 0.0;
    const double n = static_cast<double>(a.size());
    double agree = 0.0, aPos = 0.0, bPos = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if ((a[i] > 0) == (b[i] > 0)) agree += 1.0;
        if (a[i] > 0) aPos += 1.0;
        if (b[i] > 0) bPos += 1.0;
    }
    const double po = agree / n;
    const double pe = (aPos / n) * (bPos / n) +
                      (1.0 - aPos / n) * (1.0 - bPos / n);
    if (pe >= 1.0 - 1e-12) return 0.0;
    return clampd((po - pe) / (1.0 - pe), -1.0, 1.0);
}

std::pair<double, std::size_t> operatorKappa(
    const std::vector<PreferenceExample>& examples, const std::string& opA,
    const std::string& opB) {
    std::map<std::string, int> la, lb;
    for (const auto& ex : examples) {
        const int sign = labelSign(ex);
        if (sign == 0) continue;
        if (ex.operatorPseudonym == opA) la[sceneKey(ex.sceneA)] = sign;
        if (ex.operatorPseudonym == opB) lb[sceneKey(ex.sceneA)] = sign;
    }
    std::vector<int> a, b;
    for (const auto& [key, sign] : la) {
        const auto it = lb.find(key);
        if (it != lb.end()) {
            a.push_back(sign);
            b.push_back(it->second);
        }
    }
    return {cohensKappa(a, b), a.size()};
}

double recencyWeight(std::int64_t timestamp, std::int64_t now,
                     double halfLifeSeconds) {
    if (halfLifeSeconds <= 0) return 1.0;
    const double age = static_cast<double>(std::max<std::int64_t>(
        0, now - timestamp));
    return std::pow(0.5, age / halfLifeSeconds);
}

SanitizedSet sanitizeFeedback(const std::vector<PreferenceExample>& examples,
                              const QualityReport& report,
                              const SanitizeOptions& opt) {
    SanitizedSet out;
    std::set<std::string> drop;
    if (opt.dropDuplicates)
        for (const auto& [keep, dup] : report.duplicatePairs)
            if (!drop.count(keep)) {
                drop.insert(dup);
                out.dropReasons[dup] = "duplicate of " + keep;
            }
    std::set<std::string> contradicted;
    for (const auto& c : report.contradictions) {
        contradicted.insert(c.idA);
        contradicted.insert(c.idB);
        if (opt.dropContradictions) {
            drop.insert(c.idA);
            drop.insert(c.idB);
            out.dropReasons[c.idA] = "contradiction: " + c.reason;
            out.dropReasons[c.idB] = "contradiction: " + c.reason;
        }
    }
    for (const auto& ex : examples) {
        if (!ex.valid()) {
            drop.insert(ex.id);
            out.dropReasons[ex.id] = "invalid example";
            continue;
        }
        if (drop.count(ex.id)) continue;
        PreferenceExample kept = ex;
        if (contradicted.count(ex.id) && !opt.dropContradictions)
            kept.weight *= opt.contradictionWeight;
        if (opt.applyTrust) {
            const auto it = report.operators.find(ex.operatorPseudonym);
            if (it != report.operators.end())
                kept.weight *= it->second.trustWeight;
        }
        if (opt.recencyHalfLifeSeconds > 0)
            kept.weight *= recencyWeight(ex.timestamp, opt.now,
                                         opt.recencyHalfLifeSeconds);
        kept.weight = std::max(kept.weight, 1e-6);
        out.examples.push_back(kept);
    }
    for (const auto& id : drop) out.droppedIds.push_back(id);
    std::sort(out.droppedIds.begin(), out.droppedIds.end());
    return out;
}

std::string QualityReport::toJson() const {
    std::ostringstream o;
    o << "{\"total\":" << total << ",\"invalid\":" << invalid
      << ",\"duplicatePairs\":" << duplicatePairs.size()
      << ",\"contradictions\":" << contradictions.size()
      << ",\"transitivityCycles\":" << transitivityCycles
      << ",\"cleanFraction\":" << num(cleanFraction) << ",\"operators\":[";
    bool first = true;
    for (const auto& [name, op] : operators) {
        if (!first) o << ',';
        first = false;
        o << "{\"pseudonym\":" << jsonEscape(name)
          << ",\"examples\":" << op.examples
          << ",\"reliability\":" << num(op.reliability)
          << ",\"trustWeight\":" << num(op.trustWeight)
          << ",\"spamSuspected\":" << (op.spamSuspected ? "true" : "false")
          << "}";
    }
    o << "],\"issues\":[";
    first = true;
    for (const auto& issue : issues) {
        if (!first) o << ',';
        first = false;
        o << jsonEscape(issue);
    }
    o << "]}";
    return o.str();
}

}  // namespace lumen::teach2
