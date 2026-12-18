// converse5: multi-step task plan (dependency DAG).
#include "lumen/converse5/converse5.hpp"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <set>

namespace lumen::converse5 {

const char* stepStateName(StepState s) {
    switch (s) {
        case StepState::Pending: return "pending";
        case StepState::Ready: return "ready";
        case StepState::Running: return "running";
        case StepState::Done: return "done";
        case StepState::Failed: return "failed";
        case StepState::Skipped: return "skipped";
        case StepState::Blocked: return "blocked";
    }
    return "unknown";
}

namespace {
std::optional<StepState> stateFromName(const std::string& n) {
    for (auto s : {StepState::Pending, StepState::Ready, StepState::Running,
                   StepState::Done, StepState::Failed, StepState::Skipped,
                   StepState::Blocked})
        if (n == stepStateName(s)) return s;
    return std::nullopt;
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\\' && i + 1 < line.size()) {
            cur += line[i];
            cur += line[++i];
        } else if (line[i] == '\t') {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += line[i];
        }
    }
    out.push_back(cur);
    return out;
}

// Split an escaped comma list (deps), honouring \, escapes.
std::vector<std::string> splitEscapedCommas(const std::string& field) {
    std::vector<std::string> out;
    if (field.empty()) return out;
    std::string cur;
    for (std::size_t i = 0; i < field.size(); ++i) {
        if (field[i] == '\\' && i + 1 < field.size()) {
            cur += field[i];
            cur += field[++i];
        } else if (field[i] == ',') {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += field[i];
        }
    }
    out.push_back(cur);
    return out;
}

std::vector<std::string> splitLines(const std::string& data) {
    std::vector<std::string> lines;
    std::string cur;
    for (char c : data) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}
}  // namespace

PlanStep* TaskPlan::find(const std::string& id) {
    for (auto& s : steps_)
        if (s.id == id) return &s;
    return nullptr;
}
const PlanStep* TaskPlan::find(const std::string& id) const {
    for (const auto& s : steps_)
        if (s.id == id) return &s;
    return nullptr;
}

bool TaskPlan::addStep(PlanStep step) {
    if (step.id.empty() || find(step.id) || steps_.size() >= kMaxSteps)
        return false;
    step.state = StepState::Pending;
    step.attempts = 0;
    step.maxRetries = std::clamp(step.maxRetries, 0, 10);
    // Dedupe deps, keep order.
    std::vector<std::string> deps;
    for (const auto& d : step.deps)
        if (!d.empty() &&
            std::find(deps.begin(), deps.end(), d) == deps.end())
            deps.push_back(d);
    step.deps = deps;
    steps_.push_back(std::move(step));
    return true;
}

std::vector<std::string> TaskPlan::validate() const {
    std::vector<std::string> problems;
    for (const auto& s : steps_) {
        for (const auto& d : s.deps) {
            if (d == s.id)
                problems.push_back("step '" + s.id + "' depends on itself");
            else if (!find(d))
                problems.push_back("step '" + s.id +
                                   "' depends on unknown '" + d + "'");
        }
    }
    // Cycle detection (iterative DFS colouring over known deps).
    std::map<std::string, int> colour;  // 0 white, 1 grey, 2 black
    std::function<bool(const std::string&)> visit =
        [&](const std::string& id) -> bool {
        colour[id] = 1;
        const PlanStep* s = find(id);
        if (s) {
            for (const auto& d : s->deps) {
                if (!find(d) || d == id) continue;
                if (colour[d] == 1) return true;
                if (colour[d] == 0 && visit(d)) return true;
            }
        }
        colour[id] = 2;
        return false;
    };
    for (const auto& s : steps_) {
        if (colour[s.id] == 0 && visit(s.id)) {
            problems.push_back("dependency cycle involving '" + s.id + "'");
            break;
        }
    }
    return problems;
}

std::optional<PlanStep> TaskPlan::step(const std::string& id) const {
    const PlanStep* s = find(id);
    if (!s) return std::nullopt;
    return *s;
}

bool TaskPlan::depsSatisfied(const PlanStep& s) const {
    for (const auto& d : s.deps) {
        const PlanStep* dep = find(d);
        if (!dep) return false;
        if (dep->state != StepState::Done &&
            dep->state != StepState::Skipped)
            return false;
    }
    return true;
}

void TaskPlan::refreshBlocked() {
    // A Pending/Ready step is Blocked when any transitive dep Failed or
    // is itself Blocked. Iterate to a fixed point (bounded by step count).
    for (std::size_t pass = 0; pass < steps_.size(); ++pass) {
        bool changed = false;
        for (auto& s : steps_) {
            if (s.state != StepState::Pending &&
                s.state != StepState::Ready)
                continue;
            for (const auto& d : s.deps) {
                const PlanStep* dep = find(d);
                if (dep && (dep->state == StepState::Failed ||
                            dep->state == StepState::Blocked)) {
                    s.state = StepState::Blocked;
                    changed = true;
                    break;
                }
            }
        }
        if (!changed) break;
    }
}

std::vector<std::string> TaskPlan::readySteps() {
    refreshBlocked();
    std::vector<std::string> out;
    for (auto& s : steps_) {
        if ((s.state == StepState::Pending ||
             s.state == StepState::Ready) &&
            depsSatisfied(s)) {
            s.state = StepState::Ready;
            out.push_back(s.id);
        }
    }
    return out;
}

bool TaskPlan::start(const std::string& id) {
    PlanStep* s = find(id);
    if (!s) return false;
    refreshBlocked();
    if (s->state == StepState::Pending && depsSatisfied(*s))
        s->state = StepState::Ready;
    if (s->state != StepState::Ready) return false;
    s->state = StepState::Running;
    ++s->attempts;
    return true;
}

bool TaskPlan::complete(const std::string& id) {
    PlanStep* s = find(id);
    if (!s || s->state != StepState::Running) return false;
    s->state = StepState::Done;
    return true;
}

bool TaskPlan::fail(const std::string& id) {
    PlanStep* s = find(id);
    if (!s || s->state != StepState::Running) return false;
    if (s->attempts <= s->maxRetries) {
        s->state = StepState::Ready;  // retry budget remains
    } else {
        s->state = StepState::Failed;
        refreshBlocked();
    }
    return true;
}

bool TaskPlan::skip(const std::string& id) {
    PlanStep* s = find(id);
    if (!s) return false;
    if (s->state != StepState::Pending && s->state != StepState::Ready)
        return false;
    s->state = StepState::Skipped;
    return true;
}

std::size_t TaskPlan::resetFailed() {
    std::size_t n = 0;
    for (auto& s : steps_) {
        if (s.state == StepState::Failed ||
            s.state == StepState::Blocked) {
            s.state = StepState::Pending;
            s.attempts = 0;
            ++n;
        }
    }
    return n;
}

double TaskPlan::progress() const {
    if (steps_.empty()) return 1.0;
    std::size_t done = 0;
    for (const auto& s : steps_)
        if (s.state == StepState::Done || s.state == StepState::Skipped)
            ++done;
    return static_cast<double>(done) / static_cast<double>(steps_.size());
}

bool TaskPlan::isComplete() const {
    if (steps_.empty()) return false;
    for (const auto& s : steps_)
        if (s.state != StepState::Done && s.state != StepState::Skipped)
            return false;
    return true;
}

bool TaskPlan::hasFailure() const {
    for (const auto& s : steps_)
        if (s.state == StepState::Failed || s.state == StepState::Blocked)
            return true;
    return false;
}

std::vector<std::string> TaskPlan::rollbackOrder() const {
    // Topological order (deps first) over Done steps, then reversed so
    // dependents roll back before the steps they built on. Irreversible
    // Done steps are excluded (caller must surface them separately).
    std::vector<std::string> topo;
    std::set<std::string> seen;
    std::function<void(const std::string&)> visit =
        [&](const std::string& id) {
            if (!seen.insert(id).second) return;
            const PlanStep* s = find(id);
            if (!s) return;
            for (const auto& d : s->deps) visit(d);
            if (s->state == StepState::Done && s->reversible)
                topo.push_back(id);
        };
    for (const auto& s : steps_) visit(s.id);
    std::reverse(topo.begin(), topo.end());
    return topo;
}

std::string TaskPlan::serialize() const {
    std::string body = "lumen-plan5\t1\n";
    for (const auto& s : steps_) {
        body += escapeField(s.id) + "\t" + escapeField(s.title) + "\t";
        for (std::size_t i = 0; i < s.deps.size(); ++i) {
            if (i) body += ",";
            body += escapeField(s.deps[i]);
        }
        body += "\t";
        body += s.reversible ? "1" : "0";
        body += "\t" + std::to_string(s.maxRetries) + "\t" +
                stepStateName(s.state) + "\t" +
                std::to_string(s.attempts) + "\n";
    }
    char buf[32];
    std::snprintf(buf, sizeof buf, "checksum\t%016llx\n",
                  (unsigned long long)fnv1a64(body));
    return body + buf;
}

std::optional<TaskPlan> TaskPlan::deserialize(const std::string& data,
                                              std::string* error) {
    auto lines = splitLines(data);
    if (lines.size() < 2 || lines.back().rfind("checksum\t", 0) != 0) {
        if (error) *error = "missing checksum";
        return std::nullopt;
    }
    std::string body;
    for (std::size_t i = 0; i + 1 < lines.size(); ++i) body += lines[i] + "\n";
    char buf[32];
    std::snprintf(buf, sizeof buf, "checksum\t%016llx",
                  (unsigned long long)fnv1a64(body));
    if (lines.back() != buf) {
        if (error) *error = "checksum mismatch";
        return std::nullopt;
    }
    if (lines[0] != "lumen-plan5\t1") {
        if (error) *error = "bad header";
        return std::nullopt;
    }
    TaskPlan out;
    for (std::size_t i = 1; i + 1 < lines.size(); ++i) {
        auto f = splitTabs(lines[i]);
        if (f.size() != 7) {
            if (error) *error = "malformed line";
            return std::nullopt;
        }
        auto id = unescapeField(f[0]);
        auto title = unescapeField(f[1]);
        auto state = stateFromName(f[5]);
        if (!id || !title || !state || (f[3] != "0" && f[3] != "1")) {
            if (error) *error = "malformed line";
            return std::nullopt;
        }
        PlanStep s;
        s.id = *id;
        s.title = *title;
        for (const auto& d : splitEscapedCommas(f[2])) {
            auto dep = unescapeField(d);
            if (!dep) {
                if (error) *error = "malformed dep";
                return std::nullopt;
            }
            s.deps.push_back(*dep);
        }
        s.reversible = f[3] == "1";
        try {
            s.maxRetries = std::stoi(f[4]);
            s.attempts = std::stoi(f[6]);
        } catch (...) {
            if (error) *error = "malformed number";
            return std::nullopt;
        }
        if (!out.addStep(s)) {
            if (error) *error = "duplicate or empty step id";
            return std::nullopt;
        }
        PlanStep* stored = out.find(s.id);
        stored->state = *state;
        stored->attempts = s.attempts;
    }
    return out;
}

}  // namespace lumen::converse5
