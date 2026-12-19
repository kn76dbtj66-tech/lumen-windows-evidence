// LUMEN rig check: fixture diagnostics aggregation.
#include "lumen/rigcheck/diagnostics.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::rigcheck {

const char* toString(Severity s) {
    switch (s) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Blocker: return "blocker";
    }
    return "info";
}

namespace {
std::string fmt(double v, const char* f = "%.0f") {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}
int deduction(Severity s) {
    switch (s) {
        case Severity::Blocker: return 40;
        case Severity::Warning: return 12;
        case Severity::Info: return 3;
    }
    return 0;
}
}  // namespace

bool FixtureHealth::hasBlocker() const {
    return std::any_of(issues.begin(), issues.end(),
                       [](const Issue& i) { return i.severity == Severity::Blocker; });
}
const char* FixtureHealth::grade() const {
    if (hasBlocker() || score < 40) return "F";
    if (score >= 95) return "A";
    if (score >= 85) return "B";
    if (score >= 70) return "C";
    if (score >= 55) return "D";
    return "E";
}

FixtureHealth diagnoseFixture(const FixtureDiag& f, const DiagOptions& opts) {
    FixtureHealth h;
    h.fixtureId = f.fixtureId;
    auto add = [&](Severity sev, std::string code, std::string msg) {
        h.issues.push_back({sev, std::move(code), std::move(msg), f.fixtureId});
    };
    const std::string who = f.name.empty() ? ("fixture " + std::to_string(f.fixtureId)) : f.name;

    // Patch sanity.
    if (!f.patched) add(Severity::Blocker, "patch.unpatched", who + " is not patched");
    if (f.address < 1 || f.address > 512)
        add(Severity::Blocker, "patch.address",
            who + " address " + std::to_string(f.address) + " outside 1..512");
    if (f.footprint > 0 && f.address + f.footprint - 1 > 512)
        add(Severity::Blocker, "patch.overflow",
            who + " footprint runs past channel 512 (U" + std::to_string(f.universe) +
            " @" + std::to_string(f.address) + " +" + std::to_string(f.footprint) + ")");

    // RDM responsiveness.
    if (f.rdmExpected) {
        if (!f.rdmResponding)
            add(Severity::Warning, "rdm.not-probed", who + ": RDM not probed yet");
        else if (!*f.rdmResponding)
            add(Severity::Blocker, "rdm.no-response",
                who + ": no RDM response (check cable, splitter RDM pass-through, address)");
        else if (f.rdmLastSeenEpoch && opts.rdmMaxAgeSeconds > 0 &&
                 opts.nowEpoch - *f.rdmLastSeenEpoch > opts.rdmMaxAgeSeconds)
            add(Severity::Warning, "rdm.stale",
                who + ": RDM last seen " +
                std::to_string(opts.nowEpoch - *f.rdmLastSeenEpoch) + " s ago");
    }

    // Lamp.
    if (f.lamp) {
        const LampTracker& lamp = *f.lamp;
        const std::string life = fmt(lamp.equivalentHours()) + "/" +
                                 fmt(lamp.ratedHours()) + " equiv h (" +
                                 fmt(lamp.lifeFraction() * 100.0) + "%), " +
                                 std::to_string(lamp.strikes()) + " strikes";
        switch (lamp.health()) {
            case LampHealth::Failed:
                add(Severity::Blocker, "lamp.failed", who + ": lamp failed, " + life);
                break;
            case LampHealth::Overdue:
                add(Severity::Blocker, "lamp.overdue",
                    who + ": lamp past rated life, " + life + " - replace before show");
                break;
            case LampHealth::DueSoon:
                add(Severity::Warning, "lamp.due-soon",
                    who + ": lamp near end of life, " + life + " - have a spare ready");
                break;
            case LampHealth::Watch:
                add(Severity::Info, "lamp.watch", who + ": lamp ageing, " + life);
                break;
            case LampHealth::Unknown:
                add(Severity::Info, "lamp.unknown-life",
                    who + ": lamp rated life unknown, " + life);
                break;
            case LampHealth::Ok: break;
        }
        if (f.lampState && *f.lampState == LampState::NotPresent)
            add(Severity::Blocker, "lamp.not-present",
                who + ": RDM reports no lamp fitted");
    } else if (f.lampState && *f.lampState == LampState::NotPresent) {
        add(Severity::Blocker, "lamp.not-present", who + ": RDM reports no lamp fitted");
    }

    // Sensors.
    if (f.sensors && f.sensors->size() > 0) {
        const auto worst = f.sensors->worstStatus(opts.nowEpoch, opts.sensorMaxAgeSeconds);
        for (const auto& p : f.sensors->problems(opts.nowEpoch, opts.sensorMaxAgeSeconds)) {
            const Severity sev =
                (worst == SensorStatus::OutOfRange ||
                 worst == SensorStatus::AboveNormal || worst == SensorStatus::BelowNormal)
                    ? Severity::Warning : Severity::Info;
            add(sev, std::string("sensor.") + toString(worst), who + ": " + p);
        }
    }

    // Supply voltage.
    if (f.supplyVolts && (*f.supplyVolts < opts.supplyVoltsMin ||
                          *f.supplyVolts > opts.supplyVoltsMax))
        add(Severity::Warning, "power.voltage",
            who + ": supply " + fmt(*f.supplyVolts) + " V outside " +
            fmt(opts.supplyVoltsMin) + ".." + fmt(opts.supplyVoltsMax) + " V");

    // Operator tests not yet recorded are info here; the checklist decides
    // whether they gate the show.
    if (f.identifyTested && !*f.identifyTested)
        add(Severity::Warning, "test.identify-failed", who + ": identify test failed");
    if (f.outputTested && !*f.outputTested)
        add(Severity::Blocker, "test.output-failed",
            who + ": output test failed (no light / wrong colour)");
    if (f.isMover && f.movementTested && !*f.movementTested)
        add(Severity::Warning, "test.movement-failed",
            who + ": movement test failed (pan/tilt)");

    int score = 100;
    for (const auto& i : h.issues) score -= deduction(i.severity);
    h.score = std::max(0, score);
    return h;
}

std::vector<Issue> patchIssues(const std::vector<FixtureDiag>& fixtures) {
    std::vector<Issue> out;
    std::set<int> ids;
    // universe -> channel -> fixture id
    std::map<int, std::map<int, int>> occupancy;
    for (const auto& f : fixtures) {
        if (!ids.insert(f.fixtureId).second)
            out.push_back({Severity::Blocker, "patch.duplicate-id",
                           "duplicate fixture id " + std::to_string(f.fixtureId), f.fixtureId});
        if (!f.patched || f.footprint <= 0) continue;
        for (int ch = f.address; ch < f.address + f.footprint && ch <= 512; ++ch) {
            auto& slot = occupancy[f.universe][ch];
            if (slot != 0 && slot != f.fixtureId)
                out.push_back({Severity::Blocker, "patch.overlap",
                               "U" + std::to_string(f.universe) + " channel " +
                               std::to_string(ch) + " claimed by fixtures " +
                               std::to_string(slot) + " and " + std::to_string(f.fixtureId),
                               f.fixtureId});
            else
                slot = f.fixtureId;
        }
    }
    // One issue per overlapping pair is enough; collapse repeats per fixture.
    std::vector<Issue> dedup;
    std::set<std::pair<std::string, int>> seen;
    for (auto& i : out)
        if (seen.insert({i.code, i.fixtureId}).second) dedup.push_back(std::move(i));
    return dedup;
}

RigHealth diagnoseRig(const std::vector<FixtureDiag>& fixtures, const DiagOptions& opts) {
    RigHealth r;
    double sum = 0;
    for (const auto& f : fixtures) {
        auto h = diagnoseFixture(f, opts);
        sum += h.score;
        r.minScore = std::min(r.minScore, h.score);
        r.fixtures.push_back(std::move(h));
    }
    if (!fixtures.empty()) r.meanScore = sum / static_cast<double>(fixtures.size());
    else r.minScore = 100;
    for (const auto& h : r.fixtures)
        r.issues.insert(r.issues.end(), h.issues.begin(), h.issues.end());
    auto patch = patchIssues(fixtures);
    r.issues.insert(r.issues.end(), patch.begin(), patch.end());
    std::sort(r.issues.begin(), r.issues.end(), [](const Issue& a, const Issue& b) {
        if (a.severity != b.severity) return a.severity > b.severity;  // Blocker first
        if (a.fixtureId != b.fixtureId) return a.fixtureId < b.fixtureId;
        return a.code < b.code;
    });
    for (const auto& i : r.issues) {
        if (i.severity == Severity::Blocker) ++r.blockers;
        else if (i.severity == Severity::Warning) ++r.warnings;
        else ++r.infos;
    }
    return r;
}

}  // namespace lumen::rigcheck
