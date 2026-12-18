// LUMEN led8 install schedule (CPM/PERT/crew). Planning only, demo mode:
// nothing is booked or dispatched (see common.hpp).
#include "lumen/led8/install_schedule.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::led8 {
namespace {

bool hasEstimate(const InstallTask& t) {
    return t.optimisticHours != 0.0 || t.mostLikelyHours != 0.0 ||
           t.pessimisticHours != 0.0;
}
bool estimateValid(const InstallTask& t) {
    return nonNegativeFinite(t.optimisticHours) &&
           nonNegativeFinite(t.mostLikelyHours) &&
           nonNegativeFinite(t.pessimisticHours) &&
           t.optimisticHours <= t.mostLikelyHours &&
           t.mostLikelyHours <= t.pessimisticHours;
}
double plannedDuration(const InstallTask& t, bool usePert) {
    if (t.milestone) return 0.0;
    return usePert ? pertExpectedHours(t) : t.durationHours;
}

// Forward CPM pass over `tasks` (already validated, acyclic) with the
// given durations; returns earliest starts/finishes and a topological
// order (input order breaks ties, so results are deterministic).
struct Forward {
    std::vector<double> es, ef;
    std::vector<std::size_t> topo;
    double duration = 0.0;
};
Forward forwardPass(const std::vector<InstallTask>& tasks,
                    const std::vector<double>& durations,
                    const std::map<std::string, std::size_t>& index) {
    Forward f;
    const std::size_t n = tasks.size();
    f.es.assign(n, 0.0);
    f.ef.assign(n, 0.0);
    std::vector<std::size_t> indegree(n, 0);
    std::vector<std::vector<std::size_t>> succ(n);
    for (std::size_t i = 0; i < n; ++i)
        for (const auto& p : tasks[i].predecessors) {
            succ[index.at(p)].push_back(i);
            ++indegree[i];
        }
    std::set<std::size_t> ready;
    for (std::size_t i = 0; i < n; ++i)
        if (indegree[i] == 0) ready.insert(i);
    while (!ready.empty()) {
        const std::size_t i = *ready.begin();
        ready.erase(ready.begin());
        f.topo.push_back(i);
        double es = 0.0;
        for (const auto& p : tasks[i].predecessors)
            es = std::max(es, f.ef[index.at(p)]);
        f.es[i] = es;
        f.ef[i] = es + durations[i];
        f.duration = std::max(f.duration, f.ef[i]);
        for (std::size_t s : succ[i])
            if (--indegree[s] == 0) ready.insert(s);
    }
    return f;
}

// One longest (tight-predecessor) chain ending at the latest finish.
std::vector<std::size_t> criticalChain(
    const std::vector<InstallTask>& tasks, const Forward& f,
    const std::map<std::string, std::size_t>& index) {
    std::vector<std::size_t> chain;
    if (tasks.empty()) return chain;
    // Latest finish wins; ties (e.g. a milestone sitting on its
    // predecessor's finish) go to the later task in topological order so
    // the chain runs all the way to the checkpoint.
    std::size_t cur = f.topo.empty() ? 0 : f.topo.front();
    for (std::size_t i : f.topo)
        if (f.ef[i] >= f.ef[cur] - 1e-9) cur = i;
    while (true) {
        chain.push_back(cur);
        std::size_t next = tasks.size();
        for (const auto& p : tasks[cur].predecessors) {
            const std::size_t pi = index.at(p);
            if (std::abs(f.ef[pi] - f.es[cur]) <= 1e-9 &&
                (next == tasks.size() || pi < next))
                next = pi;
        }
        if (next == tasks.size()) break;
        cur = next;
    }
    std::reverse(chain.begin(), chain.end());
    return chain;
}

}  // namespace

double pertExpectedHours(const InstallTask& task) {
    if (task.milestone) return 0.0;
    if (!hasEstimate(task) || !estimateValid(task))
        return nonNegativeFinite(task.durationHours) ? task.durationHours
                                                     : 0.0;
    return (task.optimisticHours + 4.0 * task.mostLikelyHours +
            task.pessimisticHours) /
           6.0;
}

double pertVarianceHours2(const InstallTask& task) {
    if (task.milestone || !hasEstimate(task) || !estimateValid(task))
        return 0.0;
    const double s = (task.pessimisticHours - task.optimisticHours) / 6.0;
    return s * s;
}

ScheduleReport evaluateSchedule(const std::vector<InstallTask>& tasks,
                                const ScheduleSpec& spec) {
    ScheduleReport r;
    if (!nonNegativeFinite(spec.deadlineHours) || spec.crewCapacity < 0 ||
        !nonNegativeFinite(spec.nearCriticalFloatHours)) {
        addIssue(r.issues, Severity::Error, "schedule.bad_spec",
                 "deadline, crew capacity and near-critical band must be "
                 "non-negative");
        return r;
    }
    if (tasks.empty()) {
        addIssue(r.issues, Severity::Error, "schedule.no_tasks",
                 "no install tasks to schedule");
        return r;
    }

    // --- validate; invalid tasks are excluded, never half-scheduled.
    std::vector<InstallTask> valid;
    std::set<std::string> allIds, seen;
    for (const auto& t : tasks)
        if (!t.id.empty()) allIds.insert(t.id);
    for (const auto& t : tasks) {
        if (t.id.empty()) {
            addIssue(r.issues, Severity::Error, "schedule.empty_id",
                     "task with empty id excluded");
            continue;
        }
        if (!seen.insert(t.id).second) {
            addIssue(r.issues, Severity::Error, "schedule.duplicate_id",
                     "duplicate task id excluded", t.id);
            continue;
        }
        if (!nonNegativeFinite(t.durationHours) || t.crew < 0) {
            addIssue(r.issues, Severity::Error, "schedule.bad_task",
                     "duration must be non-negative and crew >= 0; task "
                     "excluded",
                     t.id);
            continue;
        }
        if (hasEstimate(t) && !estimateValid(t)) {
            addIssue(r.issues, Severity::Error, "schedule.bad_estimate",
                     "three-point estimate must satisfy 0 <= optimistic "
                     "<= most likely <= pessimistic; task excluded",
                     t.id);
            continue;
        }
        bool badPred = false;
        std::set<std::string> predSeen;
        for (const auto& p : t.predecessors) {
            if (p == t.id) {
                addIssue(r.issues, Severity::Error, "schedule.self_dependency",
                         "task depends on itself; excluded", t.id);
                badPred = true;
            } else if (!allIds.count(p)) {
                addIssue(r.issues, Severity::Error,
                         "schedule.unknown_predecessor",
                         "predecessor '" + p + "' is not a task; excluded",
                         t.id);
                badPred = true;
            } else if (!predSeen.insert(p).second) {
                addIssue(r.issues, Severity::Warning,
                         "schedule.duplicate_predecessor",
                         "predecessor '" + p + "' listed twice", t.id);
            }
        }
        if (badPred) continue;
        InstallTask clean = t;
        clean.predecessors.assign(predSeen.begin(), predSeen.end());
        // Keep the caller's predecessor order (dedup only).
        clean.predecessors.clear();
        std::set<std::string> kept;
        for (const auto& p : t.predecessors)
            if (kept.insert(p).second) clean.predecessors.push_back(p);
        valid.push_back(std::move(clean));
    }
    // Prune tasks whose predecessor was excluded, transitively.
    bool pruned = true;
    while (pruned) {
        pruned = false;
        std::set<std::string> validIds;
        for (const auto& t : valid) validIds.insert(t.id);
        std::vector<InstallTask> kept;
        for (const auto& t : valid) {
            bool orphan = false;
            for (const auto& p : t.predecessors)
                if (!validIds.count(p)) orphan = true;
            if (orphan) {
                addIssue(r.issues, Severity::Error,
                         "schedule.predecessor_excluded",
                         "a predecessor was excluded; task cannot be "
                         "scheduled",
                         t.id);
                pruned = true;
            } else {
                kept.push_back(t);
            }
        }
        valid = std::move(kept);
    }
    if (valid.empty()) return r;

    std::map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < valid.size(); ++i) index[valid[i].id] = i;

    // --- cycle check (Kahn): whatever never becomes ready is in, or
    // downstream of, a dependency cycle.
    {
        std::vector<double> zero(valid.size(), 0.0);
        Forward probe = forwardPass(valid, zero, index);
        if (probe.topo.size() != valid.size()) {
            std::set<std::size_t> done(probe.topo.begin(), probe.topo.end());
            for (std::size_t i = 0; i < valid.size(); ++i)
                if (!done.count(i))
                    addIssue(r.issues, Severity::Error, "schedule.cycle",
                             "task is in or downstream of a dependency "
                             "cycle; not scheduled",
                             valid[i].id);
            std::vector<InstallTask> acyclic;
            for (std::size_t i : probe.topo) acyclic.push_back(valid[i]);
            // Restore input order among the schedulable remainder.
            std::sort(acyclic.begin(), acyclic.end(),
                      [&](const InstallTask& a, const InstallTask& b) {
                          return index[a.id] < index[b.id];
                      });
            valid = std::move(acyclic);
            index.clear();
            for (std::size_t i = 0; i < valid.size(); ++i)
                index[valid[i].id] = i;
            // Predecessors of survivors are survivors (Kahn invariant),
            // except a survivor cannot depend on a cyclic task.
            if (valid.empty()) return r;
        }
    }

    const std::size_t n = valid.size();
    std::vector<double> durations(n);
    for (std::size_t i = 0; i < n; ++i)
        durations[i] = plannedDuration(valid[i], spec.usePertExpected);
    Forward f = forwardPass(valid, durations, index);
    r.projectDurationHours = f.duration;

    std::vector<std::vector<std::size_t>> succ(n);
    for (std::size_t i = 0; i < n; ++i)
        for (const auto& p : valid[i].predecessors)
            succ[index[p]].push_back(i);

    const bool hasDeadline = spec.deadlineHours > 0.0;
    const double horizon = hasDeadline ? spec.deadlineHours : f.duration;
    r.deadlineSlackHours = hasDeadline ? spec.deadlineHours - f.duration : 0.0;
    r.meetsDeadline = !hasDeadline || f.duration <= spec.deadlineHours + 1e-9;
    if (!r.meetsDeadline)
        addIssue(r.issues, Severity::Warning, "schedule.deadline_missed",
                 "earliest finish " + num(f.duration) +
                     " h is past the " + num(spec.deadlineHours) +
                     " h deadline");

    // Backward pass from the horizon (deadline or earliest finish).
    std::vector<double> ls(n, 0.0), lf(n, horizon);
    for (auto it = f.topo.rbegin(); it != f.topo.rend(); ++it) {
        const std::size_t i = *it;
        double latest = horizon;
        for (std::size_t s : succ[i]) latest = std::min(latest, ls[s]);
        lf[i] = latest;
        ls[i] = latest - durations[i];
    }
    const double slack = hasDeadline ? r.deadlineSlackHours : 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        ScheduledTask st;
        st.id = valid[i].id;
        st.durationHours = durations[i];
        st.earliestStart = f.es[i];
        st.earliestFinish = f.ef[i];
        st.latestStart = ls[i];
        st.latestFinish = lf[i];
        st.totalFloat = ls[i] - f.es[i];
        double freeFloat = f.duration - f.ef[i];
        for (std::size_t s : succ[i])
            freeFloat = std::min(freeFloat, f.es[s] - f.ef[i]);
        st.freeFloat = freeFloat;
        // Criticality is against the earliest finish, so a generous
        // deadline does not make the critical path vanish.
        st.critical = st.totalFloat - slack <= 1e-9;
        st.nearCritical = !st.critical &&
                          st.totalFloat - slack <=
                              spec.nearCriticalFloatHours + 1e-9;
        st.crew = valid[i].crew;
        if (st.nearCritical)
            addIssue(r.issues, Severity::Info, "schedule.near_critical",
                     "only " + num(st.totalFloat - slack) +
                         " h of float; a small slip makes this critical",
                     st.id);
        r.tasks.push_back(std::move(st));
        r.totalCrewHours += durations[i] * valid[i].crew;
    }

    for (std::size_t i : criticalChain(valid, f, index)) {
        r.criticalPath.push_back(valid[i].id);
        r.criticalPathHours += durations[i];
    }

    // --- PERT on expected durations (independent of the display mode).
    {
        std::vector<double> expected(n);
        for (std::size_t i = 0; i < n; ++i)
            expected[i] = plannedDuration(valid[i], true);
        Forward pf = forwardPass(valid, expected, index);
        r.pertExpectedFinishHours = pf.duration;
        double var = 0.0;
        for (std::size_t i : criticalChain(valid, pf, index))
            var += pertVarianceHours2(valid[i]);
        r.pertSigmaHours = std::sqrt(var);
        if (hasDeadline) {
            r.hasDeadlineProbability = true;
            r.deadlineProbability =
                r.pertSigmaHours > 0.0
                    ? normalCdf((spec.deadlineHours - pf.duration) /
                                r.pertSigmaHours)
                    : (spec.deadlineHours >= pf.duration ? 1.0 : 0.0);
        }
    }

    // --- crew-demand profile of the earliest-start schedule.
    {
        std::vector<double> times;
        for (std::size_t i = 0; i < n; ++i)
            if (durations[i] > 0.0 && valid[i].crew > 0) {
                times.push_back(f.es[i]);
                times.push_back(f.ef[i]);
            }
        std::sort(times.begin(), times.end());
        times.erase(std::unique(times.begin(), times.end(),
                                [](double a, double b) {
                                    return std::abs(a - b) <= 1e-9;
                                }),
                    times.end());
        for (std::size_t k = 0; k + 1 < times.size(); ++k) {
            const double start = times[k], end = times[k + 1];
            if (end - start <= 1e-9) continue;
            int crew = 0;
            for (std::size_t i = 0; i < n; ++i)
                if (durations[i] > 0.0 && f.es[i] <= start + 1e-9 &&
                    f.ef[i] >= end - 1e-9)
                    crew += valid[i].crew;
            if (crew == 0) continue;
            r.peakCrew = std::max(r.peakCrew, crew);
            const bool over =
                spec.crewCapacity > 0 && crew > spec.crewCapacity;
            if (over)
                r.overCapacityCrewHours +=
                    (crew - spec.crewCapacity) * (end - start);
            if (!r.crewProfile.empty() &&
                r.crewProfile.back().crew == crew &&
                std::abs(r.crewProfile.back().end - start) <= 1e-9) {
                r.crewProfile.back().end = end;
            } else {
                r.crewProfile.push_back(CrewSegment{start, end, crew, over});
            }
        }
        if (spec.crewCapacity > 0 && r.peakCrew > spec.crewCapacity)
            addIssue(r.issues, Severity::Warning,
                     "schedule.crew_over_capacity",
                     "earliest-start schedule peaks at " +
                         std::to_string(r.peakCrew) + " crew vs capacity " +
                         std::to_string(spec.crewCapacity) +
                         "; delay non-critical work into its float");
    }

    r.feasible = !hasErrors(r.issues) && r.meetsDeadline;
    return r;
}

DelayImpact shiftTaskDuration(const std::vector<InstallTask>& tasks,
                              const std::string& taskId, double deltaHours,
                              const ScheduleSpec& spec) {
    DelayImpact out;
    if (!std::isfinite(deltaHours)) {
        addIssue(out.issues, Severity::Error, "schedule.bad_delta",
                 "duration shift must be finite");
        return out;
    }
    const ScheduleReport before = evaluateSchedule(tasks, spec);
    std::vector<InstallTask> shifted = tasks;
    bool wasCritical = false;
    for (const auto& t : before.tasks)
        if (t.id == taskId) wasCritical = t.critical;
    for (auto& t : shifted) {
        if (t.id != taskId) continue;
        out.found = true;
        if (!t.milestone) {
            t.durationHours = std::max(0.0, t.durationHours + deltaHours);
            if (hasEstimate(t)) {
                t.optimisticHours =
                    std::max(0.0, t.optimisticHours + deltaHours);
                t.mostLikelyHours =
                    std::max(0.0, t.mostLikelyHours + deltaHours);
                t.pessimisticHours =
                    std::max(0.0, t.pessimisticHours + deltaHours);
            }
        }
    }
    if (!out.found) {
        addIssue(out.issues, Severity::Error, "schedule.unknown_task",
                 "task to shift was not found", taskId);
        return out;
    }
    const ScheduleReport after = evaluateSchedule(shifted, spec);
    out.newDurationHours = after.projectDurationHours;
    out.deltaHours = after.projectDurationHours - before.projectDurationHours;
    out.stillMeetsDeadline = after.meetsDeadline;
    for (const auto& t : after.tasks)
        if (t.id == taskId)
            out.taskBecomesCritical = t.critical && !wasCritical;
    out.issues = after.issues;
    return out;
}

std::vector<std::string> tasksThatCanSlip(const ScheduleReport& report,
                                          double hours) {
    std::vector<std::string> out;
    if (!report.feasible || !nonNegativeFinite(hours)) return out;
    for (const auto& t : report.tasks)
        if (t.totalFloat >= hours - 1e-9) out.push_back(t.id);
    return out;
}

// ------------------------------------------------------------------ export
std::string scheduleCsv(const ScheduleReport& report) {
    std::string out =
        "task,duration_h,earliest_start,earliest_finish,latest_start,"
        "latest_finish,total_float_h,free_float_h,critical,crew\n";
    for (const auto& t : report.tasks)
        out += csvField(t.id) + "," + num(t.durationHours) + "," +
               num(t.earliestStart) + "," + num(t.earliestFinish) + "," +
               num(t.latestStart) + "," + num(t.latestFinish) + "," +
               num(t.totalFloat) + "," + num(t.freeFloat) + "," +
               (t.critical ? "yes" : "no") + "," +
               std::to_string(t.crew) + "\n";
    return out;
}

std::string scheduleJson(const ScheduleReport& report) {
    std::string out = "{\"feasible\":";
    out += report.feasible ? "true" : "false";
    out += ",\"projectDurationHours\":" +
           num(report.projectDurationHours) +
           ",\"deadlineSlackHours\":" + num(report.deadlineSlackHours) +
           ",\"criticalPath\":[";
    bool first = true;
    for (const auto& id : report.criticalPath) {
        if (!first) out += ",";
        first = false;
        out += "\"" + jsonEscape(id) + "\"";
    }
    out += "],\"pertExpectedFinishHours\":" +
           num(report.pertExpectedFinishHours) +
           ",\"pertSigmaHours\":" + num(report.pertSigmaHours);
    if (report.hasDeadlineProbability)
        out += ",\"deadlineProbability\":" +
               num(report.deadlineProbability);
    out += ",\"peakCrew\":" + std::to_string(report.peakCrew) +
           ",\"totalCrewHours\":" + num(report.totalCrewHours) +
           ",\"overCapacityCrewHours\":" +
           num(report.overCapacityCrewHours) + ",\"tasks\":[";
    first = true;
    for (const auto& t : report.tasks) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(t.id) +
               "\",\"durationHours\":" + num(t.durationHours) +
               ",\"earliestStart\":" + num(t.earliestStart) +
               ",\"totalFloat\":" + num(t.totalFloat) +
               ",\"critical\":" + (t.critical ? "true" : "false") + "}";
    }
    out += "]}";
    return out;
}

std::string scheduleReportText(const ScheduleReport& report) {
    std::string out = "LUMEN led8 install schedule (demo, planning only)\n";
    out += "earliest finish " + num(report.projectDurationHours) +
           " h; feasible " + (report.feasible ? "yes" : "no") + "\n";
    out += "critical path:";
    for (const auto& id : report.criticalPath) out += " " + id + " ->";
    if (!report.criticalPath.empty()) out.erase(out.size() - 3);
    out += " (" + num(report.criticalPathHours) + " h)\n";
    out += "PERT expected finish " + num(report.pertExpectedFinishHours) +
           " h, sigma " + num(report.pertSigmaHours) + " h";
    if (report.hasDeadlineProbability)
        out += ", P(meet deadline) " + num(report.deadlineProbability);
    out += "\ncrew: peak " + std::to_string(report.peakCrew) + ", total " +
           num(report.totalCrewHours) + " crew-hours";
    if (report.overCapacityCrewHours > 0.0)
        out += ", over-capacity " + num(report.overCapacityCrewHours) +
               " crew-hours";
    out += "\n";
    for (const auto& t : report.tasks)
        out += "  " + t.id + ": " + num(t.earliestStart) + "-" +
               num(t.earliestFinish) + " h, float " + num(t.totalFloat) +
               " h" + (t.critical ? " (critical)" : "") + "\n";
    for (const auto& i : report.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               (i.subjectId.empty() ? "" : " (" + i.subjectId + ")") + ": " +
               i.message + "\n";
    return out;
}

std::string explainSchedule(const ScheduleReport& report) {
    if (report.tasks.empty())
        return "No schedulable tasks: check the task list for cycles, "
               "unknown predecessors or bad estimates.";
    std::string out = "Earliest finish is " +
                      num(report.projectDurationHours) +
                      " h along the critical path ";
    for (std::size_t i = 0; i < report.criticalPath.size(); ++i) {
        if (i) out += " -> ";
        out += report.criticalPath[i];
    }
    out += ". ";
    if (report.hasDeadlineProbability)
        out += "PERT puts the chance of meeting the deadline at " +
               num(report.deadlineProbability * 100.0) + "% (sigma " +
               num(report.pertSigmaHours) + " h). ";
    const ScheduledTask* tightest = nullptr;
    for (const auto& t : report.tasks)
        if (!t.critical &&
            (!tightest || t.totalFloat < tightest->totalFloat))
            tightest = &t;
    if (tightest)
        out += "Tightest non-critical task is " + tightest->id + " with " +
               num(tightest->totalFloat) + " h of float. ";
    out += "Crew peaks at " + std::to_string(report.peakCrew) + " (" +
           num(report.totalCrewHours) + " crew-hours total)";
    out += report.overCapacityCrewHours > 0.0
               ? "; that exceeds capacity by " +
                     num(report.overCapacityCrewHours) +
                     " crew-hours, so slide non-critical work into its "
                     "float before adding people."
               : ".";
    return out;
}

}  // namespace lumen::led8
