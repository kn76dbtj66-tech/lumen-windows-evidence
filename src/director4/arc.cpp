#include "lumen/director4/arc.hpp"
#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::director4 {
namespace {
bool isUntouchable(d3::Situation19 k) {  // arc never dims these
    return k == d3::Situation19::Emergency || d3::isHouse19(k) ||
           k == d3::Situation19::Speech || k == d3::Situation19::Applause;
}
double dominantHue(const d2::Intent& in) {
    return in.paletteHues.empty() ? 0.0 : d2::clampd(in.paletteHues[0], 0, 0.999999);
}
bool isBlackout(const d2::Intent& in) {
    if (in.intensity != 0 || in.strobeHz != 0) return false;
    for (const auto& [zone, w] : in.zoneWeights) if (w != 0) return false;
    return true;
}
} // namespace

const char* toString(ArcPhase p) {
    switch (p) {
        case ArcPhase::Opening: return "opening";
        case ArcPhase::Rising: return "rising";
        case ArcPhase::Peak: return "peak";
        case ArcPhase::Cooldown: return "cooldown";
        case ArcPhase::Closing: return "closing";
        case ArcPhase::House: return "house";
    }
    return "house";
}
const char* toString(SongRole r) {
    switch (r) {
        case SongRole::Opener: return "opener";
        case SongRole::Standard: return "standard";
        case SongRole::Ballad: return "ballad";
        case SongRole::Anthem: return "anthem";
        case SongRole::Closer: return "closer";
        case SongRole::EncoreSong: return "encore_song";
        case SongRole::Interlude: return "interlude";
    }
    return "standard";
}
std::optional<SongRole> parseSongRole(const std::string& id) {
    for (SongRole r : {SongRole::Opener, SongRole::Standard, SongRole::Ballad,
                       SongRole::Anthem, SongRole::Closer, SongRole::EncoreSong,
                       SongRole::Interlude})
        if (id == toString(r)) return r;
    return std::nullopt;
}

bool ArcConfig::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!d2::finite01(peakReserve) || peakReserve > 0.5)
        return bad("peakReserve must be [0,0.5]");
    if (noveltyWindow == 0 || noveltyWindow > 64)
        return bad("noveltyWindow must be [1,64]");
    if (!d2::finite01(repetitionPenalty) || repetitionPenalty > 0.5)
        return bad("repetitionPenalty must be [0,0.5]");
    if (!std::isfinite(fatigueTauSec) || fatigueTauSec < 10 || fatigueTauSec > 3600)
        return bad("fatigueTauSec must be [10,3600]");
    return true;
}

void ShowArc::noteLook(d3::Situation19 kind, const d2::Intent& granted,
                       std::int64_t nowMs) {
    if (kind == d3::Situation19::Emergency) return;  // egress, not a look
    const std::int64_t at = std::max(nowMs, lastMs_);  // clamp rewinds
    lastMs_ = at;
    LookRecord rec;
    rec.kind = kind;
    rec.hue = dominantHue(granted);
    rec.intensity = d2::clamp01(granted.intensity);
    rec.movement = granted.movement;
    rec.atMs = at;
    history_.push_back(rec);
    while (history_.size() > kMaxHistory) history_.pop_front();
}
void ShowArc::noteSongStart(SongRole role, std::int64_t nowMs) {
    role_ = role;
    lastMs_ = std::max(nowMs, lastMs_);
}
int ShowArc::peakCount() const {
    int n = 0;
    for (const auto& r : history_) if (r.intensity >= 0.85) ++n;
    return n;
}
void ShowArc::reset() {
    history_.clear();
    role_ = SongRole::Standard;
    lastMs_ = -1;
}

ArcPhase ShowArc::phase(d3::Situation19 kind, double songProgress,
                        double showProgress) const {
    if (d3::isHouse19(kind) || kind == d3::Situation19::Emergency)
        return ArcPhase::House;
    const bool showKnown = d2::finite01(showProgress);
    if (showKnown && showProgress >= 0.92 &&
        kind != d3::Situation19::Encore && kind != d3::Situation19::Drop)
        return ArcPhase::Closing;
    if (d3::isHighEnergy19(kind)) return ArcPhase::Peak;
    if (showKnown && showProgress < 0.15) return ArcPhase::Opening;
    if (d2::finite01(songProgress) && songProgress < 0.15 &&
        (kind == d3::Situation19::Intro || kind == d3::Situation19::Verse))
        return ArcPhase::Opening;
    // Sustained recent peaks followed by a calmer section = cooldown.
    int recentPeaks = 0;
    const std::size_t n = std::min<std::size_t>(history_.size(), 4);
    for (std::size_t i = 0; i < n; ++i)
        if (history_[history_.size() - 1 - i].intensity >= 0.85) ++recentPeaks;
    if (recentPeaks >= 3 && !d3::isHighEnergy19(kind)) return ArcPhase::Cooldown;
    return ArcPhase::Rising;
}

double ShowArc::fatigue(std::int64_t nowMs) const {
    double sum = 0;
    for (const auto& r : history_) {
        const double ageSec = std::max<std::int64_t>(0, nowMs - r.atMs) / 1000.0;
        const double excess = std::max(0.0, r.intensity - 0.65) / 0.35;
        sum += excess * excess * std::exp(-ageSec / cfg_.fatigueTauSec);
    }
    return d2::clamp01(1.0 - std::exp(-sum / 3.0));
}

double ShowArc::novelty(const d2::Intent& candidate, d3::Situation19 kind) const {
    if (history_.empty()) return 1.0;
    const double hue = dominantHue(candidate);
    double closest = 1.0;  // smallest distance to a recent look
    const std::size_t n = std::min(history_.size(), cfg_.noveltyWindow);
    for (std::size_t i = 0; i < n; ++i) {
        const LookRecord& r = history_[history_.size() - 1 - i];
        const double recency = 1.0 - 0.5 * (static_cast<double>(i) /
                                            static_cast<double>(n));
        double dist = d2::hueDistance(hue, r.hue) * 2.0;      // [0,1]
        if (r.kind != kind) dist += 0.35;
        if (r.movement != candidate.movement) dist += 0.2;
        dist = std::min(1.0, dist);
        // Older looks matter less: blend distance toward "novel".
        const double effective = 1.0 - (1.0 - dist) * recency;
        closest = std::min(closest, effective);
    }
    return d2::clamp01(closest);
}

double ShowArc::ceilingFactor(d3::Situation19 kind, std::int64_t nowMs,
                              double songProgress, double showProgress) const {
    if (isUntouchable(kind)) return 1.0;
    double factor = 1.0;
    // Peak reserve: hold headroom back early so the first Drop/Encore
    // still has somewhere to go. A Drop itself may spend the reserve.
    if (d2::finite01(showProgress) && showProgress < 0.3 &&
        kind != d3::Situation19::Drop && kind != d3::Situation19::Encore)
        factor -= cfg_.peakReserve * (1.0 - showProgress / 0.3);
    if (d2::finite01(songProgress) && songProgress < 0.2 &&
        kind != d3::Situation19::Drop)
        factor -= 0.5 * cfg_.peakReserve * (1.0 - songProgress / 0.2);
    if (role_ == SongRole::Ballad) factor -= 0.1;
    if (role_ == SongRole::Interlude) factor -= 0.2;
    // Fatigue: a tired room gets relief, but a Drop/Encore is allowed
    // to be the moment the fatigue was saved for (half penalty).
    const double f = fatigue(nowMs);
    if (f > 0.55) {
        double penalty = 0.3 * (f - 0.55) / 0.45;
        if (kind == d3::Situation19::Drop || kind == d3::Situation19::Encore)
            penalty *= 0.5;
        factor -= penalty;
    }
    // Sustained-peak cooldown for non-peak sections.
    if (phase(kind, songProgress, showProgress) == ArcPhase::Cooldown)
        factor -= 0.1;
    return d2::clampd(factor, 0.55, 1.0);
}

GuardedArc ShowArc::applyArc(const d2::Intent& granted, d3::Situation19 kind,
                             std::int64_t nowMs, double songProgress,
                             double showProgress) const {
    GuardedArc out;
    out.intent = granted;
    out.novelty = novelty(granted, kind);
    if (kind == d3::Situation19::Emergency || isBlackout(granted))
        return out;  // egress / blackout held exactly
    double factor = ceilingFactor(kind, nowMs, songProgress, showProgress);
    if (!isUntouchable(kind) && out.novelty < 0.35 && history_.size() >= 2) {
        const double penalty = cfg_.repetitionPenalty * (0.35 - out.novelty) / 0.35;
        factor = std::max(0.55, factor - penalty);
        out.codes.push_back("arc:repetition_penalty");
    }
    out.ceilingFactor = factor;
    if (factor < 1.0 && out.intent.intensity > 0) {
        out.intent.intensity = d2::clamp01(out.intent.intensity * factor);
        out.codes.push_back(std::string("arc:ceiling:") + toString(phase(kind, songProgress, showProgress)));
    }
    // Fatigue also calms movement (never speeds it up).
    const double f = fatigue(nowMs);
    if (!isUntouchable(kind) && f > 0.6 && out.intent.movementSpeed > 0) {
        out.intent.movementSpeed *= 1.0 - 0.4 * (f - 0.6) / 0.4;
        out.codes.push_back("arc:fatigue_movement");
    }
    // Palette rotation for a repeated hue: artistic, not a raise — but
    // never while strobing, never in house/speech, never into red.
    if (!isUntouchable(kind) && out.novelty < 0.3 && history_.size() >= 2 &&
        out.intent.strobeHz == 0 && !out.intent.paletteHues.empty()) {
        const double golden = 0.381966;
        for (double& h : out.intent.paletteHues) {
            double rotated = h + golden;
            rotated -= std::floor(rotated);
            if (d2::hueDistance(rotated, 0.0) < 0.06) rotated += 0.12;
            rotated -= std::floor(rotated);
            h = rotated;
        }
        out.codes.push_back("arc:palette_rotated");
    }
    std::sort(out.codes.begin(), out.codes.end());
    out.codes.erase(std::unique(out.codes.begin(), out.codes.end()),
                    out.codes.end());
    return out;
}

// --- Setlist ------------------------------------------------------------
bool SongSlot::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (title.empty()) return bad("song title empty");
    if (!std::isfinite(durationSec) || durationSec <= 0 || durationSec > 3600)
        return bad("durationSec must be (0,3600]");
    if (!d2::finite01(energy)) return bad("energy out of [0,1]");
    return true;
}
bool SetlistPlan::ok() const {
    for (const auto& i : issues) if (i.rfind("error:", 0) == 0) return false;
    return true;
}

SetlistPlan planSetlist(const std::vector<SongSlot>& slots) {
    SetlistPlan plan;
    if (slots.empty()) {
        plan.issues.push_back("error:empty_setlist");
        return plan;
    }
    std::set<std::string> titles;
    double weightSum = 0;
    std::vector<double> weights(slots.size(), 0);
    bool hasBreak = false;
    int anthemRun = 0;
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const SongSlot& s = slots[i];
        std::string err;
        if (!s.valid(&err))
            plan.issues.push_back("error:invalid_slot:" + std::to_string(i) + ":" + err);
        if (!titles.insert(s.title).second)
            plan.issues.push_back("warning:duplicate_title:" + s.title);
        plan.totalSec += std::isfinite(s.durationSec) ? std::max(0.0, s.durationSec) : 0;
        double w = 0.4 + d2::clamp01(s.energy);
        switch (s.role) {
            case SongRole::Opener: w *= 1.2; break;
            case SongRole::Ballad: w *= 0.35; break;
            case SongRole::Anthem: w *= 1.6; ++plan.peakSongs; break;
            case SongRole::Closer: w *= 1.4; break;
            case SongRole::EncoreSong: w *= 1.8; ++plan.peakSongs; break;
            case SongRole::Interlude: w *= 0.15; hasBreak = true; break;
            case SongRole::Standard: break;
        }
        weights[i] = w;
        weightSum += w;
        anthemRun = (s.role == SongRole::Anthem) ? anthemRun + 1 : 0;
        if (anthemRun == 3)
            plan.issues.push_back("warning:three_anthems_in_a_row:" + std::to_string(i));
        if (s.role == SongRole::EncoreSong && i + 1 != slots.size())
            plan.issues.push_back("error:encore_not_last:" + std::to_string(i));
        if (s.role == SongRole::Opener && i != 0)
            plan.issues.push_back("warning:opener_not_first:" + std::to_string(i));
        if (s.role == SongRole::Closer && i + 1 < slots.size() &&
            slots[i + 1].role != SongRole::EncoreSong)
            plan.issues.push_back("warning:closer_not_before_encore:" + std::to_string(i));
    }
    if (slots.front().role == SongRole::Ballad)
        plan.issues.push_back("warning:ballad_opens_show");
    if (slots.size() > 1 && slots[1].role == SongRole::Ballad &&
        slots[0].role == SongRole::Opener)
        plan.issues.push_back("warning:ballad_after_opener");
    if (plan.totalSec > 5400 && !hasBreak)
        plan.issues.push_back("warning:long_show_no_break");
    if (plan.peakSongs == 0 && slots.size() >= 5)
        plan.issues.push_back("warning:no_peak_song");
    plan.peakBudget.assign(slots.size(), 0);
    if (weightSum > 0)
        for (std::size_t i = 0; i < slots.size(); ++i)
            plan.peakBudget[i] = weights[i] / weightSum;
    std::sort(plan.issues.begin(), plan.issues.end());
    plan.issues.erase(std::unique(plan.issues.begin(), plan.issues.end()),
                      plan.issues.end());
    return plan;
}

} // namespace lumen::director4
