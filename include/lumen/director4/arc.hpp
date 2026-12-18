#pragma once
// LUMEN director4 — depth wave over director3 (19 situations).
// director2 gave context/time/space, director3 gave every situation its
// own profile + caps. director4 adds the *long horizon* a human LD
// thinks in: show arc (don't spend the peak in song one), novelty /
// repetition avoidance, audience fatigue, musical-phrase timing,
// cumulative exposure budgets, signal-loss degradation, and the
// operator autonomy / teach / undo layer.
//
// HONESTY / SAFETY: deterministic rule-based conditioning, NOT a trained
// model (provenance says so on every intent). Demo / virtual only:
// intents are data for the visualizer and channel monitor — no DMX,
// network or hardware output, and no output-enable path exists here.
// Every director4 stage only ever *tightens* what director3 granted
// (intensity / strobe / movement / audience weight never rise), with
// two documented exceptions that mirror director2/3: Emergency
// house-full (egress) and a house-zone floor on signal loss. Emergency
// is operator-declared only, never inferred, and bypasses arc,
// exposure, phrase quantisation and autonomy alike.
#include "lumen/director3/director3.hpp"
#include <deque>

namespace lumen::director4 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;

// --- Show arc -----------------------------------------------------------
enum class ArcPhase { Opening, Rising, Peak, Cooldown, Closing, House };
const char* toString(ArcPhase p);

enum class SongRole { Opener, Standard, Ballad, Anthem, Closer, EncoreSong, Interlude };
const char* toString(SongRole r);
std::optional<SongRole> parseSongRole(const std::string& id);

struct ArcConfig {
    double peakReserve = 0.15;      // headroom held back early in the show
    std::size_t noveltyWindow = 8;  // recent looks compared for repetition
    double repetitionPenalty = 0.25;// max extra dimming for a repeated look
    double fatigueTauSec = 180.0;   // decay constant of the fatigue model
    bool valid(std::string* err = nullptr) const;
};

struct LookRecord {
    d3::Situation19 kind = d3::Situation19::Unknown;
    double hue = 0;                 // dominant palette hue [0,1)
    double intensity = 0;           // granted intensity [0,1]
    d2::Movement movement = d2::Movement::Static;
    std::int64_t atMs = 0;
};

struct GuardedArc {
    d2::Intent intent;
    std::vector<std::string> codes;  // stable codes, one per change
    double ceilingFactor = 1.0;      // factor actually applied to intensity
    double novelty = 1.0;            // novelty of the *requested* look
};

// Long-horizon dramaturgy state: granted-look history, fatigue and
// novelty. Purely advisory tightening — it can reserve headroom and
// rotate a repeated palette, it can never make a look brighter, faster
// or strobe harder than director3 already granted.
class ShowArc {
public:
    explicit ShowArc(ArcConfig cfg = {}) : cfg_(cfg) {}
    const ArcConfig& config() const { return cfg_; }

    // Record a granted (virtual) look. Emergency is not a "look" and is
    // not recorded; non-monotonic timestamps are clamped to the last
    // record so a rewound clock cannot fake recovery from fatigue.
    void noteLook(d3::Situation19 kind, const d2::Intent& granted,
                  std::int64_t nowMs);
    void noteSongStart(SongRole role, std::int64_t nowMs);
    SongRole songRole() const { return role_; }
    std::size_t historySize() const { return history_.size(); }
    int peakCount() const;  // recorded looks at intensity >= 0.85
    void reset();

    // Arc phase from progress. Progress is [0,1], -1 = unknown (then the
    // situation alone decides: house kinds -> House, Drop/Encore -> Peak).
    ArcPhase phase(d3::Situation19 kind, double songProgress = -1,
                   double showProgress = -1) const;

    // Audience fatigue [0,1]: exponentially decayed sum of recent
    // high-intensity looks. Decays with wall time, so a ballad or an
    // intermission genuinely rests the room.
    double fatigue(std::int64_t nowMs) const;

    // Novelty [0,1] of a candidate look vs the recent window: 1 = unlike
    // anything recent, 0 = same situation + hue + movement as the last
    // look. Empty history is fully novel.
    double novelty(const d2::Intent& candidate, d3::Situation19 kind) const;

    // Intensity ceiling factor [0.55,1] from peak reserve (early show /
    // early song), fatigue and sustained-peak cooldown. House, Speech,
    // Applause and Emergency are never arc-dimmed (factor 1).
    double ceilingFactor(d3::Situation19 kind, std::int64_t nowMs,
                         double songProgress = -1,
                         double showProgress = -1) const;

    // Apply arc tightening to a director3-granted intent: scale
    // intensity by ceilingFactor (plus repetition penalty when the look
    // repeats), scale movement speed with fatigue, and — only when the
    // palette repeats a recent hue and no strobe is running — rotate the
    // palette away from the repeated hue (never into saturated red).
    // Blackout (intensity 0, all zones 0) is held exactly.
    GuardedArc applyArc(const d2::Intent& granted, d3::Situation19 kind,
                        std::int64_t nowMs, double songProgress = -1,
                        double showProgress = -1) const;

private:
    ArcConfig cfg_;
    std::deque<LookRecord> history_;
    SongRole role_ = SongRole::Standard;
    std::int64_t lastMs_ = -1;
    static constexpr std::size_t kMaxHistory = 256;
};

// --- Setlist planning ---------------------------------------------------
struct SongSlot {
    std::string title;
    SongRole role = SongRole::Standard;
    double durationSec = 240;
    double energy = 0.5;  // [0,1] musical energy of the song
    bool valid(std::string* err = nullptr) const;
};

struct SetlistPlan {
    std::vector<double> peakBudget;  // per song, shares sum to 1 (or empty)
    std::vector<std::string> issues; // stable codes, e.g. "encore_not_last"
    double totalSec = 0;
    int peakSongs = 0;               // Anthem/EncoreSong slots
    bool ok() const;                 // no "error:"-prefixed issue
};

// Allocate the show's peak budget across a setlist and sanity-check its
// dramaturgy: encore must close, closer before encore, three anthems in
// a row exhausts the room, a >90 min show with no interlude/house break
// is flagged, ballad straight after the opener wastes the opening, etc.
// Deterministic; invalid slots are reported, never silently dropped.
SetlistPlan planSetlist(const std::vector<SongSlot>& slots);

} // namespace lumen::director4
