#include "lumen/director6/motif.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>

namespace lumen::director6 {
namespace {
bool fin(double v) { return std::isfinite(v); }
double wrapHue(double h) {
    h = std::fmod(h, 1.0);
    return h < 0 ? h + 1 : h;
}
bool saturatedRed(double hue, double saturation) {
    return saturation > 0.7 && (hue < 0.04 || hue > 0.96);
}
} // namespace

bool MotifConfig::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (capacity < 1 || capacity > 1024) return bad("capacity_range");
    if (windowMs <= 0 || windowMs > 86400000) return bad("window_ms_range");
    if (!fin(variationStep) || variationStep < 0.02 || variationStep > 0.5)
        return bad("variation_step_range");
    if (!fin(repetitionThreshold) || repetitionThreshold <= 0 ||
        repetitionThreshold > 1)
        return bad("repetition_threshold_range");
    if (!fin(recallPull) || recallPull < 0 || recallPull > 1)
        return bad("recall_pull_range");
    if (!fin(recallMinDistance) || recallMinDistance < 0 ||
        recallMinDistance > 0.5)
        return bad("recall_min_distance_range");
    return true;
}

MotifEntry motifEntryOf(const d2::Intent& intent, d3::Situation19 kind,
                        std::int64_t nowMs) {
    MotifEntry e;
    e.kind = kind;
    e.hue = intent.paletteHues.empty() ? 0 : wrapHue(intent.paletteHues[0]);
    e.intensity = d2::clamp01(intent.intensity);
    e.movement = intent.movement;
    e.atMs = nowMs;
    return e;
}

std::string motifSignature(const MotifEntry& e) {
    int hueBucket = static_cast<int>(wrapHue(e.hue) * 12) % 12;
    int intBucket = std::min(3, static_cast<int>(d2::clamp01(e.intensity) * 4));
    std::ostringstream os;
    os << d3::toString(e.kind) << "|h" << hueBucket << "|i" << intBucket
       << "|" << d2::toString(e.movement);
    return os.str();
}

double motifSimilarity(const MotifEntry& a, const MotifEntry& b) {
    double kindTerm = a.kind == b.kind ? 0.4 : 0.0;
    double hueTerm = 0.4 * (1 - d2::hueDistance(a.hue, b.hue) / 0.5);
    double intTerm = 0.2 * (1 - std::abs(d2::clamp01(a.intensity) -
                                         d2::clamp01(b.intensity)));
    return d2::clamp01(kindTerm + hueTerm + intTerm);
}

void MotifMemory::record(const d2::Intent& intent, d3::Situation19 kind,
                         std::int64_t nowMs) {
    entries_.push_back(motifEntryOf(intent, kind, nowMs));
    ++total_;
    while (entries_.size() > cfg_.capacity) {
        entries_.pop_front();
        ++evictions_;
    }
}

double MotifMemory::repetitionScore(const d2::Intent& intent,
                                    d3::Situation19 kind,
                                    std::int64_t nowMs) const {
    MotifEntry probe = motifEntryOf(intent, kind, nowMs);
    double best = 0;
    int nearCopies = 0;
    for (const auto& e : entries_) {
        std::int64_t age = nowMs - e.atMs;
        if (age < 0 || age > cfg_.windowMs) continue;
        double sim = motifSimilarity(probe, e);
        best = std::max(best, sim);
        if (sim > 0.8) ++nearCopies;
    }
    if (nearCopies == 0) return best * 0.34;  // one echo is not a photocopy
    return d2::clamp01(best * std::min(1.0, nearCopies / 3.0));
}

int MotifMemory::occurrences(d3::Situation19 kind) const {
    int n = 0;
    for (const auto& e : entries_) if (e.kind == kind) ++n;
    return n;
}

std::optional<double> MotifMemory::motifHue(d3::Situation19 kind) const {
    for (auto it = entries_.rbegin(); it != entries_.rend(); ++it)
        if (it->kind == kind) return it->hue;
    return std::nullopt;
}

std::string MotifMemory::summary() const {
    std::map<std::string, int> counts;
    for (const auto& e : entries_) counts[d3::toString(e.kind)]++;
    std::ostringstream os;
    os << "motifs=" << entries_.size() << " recorded=" << total_
       << " evictions=" << evictions_ << " kinds:";
    for (auto& [k, v] : counts) os << " " << k << "=" << v;
    os << "\n";
    return os.str();
}

void MotifMemory::clear() {
    entries_.clear();
    total_ = 0;
    evictions_ = 0;
}

GuardedMotif applyMotif(const d2::Intent& granted, d3::Situation19 kind,
                        const MotifMemory& memory, std::int64_t nowMs,
                        const MotifConfig& cfgIn) {
    const MotifConfig cfg = cfgIn.valid() ? cfgIn : MotifConfig{};
    GuardedMotif out;
    out.intent = granted;
    out.repetition = memory.repetitionScore(granted, kind, nowMs);
    if (kind == d3::Situation19::Emergency || d3::isCalm19(kind) ||
        granted.intensity <= 0 || granted.paletteHues.empty()) {
        out.codes.push_back("motif:passthrough");
        return out;
    }
    if (granted.strobeHz > 0) {  // palette never moves under a strobe
        out.codes.push_back("motif:held_while_strobing");
        return out;
    }
    const double hue = wrapHue(granted.paletteHues[0]);
    // Theme recall: an established situation identity the look drifted from.
    if (memory.occurrences(kind) >= 2) {
        if (auto motif = memory.motifHue(kind)) {
            double dist = d2::hueDistance(hue, *motif);
            if (dist > cfg.recallMinDistance && cfg.recallPull > 0) {
                double delta = d2::hueLerp(hue, *motif, cfg.recallPull);
                double shift = delta - hue;
                if (shift > 0.5) shift -= 1;
                if (shift < -0.5) shift += 1;
                double landed = wrapHue(hue + shift);
                if (saturatedRed(landed, granted.saturation)) {
                    out.codes.push_back("motif:recall_skipped_red");
                } else {
                    for (double& h : out.intent.paletteHues)
                        h = wrapHue(h + shift);
                    out.recalled = true;
                    out.codes.push_back("motif:theme_recall");
                    out.intent.normalize();
                    return out;
                }
            }
        }
    }
    // Variation: the same look has played too often inside the window.
    if (out.repetition >= cfg.repetitionThreshold) {
        double dir = (memory.totalRecorded() % 2 == 0) ? 1 : -1;
        double shift = dir * cfg.variationStep;
        double landed = wrapHue(hue + shift);
        if (saturatedRed(landed, granted.saturation)) {
            shift += dir * 0.08;  // rotate past the red zone
            landed = wrapHue(hue + shift);
            out.codes.push_back("motif:variation_past_red");
        }
        if (saturatedRed(landed, granted.saturation)) {
            out.codes.push_back("motif:variation_skipped_red");
            return out;
        }
        for (double& h : out.intent.paletteHues) h = wrapHue(h + shift);
        out.intent.saturation *= 0.92;
        out.varied = true;
        out.codes.push_back("motif:variation");
        out.intent.normalize();
        return out;
    }
    out.codes.push_back("motif:none");
    return out;
}

} // namespace lumen::director6
