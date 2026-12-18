#include "lumen/paper2/cue_sheet.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::paper2 {

const char* toString(CueTrigger t) {
    switch (t) {
        case CueTrigger::Go: return "GO";
        case CueTrigger::Follow: return "Follow";
        case CueTrigger::Timecode: return "Timecode";
        case CueTrigger::Midi: return "MIDI";
        case CueTrigger::Sound: return "Sound";
        case CueTrigger::AutoStart: return "Auto-start";
    }
    return "GO";
}

std::string CueRow::triggerLabel() const {
    switch (trigger) {
        case CueTrigger::Go: return "GO";
        case CueTrigger::Follow:
            return "Follow " + paperwork::formatSeconds(followTime);
        case CueTrigger::Timecode:
            return timecode.empty() ? "Timecode" : "TC " + timecode;
        case CueTrigger::Midi: return "MIDI";
        case CueTrigger::Sound: return "Sound";
        case CueTrigger::AutoStart: return "Auto-start";
    }
    return "GO";
}

CueSheetModel buildCueSheet(const core::Sequence& sequence, const CueMetaMap& meta,
                            CueSheetOptions options) {
    return buildCueSheet(sequence.cues(), sequence.id, sequence.name, sequence.tracking,
                         meta, std::move(options));
}

CueSheetModel buildCueSheet(const std::vector<core::Cue>& cues, int sequenceId,
                            std::string sequenceName, bool tracking,
                            const CueMetaMap& meta, CueSheetOptions options) {
    CueSheetModel sheet;
    sheet.header = options.header;
    sheet.sequenceId = sequenceId;
    sheet.sequenceName = std::move(sequenceName);
    sheet.tracking = tracking;

    core::AttributeValues tracked;
    std::set<int> seenNumbers;
    int previousNumber = 0;
    bool havePrevious = false;

    for (std::size_t idx = 0; idx < cues.size(); ++idx) {
        const core::Cue& cue = cues[idx];
        CueRow row;
        row.number = cue.number;
        row.label = formatCueNumber(cue.number);
        row.name = cue.name;
        row.fadeIn = cue.fadeIn;
        row.fadeOut = cue.fadeOut;
        row.delay = cue.delay;
        row.follow = cue.follow;
        row.followTime = cue.followTime;
        row.trigger = cue.follow ? CueTrigger::Follow : CueTrigger::Go;
        if (auto it = meta.find(cue.number); it != meta.end()) {
            if (it->second.trigger) row.trigger = *it->second.trigger;
            row.timecode = it->second.timecode;
            row.act = it->second.act;
            row.scene = it->second.scene;
            row.notes = it->second.notes;
            row.standbyNote = it->second.standbyNote;
        }
        row.isSnap = cue.fadeIn <= 0.0 && cue.delay <= 0.0;

        auto flag = [&](Severity sev, const char* code, std::string msg) {
            sheet.issues.push_back({sev, code, std::move(msg), 0,
                                    static_cast<double>(cue.number)});
        };
        if (!seenNumbers.insert(cue.number).second)
            flag(Severity::Error, "cue.duplicate-number",
                 "Cue " + row.label + " appears more than once");
        if (havePrevious && cue.number < previousNumber)
            flag(Severity::Warning, "cue.out-of-order",
                 "Cue " + row.label + " follows cue " +
                     formatCueNumber(previousNumber) + " (numbers should increase)");
        previousNumber = cue.number;
        havePrevious = true;
        if (cue.fadeIn < 0 || cue.fadeOut < 0 || cue.delay < 0 || cue.followTime < 0)
            flag(Severity::Error, "cue.negative-time",
                 "Cue " + row.label + " has a negative fade/delay/follow time");
        if (cue.follow && cue.followTime <= 0)
            flag(Severity::Warning, "cue.follow-no-time",
                 "Cue " + row.label + " follows with no follow time (immediate)");
        if (cue.follow && idx + 1 == cues.size())
            flag(Severity::Warning, "cue.follow-last",
                 "Cue " + row.label + " is the last cue but set to follow");
        if (row.trigger == CueTrigger::Timecode && row.timecode.empty())
            flag(Severity::Warning, "cue.timecode-missing",
                 "Cue " + row.label + " triggers on timecode but has no timecode");
        if (options.warnUnnamedCues && cue.name.empty())
            flag(Severity::Info, "cue.unnamed", "Cue " + row.label + " has no name");

        // Tracking-aware change counts (same semantics as paperwork cue list).
        if (!tracking) tracked.clear();
        std::set<int> changedFixtureSet;
        for (const auto& [fixtureId, attrs] : cue.values) {
            ++row.storedFixtures;
            for (const auto& [attr, value] : attrs) {
                ++row.storedAttributes;
                const auto fit = tracked.find(fixtureId);
                const bool differs = fit == tracked.end() || !fit->second.count(attr) ||
                                     std::abs(fit->second.at(attr) - value) > 1e-9;
                if (differs) {
                    ++row.changedAttributes;
                    changedFixtureSet.insert(fixtureId);
                }
                tracked[fixtureId][attr] = value;
            }
        }
        row.changedFixtures = static_cast<int>(changedFixtureSet.size());

        // Blackout: at least one tracked dimmer and every tracked dimmer at 0.
        bool anyDimmer = false, allZero = true;
        for (const auto& [fixtureId, attrs] : tracked) {
            (void)fixtureId;
            if (auto it = attrs.find("DIMMER"); it != attrs.end()) {
                anyDimmer = true;
                if (it->second > 0.001) allZero = false;
            }
        }
        row.isBlackout = anyDimmer && allZero;

        if (cue.values.empty() && options.warnEmptyCues)
            flag(Severity::Warning, "cue.empty",
                 "Cue " + row.label + " stores no values");
        else if (!cue.values.empty() && row.changedAttributes == 0)
            flag(Severity::Info, "cue.no-change",
                 "Cue " + row.label + " changes nothing against the tracked state");

        sheet.timedRuntimeSec += cue.delay + cue.fadeIn +
                                 (cue.follow ? cue.followTime : 0.0);
        sheet.longestFadeSec = std::max(sheet.longestFadeSec, cue.fadeIn);
        if (row.isSnap) ++sheet.snapCount;
        if (cue.follow) ++sheet.followCount;
        if (row.isBlackout) ++sheet.blackoutCount;
        sheet.rows.push_back(std::move(row));
    }

    // Act/scene groups: consecutive runs; collapsed to one group when the
    // metadata never varies (or grouping is off).
    auto groupTitle = [](const CueRow& row) {
        if (!row.act.empty() && !row.scene.empty()) return row.act + " — " + row.scene;
        if (!row.act.empty()) return row.act;
        if (!row.scene.empty()) return row.scene;
        return std::string("(no act/scene)");
    };
    for (std::size_t i = 0; i < sheet.rows.size(); ++i) {
        const std::string title = options.groupByActScene
                                      ? groupTitle(sheet.rows[i])
                                      : std::string("Cues");
        if (sheet.groups.empty() || sheet.groups.back().title != title)
            sheet.groups.push_back(CueGroup{title, {}, 0, 0.0});
        CueGroup& g = sheet.groups.back();
        g.rowIndices.push_back(i);
        ++g.cueCount;
        const CueRow& row = sheet.rows[i];
        g.timedSeconds += row.delay + row.fadeIn + (row.follow ? row.followTime : 0.0);
    }
    return sheet;
}

paperwork::Report CueSheetModel::toReport() const {
    paperwork::Report r;
    r.title = "Cue Sheet";
    r.subtitle = "Sequence " + std::to_string(sequenceId) +
                 (sequenceName.empty() ? "" : " — " + sequenceName) +
                 (tracking ? " (tracking)" : " (cue-only)");
    r.showName = header.showName;
    r.meta = header.titleBlock();
    r.meta.emplace_back("Cues", std::to_string(rows.size()));
    r.meta.emplace_back("Timed runtime (excl. manual GO)",
                        paperwork::formatSeconds(timedRuntimeSec));
    r.meta.emplace_back("Snap cues", std::to_string(snapCount));
    r.meta.emplace_back("Follow cues", std::to_string(followCount));
    r.meta.emplace_back("Blackouts", std::to_string(blackoutCount));

    auto makeTable = [&](const CueGroup& g) {
        paperwork::Table t;
        t.title = g.title;
        t.columns = {"Cue", "Name", "Fade in", "Fade out", "Delay", "Trigger",
                     "Changed", "Notes"};
        t.columnWeights = {0.8, 2.8, 1.0, 1.0, 0.9, 1.5, 1.0, 2.4};
        for (std::size_t i : g.rowIndices) {
            const CueRow& row = rows[i];
            std::string notes = row.notes;
            if (row.isBlackout) notes = notes.empty() ? "BLACKOUT" : notes + " · BLACKOUT";
            t.rows.push_back({row.label, row.name,
                              paperwork::formatSeconds(row.fadeIn, true),
                              paperwork::formatSeconds(row.fadeOut, true),
                              paperwork::formatSeconds(row.delay, true),
                              row.triggerLabel(),
                              std::to_string(row.changedFixtures) + " fix / " +
                                  std::to_string(row.changedAttributes) + " attr",
                              notes});
        }
        if (t.rows.empty()) t.footnote = "No cues stored.";
        t.footnote = (t.footnote.empty() ? "" : t.footnote + " ") +
                     std::to_string(g.cueCount) + " cue(s), timed " +
                     paperwork::formatSeconds(g.timedSeconds) + ".";
        return t;
    };
    if (groups.empty()) {
        CueGroup empty{"Cues", {}, 0, 0.0};
        r.tables.push_back(makeTable(empty));
    } else {
        for (const auto& g : groups) r.tables.push_back(makeTable(g));
    }
    for (const auto& issue : issues) r.warnings.push_back(issue.toString());
    return r;
}

std::string CueSheetModel::callerScript() const {
    std::string out;
    out += "CUE CALLS — " + (header.showName.empty() ? std::string("Show") : header.showName) +
           " · Sequence " + std::to_string(sequenceId) +
           (sequenceName.empty() ? "" : " (" + sequenceName + ")") + "\n";
    if (!header.revision.empty()) out += "Revision " + header.revision + "\n";
    std::string currentGroup;
    for (std::size_t gi = 0; gi < groups.size(); ++gi) {
        const CueGroup& g = groups[gi];
        if (groups.size() > 1 && g.title != currentGroup) {
            out += "\n== " + g.title + " ==\n";
            currentGroup = g.title;
        }
        for (std::size_t i : g.rowIndices) {
            const CueRow& row = rows[i];
            const std::string name = row.name.empty() ? "" : " '" + row.name + "'";
            const std::string fade = row.isSnap
                                         ? "snap"
                                         : "fade " + paperwork::formatSeconds(row.fadeIn);
            out += "\nSTANDBY LX " + row.label + name + " (" + fade + ")";
            if (row.isBlackout) out += " — BLACKOUT";
            if (!row.standbyNote.empty()) out += " — " + row.standbyNote;
            out += "\n";
            switch (row.trigger) {
                case CueTrigger::Go:
                    out += "LX " + row.label + " GO\n";
                    break;
                case CueTrigger::Follow:
                    out += "LX " + row.label + " auto-follows after " +
                           paperwork::formatSeconds(row.followTime) + " — no GO\n";
                    break;
                case CueTrigger::Timecode:
                    out += "LX " + row.label + " on timecode " +
                           (row.timecode.empty() ? std::string("(unset)") : row.timecode) +
                           " — no GO\n";
                    break;
                default:
                    out += "LX " + row.label + " on " + toString(row.trigger) + " — no GO\n";
                    break;
            }
            if (!row.notes.empty()) out += "  note: " + row.notes + "\n";
        }
    }
    if (rows.empty()) out += "\n(no cues)\n";
    return out;
}

std::string CueSheetModel::toJson() const {
    std::string s = "{\n  \"document\": \"cue-sheet\",\n  \"sequence\": " +
                    std::to_string(sequenceId) +
                    ",\n  \"sequenceName\": " + jsonEscape(sequenceName) +
                    ",\n  \"tracking\": " + (tracking ? "true" : "false") +
                    ",\n  \"timedRuntimeSec\": " + formatNumber(timedRuntimeSec, 2) +
                    ",\n  \"cues\": [";
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const CueRow& row = rows[i];
        s += i ? ",\n" : "\n";
        s += "    {\"cue\": " + formatCueNumber(row.number) +
             ", \"name\": " + jsonEscape(row.name) +
             ", \"fadeIn\": " + formatNumber(row.fadeIn, 2) +
             ", \"fadeOut\": " + formatNumber(row.fadeOut, 2) +
             ", \"delay\": " + formatNumber(row.delay, 2) +
             ", \"follow\": " + (row.follow ? "true" : "false") +
             ", \"followTime\": " + formatNumber(row.followTime, 2) +
             ", \"trigger\": " + jsonEscape(toString(row.trigger)) +
             ", \"act\": " + jsonEscape(row.act) +
             ", \"scene\": " + jsonEscape(row.scene) +
             ", \"changedFixtures\": " + std::to_string(row.changedFixtures) +
             ", \"changedAttributes\": " + std::to_string(row.changedAttributes) +
             ", \"snap\": " + (row.isSnap ? "true" : "false") +
             ", \"blackout\": " + (row.isBlackout ? "true" : "false") +
             ", \"notes\": " + jsonEscape(row.notes) + "}";
    }
    s += rows.empty() ? "],\n" : "\n  ],\n";
    s += "  \"issues\": [";
    for (std::size_t i = 0; i < issues.size(); ++i) {
        const Issue& issue = issues[i];
        s += i ? ",\n" : "\n";
        s += "    {\"severity\": " + jsonEscape(toString(issue.severity)) +
             ", \"code\": " + jsonEscape(issue.code) +
             ", \"message\": " + jsonEscape(issue.message) +
             ", \"cue\": " +
             (issue.cueNumber ? formatCueNumber(*issue.cueNumber) : std::string("null")) +
             "}";
    }
    s += issues.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return s;
}

} // namespace lumen::paper2
