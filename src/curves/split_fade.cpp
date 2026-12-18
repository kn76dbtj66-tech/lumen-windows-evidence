#include "lumen/curves/split_fade.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::curves {
namespace {
std::string fmt(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.4g", v);
    return buf;
}
// Level of one side of a crossfade at time t (t relative to its own start).
double sideLevel(const ResolvedTiming& timing, double from, double to, double t) {
    FadeJob job;
    job.from = from; job.to = to; job.timing = timing; job.startTime = 0.0;
    return job.valueAt(t);
}
}  // namespace

FadeDirection directionOf(double from, double to, double epsilon) {
    if (to > from + epsilon) return FadeDirection::Up;
    if (to < from - epsilon) return FadeDirection::Down;
    return FadeDirection::None;
}

ResolvedTiming SplitTiming::resolve(const AttrRef& attr, double from, double to) const {
    if (splitEnabled && directionOf(from, to, epsilon) == FadeDirection::Down)
        return down.resolve(attr);
    return up.resolve(attr);
}
std::vector<std::string> SplitTiming::validate() const {
    auto errs = up.validate();
    for (auto& e : down.validate()) errs.push_back("down: " + e);
    if (!(epsilon >= 0) || !std::isfinite(epsilon))
        errs.push_back("split epsilon must be >= 0");
    return errs;
}
std::string SplitTiming::describe(const std::map<AttrRef, double>& from,
                                  const std::map<AttrRef, double>& to) const {
    std::ostringstream os;
    int ups = 0, downs = 0, still = 0;
    for (const auto& [attr, target] : to) {
        double cur = from.count(attr) ? from.at(attr) : 0.0;
        switch (directionOf(cur, target, epsilon)) {
            case FadeDirection::Up: ++ups; break;
            case FadeDirection::Down: ++downs; break;
            case FadeDirection::None: ++still; break;
        }
    }
    os << "split fade " << (splitEnabled ? "on" : "off") << ": " << ups
       << " up, " << downs << " down, " << still << " unchanged";
    for (const auto& [attr, target] : to) {
        double cur = from.count(attr) ? from.at(attr) : 0.0;
        auto dir = directionOf(cur, target, epsilon);
        os << "\n  " << attr.describe() << " " << fmt(cur) << " -> " << fmt(target)
           << " (" << (dir == FadeDirection::Up ? "up"
                       : dir == FadeDirection::Down ? "down" : "still")
           << ") " << resolve(attr, cur, target).describe();
    }
    return os.str();
}

CueTransition buildSplitTransition(const std::map<AttrRef, double>& from,
                                   const std::map<AttrRef, double>& to,
                                   const SplitTiming& split, double startTime,
                                   double fallback, bool releaseMissing) {
    CueTransition tr;
    for (const auto& [attr, target] : to) {
        FadeJob job;
        job.attr = attr;
        job.from = from.count(attr) ? from.at(attr) : fallback;
        job.to = target;
        job.timing = split.resolve(attr, job.from, target);
        job.startTime = startTime;
        tr.addJob(job);
    }
    if (releaseMissing)
        for (const auto& [attr, current] : from)
            if (!to.count(attr)) {
                FadeJob job;
                job.attr = attr; job.from = current; job.to = fallback;
                job.timing = split.resolve(attr, current, fallback);
                job.startTime = startTime;
                tr.addJob(job);
            }
    return tr;
}

CrossfadeAnalysis analyzeCrossfade(const CrossfadeSpec& spec, int samples) {
    samples = std::max(16, samples);
    CrossfadeAnalysis a;
    double start = std::min(0.0, spec.inOffset);
    double end = std::max(spec.out.total(), spec.inOffset + spec.in.total());
    a.duration = end - start;
    double refDip = std::min(spec.outLevel, spec.inLevel);
    double refBump = std::max(spec.outLevel, spec.inLevel);
    a.minCombined = refDip;
    a.maxSum = refBump;
    double dt = a.duration > 0 ? a.duration / samples : 0.0;
    for (int i = 0; i <= samples; ++i) {
        double t = start + dt * i;
        double out = std::max(0.0, sideLevel(spec.out, spec.outLevel, 0.0, t));
        double in = std::max(0.0, sideLevel(spec.in, 0.0, spec.inLevel,
                                            t - spec.inOffset));
        double combined = out + in;  // total light
        double sum = out + in;
        if (combined < a.minCombined) {
            a.minCombined = combined;
            a.dipAtSec = t - start;
        }
        if (sum > a.maxSum) {
            a.maxSum = sum;
            a.bumpAtSec = t - start;
        }
        if (i < samples) {  // interval measures
            if (combined < a.blackThreshold) a.blackGapSec += dt;
            if (sum > 1.0 + 1e-6) a.overlapSec += dt;
        }
    }
    a.dipDepth = std::max(0.0, refDip - a.minCombined);
    a.bump = std::max(0.0, a.maxSum - refBump);
    a.hasDip = a.dipDepth > 0.05;
    a.hasBump = a.bump > 0.05;
    return a;
}
std::string CrossfadeAnalysis::describe() const {
    std::ostringstream os;
    os << "crossfade " << fmt(duration) << "s: min combined " << fmt(minCombined)
       << " (dip " << fmt(dipDepth) << " at " << fmt(dipAtSec) << "s), max sum "
       << fmt(maxSum) << " (bump " << fmt(bump) << " at " << fmt(bumpAtSec)
       << "s), black gap " << fmt(blackGapSec) << "s, overlap " << fmt(overlapSec)
       << "s";
    if (hasDip) os << " [DIP WARNING]";
    if (hasBump) os << " [BUMP WARNING]";
    return os.str();
}

CrossfadeSpec suggestNoDipSplit(CrossfadeSpec spec) {
    // Equalize total times by stretching the faster side's fade (delays
    // and curves preserved). With equal totals and monotonic curves the
    // HTP combination cannot dip below the lower endpoint level by more
    // than curve-shape mismatch, which analyzeCrossfade can verify.
    double outTotal = spec.out.total();
    double inTotal = spec.inOffset + spec.in.total();
    if (outTotal < inTotal)
        spec.out.fade += inTotal - outTotal;
    else if (inTotal < outTotal)
        spec.in.fade += outTotal - inTotal;
    return spec;
}

CrossfadeSpec dipToBlack(ResolvedTiming out, ResolvedTiming in, double holdSec) {
    CrossfadeSpec spec;
    spec.inOffset = out.total() + std::max(0.0, holdSec);
    spec.out = std::move(out);
    spec.in = std::move(in);
    return spec;
}

Curve splitCurve(Curve firstHalf, Curve secondHalf, double splitAt) {
    return Curve::chain(std::move(firstHalf), std::move(secondHalf), splitAt);
}

}  // namespace lumen::curves
