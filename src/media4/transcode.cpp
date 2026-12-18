// LUMEN media4 — transcode planning implementation. Demo/virtual only.
#include "lumen/media4/transcode.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include <sstream>

namespace lumen::media4 {
namespace {
std::string fmt(double v, int prec = 2) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", prec, v);
    return buf;
}
int evenUp(int v) { return v % 2 == 0 ? v : v + 1; }
int evenDown(int v) { return v % 2 == 0 ? v : v - 1; }
} // namespace

std::string toString(CodecFamily f) {
    switch (f) {
    case CodecFamily::IntraFrame: return "intra-frame";
    case CodecFamily::InterFrame: return "inter-frame";
    case CodecFamily::Lossless: return "lossless";
    case CodecFamily::StillImage: return "still-image";
    }
    return "inter-frame";
}

const std::vector<CodecProfile>& builtinProfiles() {
    static const std::vector<CodecProfile> profiles = {
        // id, name, family, bpp, alpha, hdr, maxW, maxH, maxFps, depth,
        // decodeCost, gpu, seek
        {"hap", "HAP", CodecFamily::IntraFrame, 0.35, true, false,
         7680, 4320, 60, 8, 0.35, true, true},
        {"hapq", "HAP Q", CodecFamily::IntraFrame, 0.7, false, false,
         7680, 4320, 60, 8, 0.4, true, true},
        {"prores422", "ProRes 422", CodecFamily::IntraFrame, 0.9, false, true,
         7680, 4320, 120, 10, 0.8, true, true},
        {"prores4444", "ProRes 4444", CodecFamily::IntraFrame, 1.4, true, true,
         7680, 4320, 120, 12, 1.0, true, true},
        {"dnxhr", "DNxHR HQ", CodecFamily::IntraFrame, 0.85, false, true,
         7680, 4320, 120, 10, 0.85, false, true},
        {"h264", "H.264", CodecFamily::InterFrame, 0.08, false, false,
         4096, 2160, 60, 8, 0.5, true, false},
        {"h265", "H.265 / HEVC", CodecFamily::InterFrame, 0.05, false, true,
         7680, 4320, 120, 10, 0.9, true, false},
        {"av1", "AV1", CodecFamily::InterFrame, 0.04, false, true,
         7680, 4320, 120, 10, 1.6, true, false},
        {"vp9", "VP9", CodecFamily::InterFrame, 0.06, true, true,
         7680, 4320, 60, 10, 1.2, true, false},
        {"mjpeg", "Motion JPEG", CodecFamily::IntraFrame, 0.5, false, false,
         4096, 2160, 60, 8, 0.6, false, true},
        {"notchlc", "NotchLC", CodecFamily::IntraFrame, 0.45, true, true,
         7680, 4320, 60, 10, 0.45, true, true},
        {"pngseq", "PNG sequence", CodecFamily::StillImage, 6.0, true, false,
         16384, 16384, 60, 16, 2.5, false, true},
        {"tiffseq", "TIFF sequence", CodecFamily::Lossless, 18.0, true, true,
         16384, 16384, 60, 16, 2.0, false, true},
        {"exrseq", "EXR sequence", CodecFamily::Lossless, 24.0, true, true,
         16384, 16384, 60, 16, 3.0, false, true},
    };
    return profiles;
}
const CodecProfile* findProfile(const std::string& id) {
    for (const auto& p : builtinProfiles())
        if (p.id == id) return &p;
    return nullptr;
}

MediaSpec specOf(const media2::MediaAsset& a) {
    MediaSpec s;
    s.width = a.width;
    s.height = a.height;
    s.fps = a.fps > 0 ? a.fps : 25;
    s.durationSec = a.effectiveDuration();
    s.hasAlpha = a.kind == media2::MediaKind::Image;
    return s;
}

SizeEstimate estimateSize(const MediaSpec& spec, const CodecProfile& profile,
                          double quality) {
    SizeEstimate e;
    double q = std::clamp(quality, 0.1, 4.0);
    double pixels = double(std::max(spec.width, 0)) * std::max(spec.height, 0);
    double fps = spec.durationSec > 0 ? std::max(spec.fps, 1.0) : 1.0;
    double bitsPerSec = pixels * fps * profile.bitsPerPixel * q;
    if (spec.hasAlpha && profile.supportsAlpha) bitsPerSec *= 1.25;
    if (spec.bitDepth > 8) bitsPerSec *= spec.bitDepth / 8.0;
    e.bitrateMbps = bitsPerSec / 1e6;
    double dur = spec.durationSec > 0 ? spec.durationSec : 1.0 / fps;
    e.bytes = static_cast<std::int64_t>(bitsPerSec / 8 * dur);
    e.bytesPerMinute = bitsPerSec / 8 * 60;
    return e;
}
double playbackLoad(const MediaSpec& spec, const CodecProfile& profile) {
    double megapixels = double(std::max(spec.width, 0)) *
                        std::max(spec.height, 0) / 1e6;
    double fps = spec.durationSec > 0 ? std::max(spec.fps, 1.0) : 1.0;
    // Reference: 1080p25 intra (cost 0.8) ~= 0.69; 4K60 inter heavy > 4.
    return profile.decodeCost * megapixels * fps / 60.0;
}
std::size_t maxSimultaneousStreams(const MediaSpec& spec,
                                   const CodecProfile& profile, double budget) {
    double load = playbackLoad(spec, profile);
    if (load <= 1e-9) return 0;
    return static_cast<std::size_t>(std::floor(budget / load));
}

std::vector<CompatIssue> checkCompatibility(const MediaSpec& spec,
                                            const CodecProfile& profile,
                                            const RecommendConstraints& c) {
    std::vector<CompatIssue> out;
    if ((spec.hasAlpha || c.needAlpha) && !profile.supportsAlpha)
        out.push_back({"alpha", profile.name + " has no alpha channel", true});
    if ((spec.isHdr || c.needHdr) && !profile.supportsHdr)
        out.push_back({"hdr", profile.name + " cannot carry HDR metadata", true});
    if (spec.width > profile.maxWidth || spec.height > profile.maxHeight)
        out.push_back({"resolution",
                       "exceeds " + profile.name + " max " +
                           std::to_string(profile.maxWidth) + "x" +
                           std::to_string(profile.maxHeight),
                       true});
    if (spec.fps > profile.maxFps)
        out.push_back({"fps", "frame rate exceeds profile maximum", true});
    if (spec.bitDepth > profile.bitDepth)
        out.push_back({"bitdepth", "source bit depth will be reduced", false});
    if (c.needSeek && !profile.seekFriendly)
        out.push_back({"seek", profile.name +
                                   " is inter-frame: scrubbing will stutter",
                       false});
    auto est = estimateSize(spec, profile, c.quality);
    if (c.maxBitrateMbps > 0 && est.bitrateMbps > c.maxBitrateMbps)
        out.push_back({"bitrate",
                       "estimated " + fmt(est.bitrateMbps) +
                           " Mbit/s exceeds limit " + fmt(c.maxBitrateMbps),
                       true});
    double load = playbackLoad(spec, profile);
    if (c.maxLoad > 0 && load > c.maxLoad)
        out.push_back({"load", "decode load " + fmt(load) +
                                   " exceeds budget " + fmt(c.maxLoad),
                       true});
    return out;
}

std::vector<ProfileChoice> recommendProfiles(const MediaSpec& spec,
                                             const RecommendConstraints& c) {
    std::vector<ProfileChoice> out;
    for (const auto& p : builtinProfiles()) {
        auto issues = checkCompatibility(spec, p, c);
        bool blocking = false;
        for (const auto& i : issues) if (i.blocking) blocking = true;
        if (blocking) continue;
        ProfileChoice choice;
        choice.profileId = p.id;
        choice.estimate = estimateSize(spec, p, c.quality);
        choice.load = playbackLoad(spec, p);
        // Score: prefer low load, low bitrate, seek/gpu friendliness.
        double score = 100.0;
        score -= std::min(choice.load, 10.0) * 6;
        score -= std::min(choice.estimate.bitrateMbps / 50.0, 30.0);
        if (p.seekFriendly) score += 12;
        if (p.gpuFriendly) score += 8;
        if (p.family == CodecFamily::Lossless) score -= 15;
        if (p.family == CodecFamily::StillImage && spec.durationSec > 0)
            score -= 25;
        choice.score = score;
        std::ostringstream os;
        os << p.name << ": " << fmt(choice.estimate.bitrateMbps)
           << " Mbit/s, load " << fmt(choice.load)
           << (p.seekFriendly ? ", frame-accurate seek" : ", GOP seek")
           << (p.gpuFriendly ? ", GPU decode" : ", CPU decode")
           << (p.supportsAlpha ? ", alpha" : "");
        choice.rationale = os.str();
        out.push_back(std::move(choice));
    }
    std::sort(out.begin(), out.end(), [](const ProfileChoice& a,
                                         const ProfileChoice& b) {
        return a.score > b.score;
    });
    return out;
}

// ---- conform ----------------------------------------------------------------
std::string toString(ConformMode m) {
    switch (m) {
    case ConformMode::Stretch: return "stretch";
    case ConformMode::FitPad: return "fit-pad";
    case ConformMode::FillCrop: return "fill-crop";
    case ConformMode::IntegerScale: return "integer-scale";
    }
    return "fit-pad";
}
ConformPlan planConform(const MediaSpec& src, int targetW, int targetH,
                        ConformMode mode, bool evenDimensions) {
    ConformPlan plan;
    plan.mode = mode;
    plan.outWidth = std::max(targetW, 2);
    plan.outHeight = std::max(targetH, 2);
    if (evenDimensions) {
        plan.outWidth = evenUp(plan.outWidth);
        plan.outHeight = evenUp(plan.outHeight);
    }
    int sw = std::max(src.width, 1), sh = std::max(src.height, 1);
    double sx = double(plan.outWidth) / sw;
    double sy = double(plan.outHeight) / sh;
    switch (mode) {
    case ConformMode::Stretch:
        plan.scale = sx;
        plan.contentWidth = plan.outWidth;
        plan.contentHeight = plan.outHeight;
        break;
    case ConformMode::FitPad:
        plan.scale = std::min(sx, sy);
        plan.contentWidth = int(std::lround(sw * plan.scale));
        plan.contentHeight = int(std::lround(sh * plan.scale));
        break;
    case ConformMode::FillCrop:
        plan.scale = std::max(sx, sy);
        plan.contentWidth = int(std::lround(sw * plan.scale));
        plan.contentHeight = int(std::lround(sh * plan.scale));
        break;
    case ConformMode::IntegerScale: {
        double fit = std::min(sx, sy);
        double integer = fit >= 1 ? std::floor(fit)
                                  : 1.0 / std::ceil(1.0 / std::max(fit, 1e-6));
        plan.scale = std::max(integer, 1e-6);
        plan.contentWidth = int(std::lround(sw * plan.scale));
        plan.contentHeight = int(std::lround(sh * plan.scale));
        break;
    }
    }
    if (evenDimensions && mode != ConformMode::Stretch) {
        plan.contentWidth = std::max(2, evenDown(plan.contentWidth));
        plan.contentHeight = std::max(2, evenDown(plan.contentHeight));
    }
    plan.padX = std::max(0, (plan.outWidth - plan.contentWidth) / 2);
    plan.padY = std::max(0, (plan.outHeight - plan.contentHeight) / 2);
    plan.needsPad = plan.contentWidth < plan.outWidth ||
                    plan.contentHeight < plan.outHeight;
    plan.needsCrop = plan.contentWidth > plan.outWidth ||
                     plan.contentHeight > plan.outHeight;
    if (plan.needsCrop) {
        double visible = double(std::min(plan.contentWidth, plan.outWidth)) *
                         std::min(plan.contentHeight, plan.outHeight);
        double total = double(plan.contentWidth) * plan.contentHeight;
        plan.cropShare = total > 0 ? 1 - visible / total : 0;
    }
    std::ostringstream os;
    os << toString(mode) << " " << sw << "x" << sh << " -> " << plan.outWidth
       << "x" << plan.outHeight << " (content " << plan.contentWidth << "x"
       << plan.contentHeight << ", scale " << fmt(plan.scale, 3);
    if (plan.needsPad) os << ", pad " << plan.padX << "," << plan.padY;
    if (plan.needsCrop) os << ", crop " << fmt(plan.cropShare * 100, 1) << "%";
    os << ")";
    plan.summary = os.str();
    return plan;
}

FpsPlan planFpsConversion(double srcFps, double dstFps) {
    FpsPlan plan;
    plan.srcFps = srcFps;
    plan.dstFps = dstFps;
    if (srcFps <= 0 || dstFps <= 0) {
        plan.summary = "invalid frame rate";
        return plan;
    }
    double ratio = dstFps / srcFps;
    plan.exact = std::abs(ratio - std::round(ratio)) < 1e-6 ||
                 std::abs(1 / ratio - std::round(1 / ratio)) < 1e-6;
    // Pattern over a cycle of lcm-ish length (capped), nearest source frame.
    int cycle = 0;
    for (int n = 1; n <= 240; ++n) {
        double srcFrames = n * srcFps / dstFps;
        if (std::abs(srcFrames - std::round(srcFrames)) < 0.01) {
            cycle = n;
            break;
        }
    }
    if (cycle == 0) cycle = 60;
    int dups = 0;
    std::set<int> used;
    for (int i = 0; i < cycle; ++i) {
        int srcIdx = int(std::floor(i * srcFps / dstFps));
        plan.pattern.push_back(srcIdx);
        if (i > 0 && srcIdx == plan.pattern[static_cast<std::size_t>(i - 1)])
            ++dups;
        used.insert(srcIdx);
    }
    plan.duplicatedShare = cycle > 0 ? double(dups) / cycle : 0;
    int srcTotal = int(std::ceil(cycle * srcFps / dstFps));
    plan.droppedShare =
        srcTotal > 0 ? 1 - double(used.size()) / srcTotal : 0;
    std::ostringstream os;
    os << fmt(srcFps, 3) << " -> " << fmt(dstFps, 3) << " fps: "
       << (plan.exact ? "exact ratio" : "resampled")
       << ", pattern " << cycle << " frames, duplicated "
       << fmt(plan.duplicatedShare * 100, 1) << "%, dropped "
       << fmt(plan.droppedShare * 100, 1) << "%";
    plan.summary = os.str();
    return plan;
}

// ---- HDR & bandwidth --------------------------------------------------------
std::vector<std::string> validateHdr(const HdrMetadata& h) {
    std::vector<std::string> out;
    if (h.transfer != "pq" && h.transfer != "hlg" && h.transfer != "gamma")
        out.push_back("unknown transfer function '" + h.transfer + "'");
    if (h.primaries != "rec2020" && h.primaries != "rec709" &&
        h.primaries != "p3")
        out.push_back("unknown primaries '" + h.primaries + "'");
    if (h.transfer == "pq" && h.primaries == "rec709")
        out.push_back("PQ with rec709 primaries is unusual (expect rec2020/p3)");
    if (h.masteringMaxNits <= 0 || h.masteringMaxNits > 10000)
        out.push_back("mastering max nits out of range 0..10000");
    if (h.masteringMinNits < 0 || h.masteringMinNits >= h.masteringMaxNits)
        out.push_back("mastering min nits must be below max");
    if (h.maxCll > 0 && h.maxCll > h.masteringMaxNits)
        out.push_back("MaxCLL exceeds mastering display peak");
    if (h.maxFall > 0 && h.maxCll > 0 && h.maxFall > h.maxCll)
        out.push_back("MaxFALL exceeds MaxCLL");
    if (h.transfer == "hlg" && h.maxCll > 0)
        out.push_back("HLG is scene-referred: MaxCLL metadata not expected");
    return out;
}
double bitsPerPixelRaw(ChromaSubsampling s, int bitDepth) {
    double samples = 0;
    switch (s) {
    case ChromaSubsampling::S444: samples = 3; break;
    case ChromaSubsampling::S422: samples = 2; break;
    case ChromaSubsampling::S420: samples = 1.5; break;
    case ChromaSubsampling::Mono: samples = 1; break;
    }
    return samples * std::max(bitDepth, 1);
}
double rawSignalGbps(int w, int h, double fps, ChromaSubsampling s,
                     int bitDepth) {
    return double(std::max(w, 0)) * std::max(h, 0) * std::max(fps, 0.0) *
           bitsPerPixelRaw(s, bitDepth) / 1e9;
}
const std::vector<LinkTier>& linkTiers() {
    static const std::vector<LinkTier> tiers = {
        {"1G link", 1.0},   {"2.5G link", 2.5}, {"5G link", 5.0},
        {"10G link", 10.0}, {"18G link", 18.0}, {"25G link", 25.0},
        {"40G link", 40.0}, {"48G link", 48.0}, {"80G link", 80.0},
    };
    return tiers;
}
std::optional<LinkTier> smallestLinkFor(double activeGbps) {
    double needed = activeGbps * 1.2; // blanking/protocol overhead
    for (const auto& t : linkTiers())
        if (t.gbps >= needed) return t;
    return std::nullopt;
}

// ---- job queue --------------------------------------------------------------
std::string toString(JobState s) {
    switch (s) {
    case JobState::Queued: return "queued";
    case JobState::Running: return "running";
    case JobState::Done: return "done";
    case JobState::Failed: return "failed";
    case JobState::Cancelled: return "cancelled";
    case JobState::Blocked: return "blocked";
    }
    return "queued";
}
MediaSpec TranscodeJob::dstSpec() const {
    MediaSpec d = src;
    if (dstWidth > 0) d.width = dstWidth;
    if (dstHeight > 0) d.height = dstHeight;
    if (dstFps > 0) d.fps = dstFps;
    return d;
}
double TranscodeJob::simulatedSeconds(double speedFactor) const {
    const CodecProfile* p = findProfile(profileId);
    double familyFactor = 1.0;
    if (p) {
        switch (p->family) {
        case CodecFamily::IntraFrame: familyFactor = 0.5; break;
        case CodecFamily::InterFrame: familyFactor = 1.5; break;
        case CodecFamily::Lossless: familyFactor = 0.8; break;
        case CodecFamily::StillImage: familyFactor = 0.3; break;
        }
    }
    double megapixels = double(std::max(dstSpec().width, 0)) *
                        std::max(dstSpec().height, 0) / 1e6;
    double dur = std::max(src.durationSec, 1.0);
    double work = dur * (0.25 + megapixels / 2.0) * familyFactor *
                  std::clamp(quality, 0.1, 4.0);
    return work / std::max(speedFactor, 1e-6);
}
bool TranscodeQueue::add(TranscodeJob job, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (job.id.empty()) return fail("empty job id");
    if (this->job(job.id)) return fail("duplicate job id");
    if (!findProfile(job.profileId)) return fail("unknown codec profile");
    for (const auto& dep : job.dependsOn)
        if (dep == job.id) return fail("job depends on itself");
    job.state = JobState::Queued;
    job.progress = 0;
    jobs_.push_back(std::move(job));
    // Cycle check over the whole graph (deps may reference later jobs).
    std::map<std::string, int> mark; // 0 unvisited 1 visiting 2 done
    std::function<bool(const std::string&)> visit =
        [&](const std::string& id) -> bool {
        if (mark[id] == 1) return false;
        if (mark[id] == 2) return true;
        mark[id] = 1;
        const TranscodeJob* j = this->job(id);
        if (j)
            for (const auto& dep : j->dependsOn)
                if (!visit(dep)) return false;
        mark[id] = 2;
        return true;
    };
    for (const auto& j : jobs_)
        if (!visit(j.id)) {
            jobs_.pop_back();
            return fail("dependency cycle");
        }
    return true;
}
bool TranscodeQueue::remove(const std::string& id) {
    auto it = std::remove_if(jobs_.begin(), jobs_.end(),
                             [&](const TranscodeJob& j) { return j.id == id; });
    if (it == jobs_.end()) return false;
    jobs_.erase(it, jobs_.end());
    return true;
}
const TranscodeJob* TranscodeQueue::job(const std::string& id) const {
    for (const auto& j : jobs_) if (j.id == id) return &j;
    return nullptr;
}
bool TranscodeQueue::cancel(const std::string& id) {
    for (auto& j : jobs_)
        if (j.id == id &&
            (j.state == JobState::Queued || j.state == JobState::Running ||
             j.state == JobState::Blocked)) {
            j.state = JobState::Cancelled;
            return true;
        }
    return false;
}
bool TranscodeQueue::retry(const std::string& id) {
    for (auto& j : jobs_)
        if (j.id == id && (j.state == JobState::Failed ||
                           j.state == JobState::Cancelled)) {
            j.state = JobState::Queued;
            j.progress = 0;
            j.error.clear();
            return true;
        }
    return false;
}
bool TranscodeQueue::dependenciesDone(const TranscodeJob& j) const {
    for (const auto& dep : j.dependsOn) {
        const TranscodeJob* d = job(dep);
        if (!d || d->state != JobState::Done) return false;
    }
    return true;
}
bool TranscodeQueue::dependenciesFailed(const TranscodeJob& j) const {
    for (const auto& dep : j.dependsOn) {
        const TranscodeJob* d = job(dep);
        if (!d || d->state == JobState::Failed ||
            d->state == JobState::Cancelled)
            return true;
    }
    return false;
}
QueueForecast TranscodeQueue::forecast(int workers, double speedFactor) const {
    QueueForecast f;
    f.jobs = jobs_.size();
    workers = std::max(workers, 1);
    std::map<std::string, double> endOf;
    std::vector<double> workerFree(static_cast<std::size_t>(workers), 0);
    std::vector<const TranscodeJob*> pending;
    for (const auto& j : jobs_) {
        if (j.state == JobState::Cancelled || j.state == JobState::Failed)
            continue;
        pending.push_back(&j);
        const CodecProfile* p = findProfile(j.profileId);
        if (p) f.totalOutputBytes +=
            estimateSize(j.dstSpec(), *p, j.quality).bytes;
    }
    // List scheduling: repeatedly pick the highest-priority ready job.
    std::set<std::string> scheduled;
    while (scheduled.size() < pending.size()) {
        const TranscodeJob* best = nullptr;
        for (const TranscodeJob* j : pending) {
            if (scheduled.count(j->id)) continue;
            bool ready = true;
            for (const auto& dep : j->dependsOn)
                if (job(dep) && !scheduled.count(dep) &&
                    job(dep)->state != JobState::Done)
                    ready = false;
            if (!ready) continue;
            if (!best || j->priority > best->priority ||
                (j->priority == best->priority && j->id < best->id))
                best = j;
        }
        if (!best) break; // cycle/missing dep: leave unscheduled
        double depEnd = 0;
        for (const auto& dep : best->dependsOn)
            if (endOf.count(dep)) depEnd = std::max(depEnd, endOf[dep]);
        int worker = 0;
        for (int w = 1; w < workers; ++w)
            if (workerFree[static_cast<std::size_t>(w)] <
                workerFree[static_cast<std::size_t>(worker)])
                worker = w;
        double start = std::max(workerFree[static_cast<std::size_t>(worker)],
                                depEnd);
        double remaining = best->state == JobState::Running
                               ? best->simulatedSeconds(speedFactor) *
                                     (1 - best->progress)
                               : best->simulatedSeconds(speedFactor);
        double end = start + remaining;
        workerFree[static_cast<std::size_t>(worker)] = end;
        endOf[best->id] = end;
        scheduled.insert(best->id);
        f.schedule.push_back({best->id, worker, start, end});
        f.makespanSec = std::max(f.makespanSec, end);
    }
    return f;
}
void TranscodeQueue::tick(double dtSec, int workers, double speedFactor,
                          const std::vector<std::string>& failJobIds) {
    if (dtSec <= 0) return;
    workers = std::max(workers, 1);
    // Mark blocked jobs whose dependencies failed.
    for (auto& j : jobs_)
        if (j.state == JobState::Queued && dependenciesFailed(j)) {
            j.state = JobState::Blocked;
            j.error = "dependency failed or missing";
        }
    // Start ready jobs on free workers, priority first.
    auto runningCount = [&] {
        std::size_t n = 0;
        for (const auto& j : jobs_) if (j.state == JobState::Running) ++n;
        return n;
    };
    std::vector<TranscodeJob*> ready;
    for (auto& j : jobs_)
        if (j.state == JobState::Queued && dependenciesDone(j))
            ready.push_back(&j);
    std::sort(ready.begin(), ready.end(),
              [](const TranscodeJob* a, const TranscodeJob* b) {
                  if (a->priority != b->priority)
                      return a->priority > b->priority;
                  return a->id < b->id;
              });
    for (TranscodeJob* j : ready) {
        if (runningCount() >= static_cast<std::size_t>(workers)) break;
        j->state = JobState::Running;
    }
    std::set<std::string> failSet(failJobIds.begin(), failJobIds.end());
    for (auto& j : jobs_) {
        if (j.state != JobState::Running) continue;
        double total = j.simulatedSeconds(speedFactor);
        j.progress += total > 0 ? dtSec / total : 1;
        if (j.progress >= 1) {
            j.progress = 1;
            if (failSet.count(j.id)) {
                j.state = JobState::Failed;
                j.error = "simulated encode failure";
            } else {
                j.state = JobState::Done;
            }
        }
    }
}
std::size_t TranscodeQueue::countInState(JobState s) const {
    std::size_t n = 0;
    for (const auto& j : jobs_) if (j.state == s) ++n;
    return n;
}
bool TranscodeQueue::allSettled() const {
    return countInState(JobState::Queued) == 0 &&
           countInState(JobState::Running) == 0 &&
           countInState(JobState::Blocked) == 0;
}
std::string TranscodeQueue::report() const {
    std::ostringstream os;
    os << "media4 transcode queue: " << jobs_.size() << " job(s)";
    for (auto s : {JobState::Queued, JobState::Running, JobState::Done,
                   JobState::Failed, JobState::Cancelled, JobState::Blocked}) {
        std::size_t n = countInState(s);
        if (n) os << ", " << n << " " << toString(s);
    }
    auto f = forecast();
    os << "; forecast makespan " << fmt(f.makespanSec, 1) << "s, output "
       << fmt(double(f.totalOutputBytes) / 1e6, 1) << " MB (simulation only)";
    return os.str();
}

} // namespace lumen::media4
