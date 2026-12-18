#pragma once
// Cue sheet export model: typed cue rows with trigger/act/scene metadata,
// tracking-aware change counts, blackout/snap detection, act/scene groups,
// structured validation issues, a standby caller script for the DSM, and
// Report/JSON renderings.
//
// core::Cue carries timings + values only; paperwork metadata a cue sheet
// needs (act/scene, timecode trigger, operator notes) arrives as CueMeta
// keyed by cue number, so the console model stays untouched.
#include "lumen/core/console.hpp"
#include "lumen/paper2/common.hpp"
#include "lumen/paperwork/paperwork.hpp"
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::paper2 {

enum class CueTrigger { Go, Follow, Timecode, Midi, Sound, AutoStart };
[[nodiscard]] const char* toString(CueTrigger t);

struct CueMeta {
    std::optional<CueTrigger> trigger;  // overrides follow/GO inference
    std::string timecode;               // e.g. "01:12:30:00" for Timecode trigger
    std::string act;                    // e.g. "Act 1"
    std::string scene;                  // e.g. "Scene 3 — Ballroom"
    std::string notes;                  // operator / DSM note
    std::string standbyNote;            // extra standby warning text
};

using CueMetaMap = std::map<int, CueMeta>;  // by core cue number

struct CueRow {
    double number = 0.0;
    std::string label;            // formatCueNumber(number)
    std::string name;
    double fadeIn = 0.0;
    double fadeOut = 0.0;
    double delay = 0.0;
    bool follow = false;
    double followTime = 0.0;
    CueTrigger trigger = CueTrigger::Go;
    std::string timecode;
    std::string act, scene, notes, standbyNote;
    int storedFixtures = 0;       // fixtures with values stored in this cue
    int storedAttributes = 0;
    int changedFixtures = 0;      // tracking-aware: value actually differs
    int changedAttributes = 0;
    bool isSnap = false;          // fadeIn == 0 and delay == 0
    bool isBlackout = false;      // tracked dimmers all at zero after this cue
    [[nodiscard]] std::string triggerLabel() const;  // "GO", "Follow 2.0s", "TC 01:.."
};

struct CueGroup {
    std::string title;                    // "Act 1 — Scene 3", "(no act/scene)", ...
    std::vector<std::size_t> rowIndices;
    int cueCount = 0;
    double timedSeconds = 0.0;            // delay+fadeIn+follow, excl. manual GO waits
};

struct CueSheetOptions {
    DocumentHeader header;
    bool groupByActScene = true;   // only splits when meta actually varies
    bool warnEmptyCues = true;
    bool warnUnnamedCues = false;
};

struct CueSheetModel {
    DocumentHeader header;
    int sequenceId = 1;
    std::string sequenceName;
    bool tracking = true;
    std::vector<CueRow> rows;
    std::vector<CueGroup> groups;
    std::vector<Issue> issues;
    int snapCount = 0;
    int followCount = 0;
    int blackoutCount = 0;
    double timedRuntimeSec = 0.0;  // sum delay+fadeIn+followTime (paperwork formula)
    double longestFadeSec = 0.0;

    [[nodiscard]] paperwork::Report toReport() const;
    [[nodiscard]] std::string toJson() const;
    // DSM standby/GO calls, one or two lines per cue. Follow/timecode cues
    // are marked as needing no GO press.
    [[nodiscard]] std::string callerScript() const;
};

[[nodiscard]] CueSheetModel buildCueSheet(const core::Sequence& sequence,
                                          const CueMetaMap& meta = {},
                                          CueSheetOptions options = {});
// Raw cue list (imported data): duplicates / non-monotonic numbers reported.
[[nodiscard]] CueSheetModel buildCueSheet(const std::vector<core::Cue>& cues,
                                          int sequenceId, std::string sequenceName,
                                          bool tracking, const CueMetaMap& meta = {},
                                          CueSheetOptions options = {});

} // namespace lumen::paper2
