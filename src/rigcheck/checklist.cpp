// LUMEN rig check: pre-show checklist automation.
#include "lumen/rigcheck/checklist.hpp"

#include <algorithm>
#include <cstdio>
#include <map>

namespace lumen::rigcheck {

const char* toString(CheckCategory c) {
    switch (c) {
        case CheckCategory::Patch: return "patch";
        case CheckCategory::Power: return "power";
        case CheckCategory::Lamp: return "lamp";
        case CheckCategory::Sensors: return "sensors";
        case CheckCategory::Output: return "output";
        case CheckCategory::Safety: return "safety";
        case CheckCategory::Backup: return "backup";
        case CheckCategory::Rig: return "rig";
    }
    return "rig";
}
const char* toString(CheckState s) {
    switch (s) {
        case CheckState::Pending: return "pending";
        case CheckState::Pass: return "pass";
        case CheckState::Fail: return "fail";
        case CheckState::Waived: return "waived";
        case CheckState::NotApplicable: return "n/a";
    }
    return "pending";
}
const char* toString(Verdict v) {
    switch (v) {
        case Verdict::Go: return "GO";
        case Verdict::GoWithWarnings: return "GO WITH WARNINGS";
        case Verdict::NoGo: return "NO-GO";
        case Verdict::Incomplete: return "INCOMPLETE";
    }
    return "INCOMPLETE";
}

namespace {
std::string fmt(double v, const char* f = "%.0f") {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}
CheckItem autoItem(std::string key, CheckCategory cat, Severity sev, int fixtureId,
                   std::string title, CheckState state, std::string detail) {
    CheckItem i;
    i.key = std::move(key); i.category = cat; i.severity = sev;
    i.fixtureId = fixtureId; i.title = std::move(title);
    i.detail = std::move(detail); i.automated = true; i.state = state;
    return i;
}
CheckItem manualItem(std::string key, CheckCategory cat, Severity sev, int fixtureId,
                     std::string title, std::string detail) {
    CheckItem i;
    i.key = std::move(key); i.category = cat; i.severity = sev;
    i.fixtureId = fixtureId; i.title = std::move(title);
    i.detail = std::move(detail); i.automated = false;
    return i;
}
std::string fxKey(int id, const char* what) {
    return "fx" + std::to_string(id) + "." + what;
}
}  // namespace

void PreShowChecklist::build(const std::vector<FixtureDiag>& fixtures,
                             const ChecklistOptions& opts) {
    // Preserve manual state by key across rebuilds.
    std::map<std::string, CheckItem> previous;
    for (const auto& i : items_) previous[i.key] = i;

    std::vector<CheckItem> items;
    const DiagOptions& d = opts.diag;

    // --- rig-wide automated --------------------------------------------------
    {
        const auto patch = patchIssues(fixtures);
        std::string detail = patch.empty() ? "no overlaps or duplicate ids"
                                           : patch.front().message;
        if (patch.size() > 1) detail += " (+" + std::to_string(patch.size() - 1) + " more)";
        items.push_back(autoItem("rig.patch", CheckCategory::Patch, Severity::Blocker, 0,
                                 "Patch has no overlaps / duplicate ids",
                                 patch.empty() ? CheckState::Pass : CheckState::Fail, detail));
    }
    {
        std::size_t expected = 0, responding = 0;
        for (const auto& f : fixtures)
            if (f.rdmExpected) { ++expected; if (f.rdmResponding && *f.rdmResponding) ++responding; }
        if (expected > 0)
            items.push_back(autoItem(
                "rig.rdm-discovery", CheckCategory::Rig, Severity::Blocker, 0,
                "All RDM fixtures discovered",
                responding == expected ? CheckState::Pass : CheckState::Fail,
                std::to_string(responding) + "/" + std::to_string(expected) + " responding"));
    }

    // --- per fixture ---------------------------------------------------------
    for (const auto& f : fixtures) {
        const std::string who = f.name.empty() ? ("Fixture " + std::to_string(f.fixtureId)) : f.name;
        const std::string where = "U" + std::to_string(f.universe) + " @" +
                                  std::to_string(f.address);

        items.push_back(autoItem(
            fxKey(f.fixtureId, "patch"), CheckCategory::Patch, Severity::Blocker, f.fixtureId,
            who + " patched (" + where + ")",
            (f.patched && f.address >= 1 && f.address <= 512 &&
             (f.footprint == 0 || f.address + f.footprint - 1 <= 512))
                ? CheckState::Pass : CheckState::Fail,
            f.patched ? where : "not patched"));

        if (f.rdmExpected) {
            CheckState st = CheckState::Pending;
            std::string detail = "not probed yet";
            if (f.rdmResponding) {
                st = *f.rdmResponding ? CheckState::Pass : CheckState::Fail;
                detail = *f.rdmResponding
                             ? ("responding" + (f.rdmUid.empty() ? "" : ", UID " + f.rdmUid))
                             : "no RDM response - check cable/splitter/address";
            }
            items.push_back(autoItem(fxKey(f.fixtureId, "rdm"), CheckCategory::Rig,
                                     Severity::Blocker, f.fixtureId,
                                     who + " answers RDM", st, detail));
            if (opts.requireIdentifyTest)
                items.push_back(autoItem(
                    fxKey(f.fixtureId, "identify"), CheckCategory::Output, Severity::Warning,
                    f.fixtureId, who + " identify confirmed",
                    !f.identifyTested ? CheckState::Pending
                                      : (*f.identifyTested ? CheckState::Pass : CheckState::Fail),
                    !f.identifyTested ? "run identify and confirm the right fixture blinks"
                                      : (*f.identifyTested ? "confirmed" : "wrong fixture / no blink")));
        }

        // Lamp life.
        if (f.lamp) {
            const LampTracker& lamp = *f.lamp;
            const std::string detail =
                fmt(lamp.equivalentHours()) + "/" + fmt(lamp.ratedHours()) + " equiv h (" +
                fmt(lamp.lifeFraction() * 100.0) + "%), " + std::to_string(lamp.strikes()) +
                " strikes, " + toString(lamp.health());
            CheckState st = CheckState::Pass;
            Severity sev = Severity::Warning;
            switch (lamp.health()) {
                case LampHealth::Failed: case LampHealth::Overdue:
                    st = CheckState::Fail; sev = Severity::Blocker; break;
                case LampHealth::DueSoon: st = CheckState::Fail; break;
                case LampHealth::Watch: case LampHealth::Unknown: st = CheckState::Pass; break;
                case LampHealth::Ok: break;
            }
            if (f.lampState && *f.lampState == LampState::NotPresent) {
                st = CheckState::Fail; sev = Severity::Blocker;
            }
            items.push_back(autoItem(fxKey(f.fixtureId, "lamp.life"), CheckCategory::Lamp,
                                     sev, f.fixtureId, who + " lamp life OK", st, detail));
        } else if (opts.warnOnUntrackedLamp) {
            items.push_back(autoItem(fxKey(f.fixtureId, "lamp.life"), CheckCategory::Lamp,
                                     Severity::Warning, f.fixtureId,
                                     who + " lamp life OK", CheckState::Pending,
                                     "lamp hours not tracked for this fixture"));
        }

        // Sensors.
        if (f.sensors && f.sensors->size() > 0) {
            const auto worst = f.sensors->worstStatus(d.nowEpoch, d.sensorMaxAgeSeconds);
            const auto problems = f.sensors->problems(d.nowEpoch, d.sensorMaxAgeSeconds);
            CheckState st = CheckState::Pass;
            Severity sev = Severity::Warning;
            if (worst == SensorStatus::OutOfRange) { st = CheckState::Fail; sev = Severity::Blocker; }
            else if (worst == SensorStatus::AboveNormal || worst == SensorStatus::BelowNormal)
                st = CheckState::Fail;
            else if (worst == SensorStatus::Stale || worst == SensorStatus::NoData)
                st = CheckState::Pending;
            items.push_back(autoItem(
                fxKey(f.fixtureId, "sensors"), CheckCategory::Sensors, sev, f.fixtureId,
                who + " sensors in normal range", st,
                problems.empty() ? std::to_string(f.sensors->size()) + " sensor(s) ok"
                                 : problems.front() +
                                       (problems.size() > 1
                                            ? " (+" + std::to_string(problems.size() - 1) + " more)"
                                            : "")));
        } else if (opts.warnOnNoSensors && f.rdmExpected) {
            items.push_back(autoItem(fxKey(f.fixtureId, "sensors"), CheckCategory::Sensors,
                                     Severity::Info, f.fixtureId,
                                     who + " sensors in normal range", CheckState::Pending,
                                     "no sensor data read from fixture"));
        }

        // Supply voltage (only when measured).
        if (f.supplyVolts) {
            const bool ok = *f.supplyVolts >= d.supplyVoltsMin && *f.supplyVolts <= d.supplyVoltsMax;
            items.push_back(autoItem(fxKey(f.fixtureId, "power.voltage"), CheckCategory::Power,
                                     Severity::Warning, f.fixtureId,
                                     who + " supply voltage in range",
                                     ok ? CheckState::Pass : CheckState::Fail,
                                     fmt(*f.supplyVolts) + " V (allowed " + fmt(d.supplyVoltsMin) +
                                         ".." + fmt(d.supplyVoltsMax) + " V)"));
        }

        if (opts.requireOutputTest)
            items.push_back(autoItem(
                fxKey(f.fixtureId, "output"), CheckCategory::Output, Severity::Blocker,
                f.fixtureId, who + " output test (dimmer/colour)",
                !f.outputTested ? CheckState::Pending
                                : (*f.outputTested ? CheckState::Pass : CheckState::Fail),
                !f.outputTested ? "sweep dimmer + colours and record result"
                                : (*f.outputTested ? "seen working" : "no/wrong output")));
        if (f.isMover && opts.requireMovementTest)
            items.push_back(autoItem(
                fxKey(f.fixtureId, "movement"), CheckCategory::Output, Severity::Warning,
                f.fixtureId, who + " movement test (pan/tilt)",
                !f.movementTested ? CheckState::Pending
                                  : (*f.movementTested ? CheckState::Pass : CheckState::Fail),
                !f.movementTested ? "run pan/tilt sweep and record result"
                                  : (*f.movementTested ? "seen working" : "movement fault")));
    }

    // --- rig-wide manual ------------------------------------------------------
    if (opts.includeManualSafety) {
        items.push_back(manualItem("rig.safety-cables", CheckCategory::Safety,
                                   Severity::Blocker, 0, "Safety cables / secondary rigging fitted",
                                   "every flown fixture has a safety bond"));
        items.push_back(manualItem("rig.rigging", CheckCategory::Safety, Severity::Blocker, 0,
                                   "Rigging & truss inspected", "pins, clamps, loads within rating"));
        items.push_back(manualItem("rig.focus", CheckCategory::Output, Severity::Warning, 0,
                                   "Focus / position check done", "presets hit their marks"));
        items.push_back(manualItem("rig.comms", CheckCategory::Rig, Severity::Warning, 0,
                                   "FOH comms check", "talkback to stage / followspot"));
        items.push_back(manualItem("rig.haze", CheckCategory::Rig, Severity::Info, 0,
                                   "Haze / atmospherics ready", "fluid level, fan, fire-alarm isolation agreed"));
    }
    if (opts.includeBackupItems) {
        items.push_back(manualItem("rig.show-saved", CheckCategory::Backup, Severity::Blocker, 0,
                                   "Show file saved", "saved after last change"));
        items.push_back(manualItem("rig.backup-copy", CheckCategory::Backup, Severity::Warning, 0,
                                   "Backup copy made", "second copy off the console"));
        items.push_back(manualItem("rig.spares", CheckCategory::Backup, Severity::Warning, 0,
                                   "Spares ready", "spare lamp/LED module, cables, fuses at FOH"));
        items.push_back(manualItem("rig.blackout", CheckCategory::Safety, Severity::Warning, 0,
                                   "Blackout / house-light state agreed",
                                   "who calls it, emergency state known"));
    }

    // Restore manual state / waivers from the previous build.
    for (auto& i : items) {
        const auto it = previous.find(i.key);
        if (it == previous.end()) continue;
        const CheckItem& prev = it->second;
        if (prev.state == CheckState::Waived) {
            i.state = CheckState::Waived;
            i.signedBy = prev.signedBy;
            i.signedAt = prev.signedAt;
            i.waiverReason = prev.waiverReason;
        } else if (!i.automated && prev.state != CheckState::Pending) {
            i.state = prev.state;
            i.signedBy = prev.signedBy;
            i.signedAt = prev.signedAt;
            if (!prev.detail.empty() && prev.state == CheckState::Fail) i.detail = prev.detail;
        }
    }
    items_ = std::move(items);
}

const CheckItem* PreShowChecklist::find(const std::string& key) const {
    for (const auto& i : items_) if (i.key == key) return &i;
    return nullptr;
}
CheckItem* PreShowChecklist::findMut(const std::string& key) {
    for (auto& i : items_) if (i.key == key) return &i;
    return nullptr;
}

bool PreShowChecklist::signOff(const std::string& key, std::string by,
                               std::int64_t nowEpoch, std::string* error) {
    auto* i = findMut(key);
    if (!i) { if (error) *error = "unknown check item: " + key; return false; }
    if (i->automated) { if (error) *error = "automated item cannot be signed off: " + key; return false; }
    i->state = CheckState::Pass;
    i->signedBy = std::move(by);
    i->signedAt = nowEpoch;
    i->waiverReason.clear();
    return true;
}
bool PreShowChecklist::failManual(const std::string& key, std::string by,
                                  std::int64_t nowEpoch, std::string note,
                                  std::string* error) {
    auto* i = findMut(key);
    if (!i) { if (error) *error = "unknown check item: " + key; return false; }
    if (i->automated) { if (error) *error = "automated item cannot be failed manually: " + key; return false; }
    i->state = CheckState::Fail;
    i->signedBy = std::move(by);
    i->signedAt = nowEpoch;
    if (!note.empty()) i->detail = std::move(note);
    return true;
}
bool PreShowChecklist::waive(const std::string& key, std::string by, std::string reason,
                             std::int64_t nowEpoch, std::string* error) {
    auto* i = findMut(key);
    if (!i) { if (error) *error = "unknown check item: " + key; return false; }
    if (i->state == CheckState::Pass) {
        if (error) *error = "item already passes, nothing to waive: " + key;
        return false;
    }
    if (i->severity == Severity::Blocker && (reason.empty() || by.empty())) {
        if (error) *error = "waiving a blocker needs author and reason";
        return false;
    }
    i->state = CheckState::Waived;
    i->signedBy = std::move(by);
    i->signedAt = nowEpoch;
    i->waiverReason = std::move(reason);
    return true;
}
bool PreShowChecklist::resetItem(const std::string& key, std::string* error) {
    auto* i = findMut(key);
    if (!i) { if (error) *error = "unknown check item: " + key; return false; }
    if (i->automated && i->state != CheckState::Waived) {
        if (error) *error = "automated item re-evaluates on rebuild: " + key;
        return false;
    }
    i->state = CheckState::Pending;
    i->signedBy.clear();
    i->signedAt = 0;
    i->waiverReason.clear();
    return true;
}
std::size_t PreShowChecklist::signOffCategory(CheckCategory c, std::string by,
                                              std::int64_t nowEpoch) {
    std::size_t n = 0;
    for (auto& i : items_)
        if (!i.automated && i.category == c && i.state == CheckState::Pending) {
            i.state = CheckState::Pass;
            i.signedBy = by;
            i.signedAt = nowEpoch;
            ++n;
        }
    return n;
}

PreShowChecklist::Summary PreShowChecklist::summary() const {
    Summary s;
    s.total = items_.size();
    for (const auto& i : items_) {
        switch (i.state) {
            case CheckState::Pass: ++s.pass; break;
            case CheckState::Fail:
                ++s.fail;
                if (i.severity == Severity::Blocker) ++s.blockerFail;
                if (i.severity == Severity::Warning) ++s.warningFail;
                break;
            case CheckState::Pending:
                ++s.pending;
                if (i.severity == Severity::Blocker) ++s.blockerPending;
                break;
            case CheckState::Waived: ++s.waived; break;
            case CheckState::NotApplicable: ++s.na; break;
        }
    }
    if (s.total > 0)
        s.percentComplete = 100.0 * static_cast<double>(s.total - s.pending) /
                            static_cast<double>(s.total);
    if (s.blockerFail > 0) s.verdict = Verdict::NoGo;
    else if (s.pending > 0) s.verdict = Verdict::Incomplete;
    else if (s.warningFail > 0 || s.waived > 0) s.verdict = Verdict::GoWithWarnings;
    else s.verdict = Verdict::Go;
    return s;
}

std::vector<const CheckItem*> PreShowChecklist::outstanding() const {
    std::vector<const CheckItem*> out;
    for (const auto& i : items_)
        if (i.state == CheckState::Pending || i.state == CheckState::Fail) out.push_back(&i);
    std::sort(out.begin(), out.end(), [](const CheckItem* a, const CheckItem* b) {
        if (a->severity != b->severity) return a->severity > b->severity;
        if (a->state != b->state) return a->state == CheckState::Fail;
        return a->key < b->key;
    });
    return out;
}

// --- reports -------------------------------------------------------------------
namespace {
const char* mark(CheckState s) {
    switch (s) {
        case CheckState::Pass: return "[x]";
        case CheckState::Fail: return "[!]";
        case CheckState::Waived: return "[~]";
        case CheckState::NotApplicable: return "[-]";
        case CheckState::Pending: return "[ ]";
    }
    return "[ ]";
}
std::string csvEscape(const std::string& v) {
    if (v.find_first_of(",\"\n") == std::string::npos) return v;
    std::string out = "\"";
    for (char c : v) { if (c == '"') out += "\"\""; else out += c; }
    return out + "\"";
}
}  // namespace

std::string PreShowChecklist::toText(const std::string& showName) const {
    const Summary s = summary();
    std::string out = "LUMEN pre-show checklist";
    if (!showName.empty()) out += " - " + showName;
    out += "\nVerdict: " + std::string(toString(s.verdict)) + "  (" +
           std::to_string(s.pass) + " pass, " + std::to_string(s.fail) + " fail, " +
           std::to_string(s.pending) + " pending, " + std::to_string(s.waived) +
           " waived, " + fmt(s.percentComplete) + "% complete)\n\n";
    CheckCategory last = CheckCategory::Rig;
    bool first = true;
    for (const auto& i : items_) {
        if (first || i.category != last) {
            out += std::string(toString(i.category)) + ":\n";
            last = i.category;
            first = false;
        }
        out += "  " + std::string(mark(i.state)) + " " + i.title;
        if (i.severity == Severity::Blocker) out += " (blocker)";
        if (!i.detail.empty()) out += " - " + i.detail;
        if (i.state == CheckState::Waived)
            out += " [waived by " + i.signedBy + ": " + i.waiverReason + "]";
        else if (!i.signedBy.empty())
            out += " [signed " + i.signedBy + "]";
        out += "\n";
    }
    return out;
}

std::string PreShowChecklist::toMarkdown(const std::string& showName) const {
    const Summary s = summary();
    std::string out = "# Pre-show checklist";
    if (!showName.empty()) out += " - " + showName;
    out += "\n\n**Verdict: " + std::string(toString(s.verdict)) + "** (" +
           std::to_string(s.pass) + " pass, " + std::to_string(s.fail) + " fail, " +
           std::to_string(s.pending) + " pending, " + std::to_string(s.waived) +
           " waived)\n\n| State | Severity | Check | Detail |\n|---|---|---|---|\n";
    for (const auto& i : items_) {
        out += "| " + std::string(toString(i.state)) + " | " + toString(i.severity) +
               " | " + i.title + " | " + i.detail;
        if (i.state == CheckState::Waived)
            out += " (waived by " + i.signedBy + ": " + i.waiverReason + ")";
        out += " |\n";
    }
    return out;
}

std::string PreShowChecklist::toCsv() const {
    std::string out = "key,category,severity,fixture,state,automated,title,detail,signed_by,waiver_reason\n";
    for (const auto& i : items_) {
        out += csvEscape(i.key) + "," + toString(i.category) + "," + toString(i.severity) +
               "," + std::to_string(i.fixtureId) + "," + toString(i.state) + "," +
               (i.automated ? "1" : "0") + "," + csvEscape(i.title) + "," +
               csvEscape(i.detail) + "," + csvEscape(i.signedBy) + "," +
               csvEscape(i.waiverReason) + "\n";
    }
    return out;
}

}  // namespace lumen::rigcheck
