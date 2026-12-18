#pragma once
// Offline rehearsal simulation + what-if comparison. A scripted cue
// timeline is replayed through the full director5 pipeline with no
// live input and no output — the LD can ask "what would the Director
// have done across this setlist, and what changes if I set autonomy
// Auto / calmer weights?" before the show. Deterministic: same script
// + same config = same report, byte for byte in the summary lines.
#include "lumen/director5/candidates.hpp"

namespace lumen::director5 {

struct RehearsalCue {
    std::string title;
    d2::Situation situation;
    d3::Signals3 signals;
    double holdSec = 4.0;        // how long this cue is held (0,3600]
    double songProgress = -1;    // [0,1] or -1 unknown
    double showProgress = -1;
    bool valid(std::string* err = nullptr) const;
};

struct RehearsalReport {
    int cues = 0;
    int grantedVirtual = 0, proposed = 0, needsConfirm = 0, blocked = 0;
    int emergency = 0, blackoutHeld = 0;
    double meanIntensity = 0;    // over granted/proposed final intents
    double peakIntensity = 0;
    double strobeSec = 0;        // sum strobe>0 ? holdSec : 0 (granted)
    double meanScore = 0;        // mean chosen-candidate score
    std::map<std::string, int> variantCounts;  // chosen VariantKind ids
    std::map<std::string, int> kindCounts;     // Situation19 ids seen
    std::vector<std::string> issues;            // invalid cues, stable codes
    std::string summary() const;  // deterministic one-block report
};

// What-if diff between two reports (b - a), stable "key: a -> b" lines.
std::string diffReports(const RehearsalReport& a, const RehearsalReport& b);

} // namespace lumen::director5
