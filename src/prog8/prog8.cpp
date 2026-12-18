// LUMEN prog8 implementation. See include/lumen/prog8/prog8.hpp.
#include "lumen/prog8/prog8.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <numeric>
#include <sstream>

namespace lumen::prog8 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
bool finite(double v) { return std::isfinite(v); }
double clampNonNeg(double v, double cap = 3600.0) {
    if (!finite(v) || v < 0.0) return 0.0;
    return std::min(v, cap);
}
std::string fmtNum(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", v);
    return buf;
}
ValueMap sanitiseValues(const ValueMap& in) {
    ValueMap out;
    for (const auto& [id, attrs] : in) {
        if (!prog2::validFixture(id)) continue;
        for (const auto& [attr, value] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (!name.empty()) out[id][name] = prog2::clamp01(value);
        }
    }
    return out;
}
std::size_t countValues(const ValueMap& values) {
    std::size_t n = 0;
    for (const auto& [id, attrs] : values) n += attrs.size();
    return n;
}
std::vector<FixtureId> dedupeFixtures(std::vector<FixtureId> ids) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    for (FixtureId id : ids)
        if (prog2::validFixture(id) && seen.insert(id).second)
            out.push_back(id);
    return out;
}
std::optional<double> lookup(const ValueMap& values, FixtureId id,
                             const std::string& attr) {
    auto fi = values.find(id);
    if (fi == values.end()) return std::nullopt;
    auto ai = fi->second.find(attr);
    if (ai == fi->second.end()) return std::nullopt;
    return ai->second;
}
template <typename Map>
std::optional<int> nextFree(const Map& map, int from) {
    for (int id = std::max(from, 1); id < std::numeric_limits<int>::max();
         ++id)
        if (map.count(id) == 0) return id;
    return std::nullopt;
}

// Deterministic splitmix64 stream (platform-independent output).
struct Rng {
    std::uint64_t state;
    explicit Rng(std::uint64_t seed) : state(seed) {}
    std::uint64_t next() {
        state += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    double uniform() {  // [0,1)
        return static_cast<double>(next() >> 11) *
               (1.0 / 9007199254740992.0);
    }
};

} // namespace

// ================================================================ chasers
std::string chaseDirectionName(ChaseDirection d) {
    switch (d) {
        case ChaseDirection::Forward: return "forward";
        case ChaseDirection::Reverse: return "reverse";
        case ChaseDirection::Bounce: return "bounce";
    }
    return "forward";
}
std::optional<ChaseDirection> chaseDirectionFromName(
    const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "forward") return ChaseDirection::Forward;
    if (n == "reverse") return ChaseDirection::Reverse;
    if (n == "bounce") return ChaseDirection::Bounce;
    return std::nullopt;
}
std::string chaseEndName(ChaseEnd e) {
    switch (e) {
        case ChaseEnd::HoldLast: return "hold";
        case ChaseEnd::Blackout: return "blackout";
        case ChaseEnd::Release: return "release";
    }
    return "hold";
}
std::optional<ChaseEnd> chaseEndFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "hold" || n == "holdlast" || n == "hold_last")
        return ChaseEnd::HoldLast;
    if (n == "blackout") return ChaseEnd::Blackout;
    if (n == "release") return ChaseEnd::Release;
    return std::nullopt;
}

std::size_t ChaseStep::valueCount() const { return countValues(values); }

std::vector<std::size_t> Chaser::playOrder() const {
    std::vector<std::size_t> enabled;
    for (std::size_t i = 0; i < steps.size(); ++i)
        if (steps[i].enabled) enabled.push_back(i);
    if (direction == ChaseDirection::Reverse)
        std::reverse(enabled.begin(), enabled.end());
    else if (direction == ChaseDirection::Bounce && enabled.size() > 2) {
        std::vector<std::size_t> order = enabled;
        for (std::size_t i = enabled.size() - 2; i >= 1; --i) {
            order.push_back(enabled[i]);
            if (i == 1) break;
        }
        return order;
    }
    return enabled;
}
double Chaser::fadeSeconds(const ChaseStep& step) const {
    double fade = clampNonNeg(step.fade);
    if (!beatTimed) return fade;
    double rate = finite(bpm) && bpm > 0.0 ? bpm : 120.0;
    return fade * 60.0 / rate;
}
double Chaser::stepSeconds(const ChaseStep& step) const {
    double hold = clampNonNeg(step.hold);
    if (beatTimed) {
        double rate = finite(bpm) && bpm > 0.0 ? bpm : 120.0;
        hold = hold * 60.0 / rate;
    }
    return fadeSeconds(step) + hold;
}
double Chaser::cycleDuration() const {
    double total = 0.0;
    for (std::size_t i : playOrder()) total += stepSeconds(steps[i]);
    return total;
}

ChaseSample Chaser::sampleAt(double timeSeconds) const {
    ChaseSample sample;
    std::vector<std::size_t> order = playOrder();
    if (order.empty()) return sample;  // phase Empty
    double t = finite(timeSeconds) && timeSeconds > 0.0 ? timeSeconds : 0.0;
    double cycle = cycleDuration();
    std::size_t lastIdx = order.back();
    if (cycle <= 0.0) {  // all steps zero-length: hold the last picture
        sample.values = sanitiseValues(steps[lastIdx].values);
        sample.stepIndex = static_cast<int>(lastIdx);
        sample.phase = loops > 0 ? ChasePhase::Finished : ChasePhase::Hold;
        sample.finished = loops > 0;
        sample.stepProgress = 1.0;
        return sample;
    }
    if (loops > 0 && t >= cycle * static_cast<double>(loops)) {
        sample.cycle = static_cast<std::size_t>(loops);
        sample.stepIndex = static_cast<int>(lastIdx);
        sample.phase = ChasePhase::Finished;
        sample.finished = true;
        sample.stepProgress = 1.0;
        if (endBehavior == ChaseEnd::HoldLast) {
            sample.values = sanitiseValues(steps[lastIdx].values);
        } else if (endBehavior == ChaseEnd::Blackout) {
            sample.values = sanitiseValues(steps[lastIdx].values);
            for (auto& [id, attrs] : sample.values)
                if (attrs.count("dimmer") > 0) attrs["dimmer"] = 0.0;
        }  // Release: empty
        return sample;
    }
    sample.cycle = static_cast<std::size_t>(t / cycle);
    double tc = t - static_cast<double>(sample.cycle) * cycle;
    double acc = 0.0;
    for (std::size_t pos = 0; pos < order.size(); ++pos) {
        const ChaseStep& step = steps[order[pos]];
        double dur = stepSeconds(step);
        if (tc < acc + dur || pos + 1 == order.size()) {
            double local = std::max(0.0, tc - acc);
            double fade = fadeSeconds(step);
            sample.stepIndex = static_cast<int>(order[pos]);
            sample.stepProgress =
                dur > 0.0 ? std::min(1.0, local / dur) : 1.0;
            ValueMap current = sanitiseValues(step.values);
            if (fade > 0.0 && local < fade) {
                sample.phase = ChasePhase::Fade;
                ValueMap previous;
                if (pos > 0)
                    previous = sanitiseValues(steps[order[pos - 1]].values);
                else if (sample.cycle > 0)
                    previous = sanitiseValues(steps[order.back()].values);
                double alpha = prog5::easeValue(easing, local / fade);
                std::set<std::pair<FixtureId, std::string>> keys;
                for (const auto& [id, attrs] : previous)
                    for (const auto& [attr, v] : attrs) keys.emplace(id, attr);
                for (const auto& [id, attrs] : current)
                    for (const auto& [attr, v] : attrs) keys.emplace(id, attr);
                for (const auto& [id, attr] : keys) {
                    double from = lookup(previous, id, attr).value_or(0.0);
                    double to = lookup(current, id, attr).value_or(0.0);
                    sample.values[id][attr] =
                        prog2::clamp01(from + (to - from) * alpha);
                }
            } else {
                sample.phase = ChasePhase::Hold;
                sample.values = std::move(current);
            }
            return sample;
        }
        acc += dur;
    }
    return sample;  // unreachable
}

std::vector<std::string> Chaser::validate() const {
    std::vector<std::string> problems;
    std::string who = "chaser '" + name + "': ";
    if (steps.empty()) problems.push_back(who + "has no steps");
    if (!steps.empty() && playOrder().empty())
        problems.push_back(who + "all steps are disabled");
    if (!playOrder().empty() && cycleDuration() <= 0.0)
        problems.push_back(who + "cycle duration is zero");
    if (beatTimed && (!finite(bpm) || bpm <= 0.0))
        problems.push_back(who + "beat-timed with invalid bpm");
    if (loops < 0) problems.push_back(who + "negative loop count");
    for (std::size_t i = 0; i < steps.size(); ++i)
        if (steps[i].enabled && steps[i].values.empty())
            problems.push_back(who + "step " + std::to_string(i + 1) +
                               " has no values");
    return problems;
}

namespace {
Chaser sanitiseChaser(Chaser chaser) {
    chaser.name = trim(chaser.name);
    if (!finite(chaser.bpm) || chaser.bpm <= 0.0) chaser.bpm = 120.0;
    chaser.bpm = std::min(chaser.bpm, 400.0);
    chaser.loops = std::max(0, chaser.loops);
    for (ChaseStep& step : chaser.steps) {
        step.values = sanitiseValues(step.values);
        step.fade = clampNonNeg(step.fade);
        step.hold = clampNonNeg(step.hold);
    }
    return chaser;
}
ChaseStep sanitiseStep(ChaseStep step) {
    step.values = sanitiseValues(step.values);
    step.fade = clampNonNeg(step.fade);
    step.hold = clampNonNeg(step.hold);
    return step;
}
} // namespace

bool ChaserBook::add(Chaser chaser, bool replace, bool force) {
    chaser = sanitiseChaser(std::move(chaser));
    if (chaser.id <= 0 || chaser.name.empty()) return false;
    auto existing = chasers_.find(chaser.id);
    if (existing != chasers_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
        chaser.revision = existing->second.revision + 1;
    }
    for (const auto& [id, other] : chasers_)
        if (id != chaser.id && lower(other.name) == lower(chaser.name))
            return false;
    chasers_[chaser.id] = std::move(chaser);
    return true;
}
bool ChaserBook::remove(int id, bool force) {
    auto it = chasers_.find(id);
    if (it == chasers_.end() || (it->second.locked && !force)) return false;
    chasers_.erase(it);
    return true;
}
Chaser* ChaserBook::findMut(int id) {
    auto it = chasers_.find(id);
    return it == chasers_.end() ? nullptr : &it->second;
}
const Chaser* ChaserBook::find(int id) const {
    auto it = chasers_.find(id);
    return it == chasers_.end() ? nullptr : &it->second;
}
const Chaser* ChaserBook::findByName(const std::string& name) const {
    for (const auto& [id, chaser] : chasers_)
        if (lower(chaser.name) == lower(trim(name))) return &chaser;
    return nullptr;
}
bool ChaserBook::rename(int id, std::string name) {
    Chaser* chaser = findMut(id);
    name = trim(name);
    if (chaser == nullptr || name.empty()) return false;
    for (const auto& [otherId, other] : chasers_)
        if (otherId != id && lower(other.name) == lower(name)) return false;
    chaser->name = std::move(name);
    ++chaser->revision;
    return true;
}
bool ChaserBook::setLocked(int id, bool locked) {
    Chaser* chaser = findMut(id);
    if (chaser == nullptr) return false;
    chaser->locked = locked;
    return true;
}
bool ChaserBook::appendStep(int id, ChaseStep step) {
    Chaser* chaser = findMut(id);
    if (chaser == nullptr || chaser->locked) return false;
    chaser->steps.push_back(sanitiseStep(std::move(step)));
    ++chaser->revision;
    return true;
}
bool ChaserBook::removeStep(int id, std::size_t index) {
    Chaser* chaser = findMut(id);
    if (chaser == nullptr || chaser->locked ||
        index >= chaser->steps.size())
        return false;
    chaser->steps.erase(chaser->steps.begin() +
                        static_cast<std::ptrdiff_t>(index));
    ++chaser->revision;
    return true;
}
bool ChaserBook::setStepEnabled(int id, std::size_t index, bool enabled) {
    Chaser* chaser = findMut(id);
    if (chaser == nullptr || index >= chaser->steps.size()) return false;
    chaser->steps[index].enabled = enabled;
    ++chaser->revision;
    return true;
}
bool ChaserBook::duplicate(int id, int newId, std::string name) {
    const Chaser* source = find(id);
    if (source == nullptr) return false;
    Chaser copy = *source;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    copy.revision = 0;
    return add(std::move(copy));
}
std::vector<Chaser> ChaserBook::list() const {
    std::vector<Chaser> out;
    for (const auto& [id, chaser] : chasers_) out.push_back(chaser);
    return out;
}
std::vector<Chaser> ChaserBook::search(const std::string& needle) const {
    std::string n = lower(trim(needle));
    std::vector<Chaser> out;
    for (const Chaser& chaser : list())
        if (n.empty() || lower(chaser.name).find(n) != std::string::npos ||
            lower(chaser.description).find(n) != std::string::npos)
            out.push_back(chaser);
    return out;
}
std::optional<int> ChaserBook::nextFreeId(int from) const {
    return nextFree(chasers_, from);
}
bool ChaserBook::captureStepFrom(const prog2::ProgrammerDesk& desk, int id,
                                 std::string label, double fade,
                                 double hold) {
    ChaseStep step;
    step.label = std::move(label);
    step.values = desk.activeProgrammer().activeValues();
    step.fade = fade;
    step.hold = hold;
    return appendStep(id, std::move(step));
}
std::vector<std::string> ChaserBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [id, chaser] : chasers_) {
        auto more = chaser.validate();
        problems.insert(problems.end(), more.begin(), more.end());
    }
    return problems;
}

bool ChaseRunner::load(Chaser chaser) {
    chaser_ = sanitiseChaser(std::move(chaser));
    playing_ = false;
    elapsed_ = 0.0;
    return true;
}
void ChaseRunner::unload() {
    chaser_.reset();
    playing_ = false;
    elapsed_ = 0.0;
}
void ChaseRunner::stop() {
    playing_ = false;
    elapsed_ = 0.0;
}
bool ChaseRunner::setSpeed(double speed) {
    if (!finite(speed) || speed < 0.05 || speed > 20.0) return false;
    speed_ = speed;
    return true;
}
bool ChaseRunner::seek(double timeSeconds) {
    if (!finite(timeSeconds) || timeSeconds < 0.0) return false;
    elapsed_ = timeSeconds;
    return true;
}
ChaseSample ChaseRunner::current() const {
    if (!chaser_) return {};
    return chaser_->sampleAt(elapsed_);
}
ChaseSample ChaseRunner::advance(double dtSeconds) {
    if (playing_ && finite(dtSeconds) && dtSeconds > 0.0)
        elapsed_ += dtSeconds * speed_;
    ChaseSample sample = current();
    if (sample.finished) playing_ = false;
    return sample;
}

// ============================================================ dependencies
std::string depKindName(DepKind k) {
    switch (k) {
        case DepKind::Scale: return "scale";
        case DepKind::Invert: return "invert";
        case DepKind::Gamma: return "gamma";
        case DepKind::Copy: return "copy";
        case DepKind::Gate: return "gate";
        case DepKind::Min: return "min";
        case DepKind::Max: return "max";
        case DepKind::Average: return "average";
    }
    return "scale";
}
std::optional<DepKind> depKindFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "scale") return DepKind::Scale;
    if (n == "invert") return DepKind::Invert;
    if (n == "gamma") return DepKind::Gamma;
    if (n == "copy") return DepKind::Copy;
    if (n == "gate") return DepKind::Gate;
    if (n == "min") return DepKind::Min;
    if (n == "max") return DepKind::Max;
    if (n == "average" || n == "avg") return DepKind::Average;
    return std::nullopt;
}

namespace {
DependencyRule sanitiseRule(DependencyRule rule) {
    rule.name = trim(rule.name);
    rule.fixtures = dedupeFixtures(std::move(rule.fixtures));
    rule.targetAttribute = prog2::normalizeAttr(rule.targetAttribute);
    rule.sourceAttribute = prog2::normalizeAttr(rule.sourceAttribute);
    rule.secondAttribute = prog2::normalizeAttr(rule.secondAttribute);
    rule.conditionAttribute = prog2::normalizeAttr(rule.conditionAttribute);
    if (rule.sourceFixture < 0) rule.sourceFixture = 0;
    if (!finite(rule.a)) rule.a = 1.0;
    if (!finite(rule.b)) rule.b = 0.0;
    rule.threshold = prog2::clamp01(rule.threshold);
    return rule;
}
} // namespace

bool DependencyBook::add(DependencyRule rule, bool replace) {
    rule = sanitiseRule(std::move(rule));
    if (rule.id <= 0 || rule.name.empty() || rule.targetAttribute.empty() ||
        rule.sourceAttribute.empty())
        return false;
    if (rules_.count(rule.id) > 0 && !replace) return false;
    for (const auto& [id, other] : rules_)
        if (id != rule.id && lower(other.name) == lower(rule.name))
            return false;
    rules_[rule.id] = std::move(rule);
    return true;
}
bool DependencyBook::remove(int id) { return rules_.erase(id) > 0; }
DependencyRule* DependencyBook::findMut(int id) {
    auto it = rules_.find(id);
    return it == rules_.end() ? nullptr : &it->second;
}
const DependencyRule* DependencyBook::find(int id) const {
    auto it = rules_.find(id);
    return it == rules_.end() ? nullptr : &it->second;
}
const DependencyRule* DependencyBook::findByName(
    const std::string& name) const {
    for (const auto& [id, rule] : rules_)
        if (lower(rule.name) == lower(trim(name))) return &rule;
    return nullptr;
}
bool DependencyBook::rename(int id, std::string name) {
    DependencyRule* rule = findMut(id);
    name = trim(name);
    if (rule == nullptr || name.empty()) return false;
    for (const auto& [otherId, other] : rules_)
        if (otherId != id && lower(other.name) == lower(name)) return false;
    rule->name = std::move(name);
    return true;
}
bool DependencyBook::setEnabled(int id, bool enabled) {
    DependencyRule* rule = findMut(id);
    if (rule == nullptr) return false;
    rule->enabled = enabled;
    return true;
}
bool DependencyBook::setPriority(int id, int priority) {
    DependencyRule* rule = findMut(id);
    if (rule == nullptr) return false;
    rule->priority = priority;
    return true;
}
std::vector<DependencyRule> DependencyBook::list() const {
    std::vector<DependencyRule> out;
    for (const auto& [id, rule] : rules_) out.push_back(rule);
    std::sort(out.begin(), out.end(),
              [](const DependencyRule& a, const DependencyRule& b) {
                  return a.priority != b.priority ? a.priority < b.priority
                                                  : a.id < b.id;
              });
    return out;
}
std::optional<int> DependencyBook::nextFreeId(int from) const {
    return nextFree(rules_, from);
}

DepResult DependencyBook::evaluateDetailed(const ValueMap& values) const {
    DepResult result;
    result.values = sanitiseValues(values);
    for (const DependencyRule& rule : list()) {
        if (!rule.enabled) continue;
        std::vector<FixtureId> targets = rule.fixtures;
        if (targets.empty()) {
            for (const auto& [id, attrs] : result.values) {
                FixtureId source =
                    rule.sourceFixture > 0 ? rule.sourceFixture : id;
                if (lookup(result.values, source, rule.sourceAttribute))
                    targets.push_back(id);
            }
        }
        for (FixtureId target : targets) {
            FixtureId source =
                rule.sourceFixture > 0 ? rule.sourceFixture : target;
            auto sourceValue =
                lookup(result.values, source, rule.sourceAttribute);
            if (!sourceValue) continue;
            double value = 0.0;
            bool write = true;
            switch (rule.kind) {
                case DepKind::Scale:
                    value = *sourceValue * rule.a + rule.b;
                    break;
                case DepKind::Invert: value = 1.0 - *sourceValue; break;
                case DepKind::Gamma:
                    value = rule.a > 0.0
                                ? std::pow(*sourceValue, rule.a)
                                : *sourceValue;
                    break;
                case DepKind::Copy: value = *sourceValue; break;
                case DepKind::Gate: {
                    auto condition = lookup(result.values, target,
                                            rule.conditionAttribute);
                    if (!condition) { write = false; break; }
                    value = *condition > rule.threshold ? *sourceValue
                                                        : rule.b;
                    break;
                }
                case DepKind::Min:
                case DepKind::Max:
                case DepKind::Average: {
                    auto second =
                        lookup(result.values, target, rule.secondAttribute);
                    if (!second) { write = false; break; }
                    value = rule.kind == DepKind::Min
                                ? std::min(*sourceValue, *second)
                            : rule.kind == DepKind::Max
                                ? std::max(*sourceValue, *second)
                                : (*sourceValue + *second) / 2.0;
                    break;
                }
            }
            if (!write) continue;
            value = prog2::clamp01(value);
            result.values[target][rule.targetAttribute] = value;
            result.writes[{target, rule.targetAttribute}] =
                DepWrite{rule.id, rule.name, *sourceValue, value};
        }
    }
    return result;
}

void DependencyBook::applyToResolved(ResolvedMap& resolved,
                                     const ValueMap& parked) const {
    DepResult result = evaluateDetailed(prog2::flatten(resolved));
    for (const auto& [key, write] : result.writes) {
        if (lookup(parked, key.first, key.second)) continue;  // park wins
        resolved[key.first][key.second] = prog2::ResolvedValue{
            write.result, prog2::ValueLayer::Extra,
            "dependency:" + write.ruleName};
    }
}

std::optional<std::string> DependencyBook::explain(
    const ValueMap& values, FixtureId fixture,
    const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    DepResult result = evaluateDetailed(values);
    auto it = result.writes.find({fixture, attr});
    if (it == result.writes.end()) return std::nullopt;
    const DependencyRule* rule = find(it->second.ruleId);
    std::ostringstream out;
    out << "fixture " << fixture << " " << attr << " = "
        << fmtNum(it->second.result) << " from dependency '"
        << it->second.ruleName << "'";
    if (rule != nullptr)
        out << " (" << depKindName(rule->kind) << " of "
            << rule->sourceAttribute << " = "
            << fmtNum(it->second.sourceValue) << ")";
    return out.str();
}

bool DependencyBook::hasCycle() const {
    std::map<std::string, std::set<std::string>> edges;
    for (const DependencyRule& rule : list()) {
        if (!rule.enabled) continue;
        auto addEdge = [&](const std::string& from) {
            if (!from.empty() && from != rule.targetAttribute)
                edges[from].insert(rule.targetAttribute);
        };
        addEdge(rule.sourceAttribute);
        addEdge(rule.secondAttribute);
        addEdge(rule.conditionAttribute);
    }
    std::map<std::string, int> state;  // 0 unvisited, 1 in stack, 2 done
    std::function<bool(const std::string&)> visit =
        [&](const std::string& node) -> bool {
        state[node] = 1;
        for (const std::string& next : edges[node]) {
            if (state[next] == 1) return true;
            if (state[next] == 0 && visit(next)) return true;
        }
        state[node] = 2;
        return false;
    };
    for (const auto& [node, targets] : edges)
        if (state[node] == 0 && visit(node)) return true;
    return false;
}

std::vector<std::string> DependencyBook::validate() const {
    std::vector<std::string> problems;
    for (const DependencyRule& rule : list()) {
        std::string who = "dependency '" + rule.name + "': ";
        if (rule.kind == DepKind::Gamma && rule.a <= 0.0)
            problems.push_back(who + "gamma exponent must be > 0");
        if ((rule.kind == DepKind::Min || rule.kind == DepKind::Max ||
             rule.kind == DepKind::Average) &&
            rule.secondAttribute.empty())
            problems.push_back(who + "needs a second attribute");
        if (rule.kind == DepKind::Gate && rule.conditionAttribute.empty())
            problems.push_back(who + "needs a condition attribute");
        if (rule.sourceFixture == 0 &&
            rule.sourceAttribute == rule.targetAttribute)
            problems.push_back(who + "source and target are the same "
                                     "attribute (self-reference)");
        if (rule.sourceFixture > 0 &&
            std::find(rule.fixtures.begin(), rule.fixtures.end(),
                      rule.sourceFixture) != rule.fixtures.end() &&
            rule.sourceAttribute == rule.targetAttribute)
            problems.push_back(who + "copies a fixture onto itself");
    }
    if (hasCycle())
        problems.push_back("dependency rules form a cycle over the "
                           "attribute graph");
    return problems;
}

// ============================================================== references
ReferenceIndex ReferenceIndex::build(const prog7::Prog7Desk& desk,
                                     const ChaserBook* chasers,
                                     const DependencyBook* dependencies) {
    ReferenceIndex index;
    auto addValues = [](Site& site, const ValueMap& values) {
        for (const auto& [id, attrs] : values) {
            site.fixtures.insert(id);
            site.perFixture[id] += attrs.size();
            site.valueCount += attrs.size();
            for (const auto& [attr, value] : attrs)
                site.attributes.insert(prog2::normalizeAttr(attr));
        }
    };
    const prog6::Prog6Desk& prog6 = desk.prog6;

    for (const prog6::Cue& cue : prog6.cues.list()) {
        index.allCues_.push_back(cue.number);
        Site site;
        site.ref = {"cue",
                    "cue " + fmtNum(cue.number) +
                        (cue.label.empty() ? "" : " '" + cue.label + "'"),
                    std::to_string(cue.valueCount()) + " stored value(s)"};
        addValues(site, cue.values);
        for (const auto& [id, attr] : cue.releases) {
            site.fixtures.insert(id);
            site.attributes.insert(prog2::normalizeAttr(attr));
        }
        index.sites_.push_back(std::move(site));
    }
    for (const prog6::Look& look : prog6.looks.list()) {
        index.allLooks_.push_back(look.id);
        Site site;
        site.ref = {"look", "look '" + look.name + "'",
                    std::to_string(look.activeValueCount()) +
                        " active value(s)"};
        for (FixtureId id : look.state.selection.ids())
            site.fixtures.insert(id);
        for (const auto& [id, attrs] : look.state.entries) {
            site.fixtures.insert(id);
            site.perFixture[id] += attrs.size();
            site.valueCount += attrs.size();
            for (const auto& [attr, entry] : attrs)
                site.attributes.insert(prog2::normalizeAttr(attr));
        }
        index.sites_.push_back(std::move(site));
    }
    std::set<double> cueNumbers(index.allCues_.begin(), index.allCues_.end());
    std::set<int> lookIds(index.allLooks_.begin(), index.allLooks_.end());
    std::set<int> macroIds;
    for (const prog7::Macro& macro : desk.macros.list()) {
        macroIds.insert(macro.id);
        index.allMacros_.push_back(macro.id);
    }
    for (const prog7::Macro& macro : desk.macros.list()) {
        Site site;
        site.ref = {"macro", "macro '" + macro.name + "'",
                    std::to_string(macro.steps.size()) + " step(s)"};
        for (const prog7::MacroStep& step : macro.steps) {
            for (FixtureId id : step.fixtures) site.fixtures.insert(id);
            if (!step.attribute.empty())
                site.attributes.insert(prog2::normalizeAttr(step.attribute));
        }
        index.sites_.push_back(site);
        for (const prog7::MacroStep& step : macro.steps) {
            Site ref;
            ref.ref.container = "macro";
            ref.ref.object = "macro '" + macro.name + "'";
            bool isRef = true;
            switch (step.kind) {
                case prog7::MacroStepKind::ApplyCue:
                    ref.cue = step.cueNumber;
                    ref.ref.detail = "applies cue " + fmtNum(step.cueNumber);
                    if (cueNumbers.count(step.cueNumber) == 0)
                        index.dangling_.push_back(
                            ref.ref.object + " applies missing cue " +
                            fmtNum(step.cueNumber));
                    break;
                case prog7::MacroStepKind::ApplyLook:
                    ref.look = step.targetId;
                    ref.ref.detail =
                        "applies look " + std::to_string(step.targetId);
                    if (lookIds.count(step.targetId) == 0)
                        index.dangling_.push_back(
                            ref.ref.object + " applies missing look " +
                            std::to_string(step.targetId));
                    break;
                case prog7::MacroStepKind::CallMacro:
                    ref.macro = step.targetId;
                    ref.ref.detail =
                        "calls macro " + std::to_string(step.targetId);
                    if (macroIds.count(step.targetId) == 0)
                        index.dangling_.push_back(
                            ref.ref.object + " calls missing macro " +
                            std::to_string(step.targetId));
                    break;
                default: isRef = false; break;
            }
            if (isRef) index.sites_.push_back(std::move(ref));
        }
    }
    for (const prog7::TriggerEvent& event : desk.triggers.list()) {
        Site site;
        site.ref.container = "trigger";
        site.ref.object = "trigger " + std::to_string(event.id) +
                          (event.name.empty() ? "" : " '" + event.name + "'");
        switch (event.action) {
            case prog7::TriggerAction::Cue:
                site.cue = event.cueNumber;
                site.ref.detail = "fires cue " + fmtNum(event.cueNumber);
                if (cueNumbers.count(event.cueNumber) == 0)
                    index.dangling_.push_back(site.ref.object +
                                              " fires missing cue " +
                                              fmtNum(event.cueNumber));
                break;
            case prog7::TriggerAction::Look:
                site.look = event.targetId;
                site.ref.detail =
                    "fires look " + std::to_string(event.targetId);
                if (lookIds.count(event.targetId) == 0)
                    index.dangling_.push_back(site.ref.object +
                                              " fires missing look " +
                                              std::to_string(event.targetId));
                break;
            case prog7::TriggerAction::Macro:
                site.macro = event.targetId;
                site.ref.detail =
                    "fires macro " + std::to_string(event.targetId);
                if (macroIds.count(event.targetId) == 0)
                    index.dangling_.push_back(site.ref.object +
                                              " fires missing macro " +
                                              std::to_string(event.targetId));
                break;
            case prog7::TriggerAction::Blackout:
                site.ref.detail = "blackout";
                site.attributes.insert("dimmer");
                break;
        }
        index.sites_.push_back(std::move(site));
    }
    for (const prog7::RecordedSnapshot& snap : desk.recorder.list()) {
        Site site;
        site.ref = {"recorder",
                    "snapshot at " + fmtNum(snap.atSeconds) + "s" +
                        (snap.label.empty() ? "" : " '" + snap.label + "'"),
                    std::to_string(snap.activeValueCount()) +
                        " active value(s)"};
        for (FixtureId id : snap.state.selection.ids())
            site.fixtures.insert(id);
        for (const auto& [id, attrs] : snap.state.entries) {
            site.fixtures.insert(id);
            site.perFixture[id] += attrs.size();
            site.valueCount += attrs.size();
            for (const auto& [attr, entry] : attrs)
                site.attributes.insert(prog2::normalizeAttr(attr));
        }
        index.sites_.push_back(std::move(site));
    }
    if (chasers != nullptr)
        for (const Chaser& chaser : chasers->list()) {
            Site site;
            site.ref = {"chaser", "chaser '" + chaser.name + "'",
                        std::to_string(chaser.steps.size()) + " step(s)"};
            for (const ChaseStep& step : chaser.steps)
                addValues(site, step.values);
            index.sites_.push_back(std::move(site));
        }
    if (dependencies != nullptr)
        for (const DependencyRule& rule : dependencies->list()) {
            Site site;
            site.ref = {"dependency", "dependency '" + rule.name + "'",
                        depKindName(rule.kind) + " " + rule.sourceAttribute +
                            " -> " + rule.targetAttribute};
            for (FixtureId id : rule.fixtures) site.fixtures.insert(id);
            if (rule.sourceFixture > 0) site.fixtures.insert(rule.sourceFixture);
            for (const std::string& attr :
                 {rule.targetAttribute, rule.sourceAttribute,
                  rule.secondAttribute, rule.conditionAttribute})
                if (!attr.empty()) site.attributes.insert(attr);
            index.sites_.push_back(std::move(site));
        }
    for (const prog7::InterlockRule& rule : desk.interlocks.list()) {
        Site site;
        site.ref = {"interlock", "interlock '" + rule.name + "'",
                    prog7::interlockKindName(rule.kind) + " on " +
                        rule.attribute};
        for (FixtureId id : rule.fixtures) site.fixtures.insert(id);
        if (!rule.attribute.empty())
            site.attributes.insert(prog2::normalizeAttr(rule.attribute));
        if (!rule.conditionAttribute.empty())
            site.attributes.insert(
                prog2::normalizeAttr(rule.conditionAttribute));
        index.sites_.push_back(std::move(site));
    }
    const prog2::ProgrammerDesk& progDesk = prog6.prog5.prog4.prog3.desk;
    {
        Site site;
        site.ref = {"programmer",
                    progDesk.blind() ? "blind programmer" : "live programmer",
                    "active picture"};
        for (FixtureId id : progDesk.activeProgrammer().selection().ids())
            site.fixtures.insert(id);
        addValues(site, progDesk.activeProgrammer().allValues());
        index.sites_.push_back(std::move(site));
        Site park;
        park.ref = {"park", "park registry", "parked parameters"};
        addValues(park, progDesk.park.values());
        index.sites_.push_back(std::move(park));
    }
    return index;
}

std::vector<RefSite> ReferenceIndex::fixtureUses(FixtureId id) const {
    std::vector<RefSite> out;
    for (const Site& site : sites_)
        if (site.fixtures.count(id) > 0) out.push_back(site.ref);
    return out;
}
std::vector<RefSite> ReferenceIndex::attributeUses(
    const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<RefSite> out;
    for (const Site& site : sites_)
        if (site.attributes.count(attr) > 0) out.push_back(site.ref);
    return out;
}
std::vector<RefSite> ReferenceIndex::cueUses(double number) const {
    std::vector<RefSite> out;
    for (const Site& site : sites_)
        if (site.cue && std::abs(*site.cue - number) < 1e-9)
            out.push_back(site.ref);
    return out;
}
std::vector<RefSite> ReferenceIndex::lookUses(int id) const {
    std::vector<RefSite> out;
    for (const Site& site : sites_)
        if (site.look && *site.look == id) out.push_back(site.ref);
    return out;
}
std::vector<RefSite> ReferenceIndex::macroUses(int id) const {
    std::vector<RefSite> out;
    for (const Site& site : sites_)
        if (site.macro && *site.macro == id) out.push_back(site.ref);
    return out;
}
std::vector<double> ReferenceIndex::unusedCues() const {
    std::vector<double> out;
    for (double number : allCues_)
        if (cueUses(number).empty()) out.push_back(number);
    return out;
}
std::vector<int> ReferenceIndex::unusedLooks() const {
    std::vector<int> out;
    for (int id : allLooks_)
        if (lookUses(id).empty()) out.push_back(id);
    return out;
}
std::vector<int> ReferenceIndex::unusedMacros() const {
    std::vector<int> out;
    for (int id : allMacros_)
        if (macroUses(id).empty()) out.push_back(id);
    return out;
}
std::vector<std::string> ReferenceIndex::danglingReferences() const {
    return dangling_;
}
std::map<FixtureId, std::size_t> ReferenceIndex::fixtureValueCounts()
    const {
    std::map<FixtureId, std::size_t> out;
    for (const Site& site : sites_)
        for (const auto& [id, count] : site.perFixture) out[id] += count;
    return out;
}
std::map<std::string, std::size_t> ReferenceIndex::containerCounts()
    const {
    std::map<std::string, std::size_t> out;
    for (const Site& site : sites_) ++out[site.ref.container];
    return out;
}

// ============================================================ fade planner
namespace {
FadeTiming sanitiseTiming(FadeTiming timing) {
    timing.fade = clampNonNeg(timing.fade);
    timing.delay = clampNonNeg(timing.delay);
    timing.staggerPerFixture = clampNonNeg(timing.staggerPerFixture, 60.0);
    std::map<std::string, double> scales, adds;
    for (const auto& [attr, scale] : timing.attributeFadeScale) {
        std::string name = prog2::normalizeAttr(attr);
        if (!name.empty() && finite(scale) && scale >= 0.0)
            scales[name] = std::min(scale, 100.0);
    }
    for (const auto& [attr, add] : timing.attributeDelayAdd) {
        std::string name = prog2::normalizeAttr(attr);
        if (!name.empty() && finite(add)) adds[name] = clampNonNeg(add);
    }
    timing.attributeFadeScale = std::move(scales);
    timing.attributeDelayAdd = std::move(adds);
    return timing;
}
} // namespace

FadePlan::FadePlan(ValueMap from, ValueMap to, FadeTiming timing,
                   std::vector<FixtureId> order)
    : from_(sanitiseValues(from)),
      to_(sanitiseValues(to)),
      timing_(sanitiseTiming(std::move(timing))) {
    std::set<FixtureId> fixtures;
    for (const auto& [id, attrs] : from_) fixtures.insert(id);
    for (const auto& [id, attrs] : to_) fixtures.insert(id);
    order_ = dedupeFixtures(std::move(order));
    for (FixtureId id : fixtures)
        if (std::find(order_.begin(), order_.end(), id) == order_.end())
            order_.push_back(id);
    std::map<FixtureId, std::size_t> position;
    for (std::size_t i = 0; i < order_.size(); ++i) position[order_[i]] = i;
    std::set<std::pair<FixtureId, std::string>> keys;
    for (const auto& [id, attrs] : from_)
        for (const auto& [attr, v] : attrs) keys.emplace(id, attr);
    for (const auto& [id, attrs] : to_)
        for (const auto& [attr, v] : attrs) keys.emplace(id, attr);
    for (const auto& [id, attr] : keys) {
        std::size_t pos = position[id];
        if (timing_.staggerReverse && !order_.empty())
            pos = order_.size() - 1 - pos;
        double delay = timing_.delay +
                       timing_.staggerPerFixture * static_cast<double>(pos);
        auto add = timing_.attributeDelayAdd.find(attr);
        if (add != timing_.attributeDelayAdd.end()) delay += add->second;
        double fade = timing_.fade;
        auto scale = timing_.attributeFadeScale.find(attr);
        if (scale != timing_.attributeFadeScale.end()) fade *= scale->second;
        windows_[{id, attr}] = KeyTiming{delay, delay + fade};
    }
}

FadePlan FadePlan::fromEntries(const ValueMap& from, const EntryMap& entries,
                               FadeTiming timing,
                               std::vector<FixtureId> order) {
    ValueMap to;
    std::map<std::pair<FixtureId, std::string>, KeyTiming> overrides;
    for (const auto& [id, attrs] : entries) {
        if (!prog2::validFixture(id)) continue;
        for (const auto& [attr, entry] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (name.empty() || !entry.active) continue;
            to[id][name] = prog2::clamp01(entry.value);
            double delay = clampNonNeg(entry.delay);
            overrides[{id, name}] =
                KeyTiming{delay, delay + clampNonNeg(entry.fade)};
        }
    }
    FadePlan plan(from, to, std::move(timing), std::move(order));
    // Entry timing replaces the base window; stagger/attribute
    // adjustments already folded into plan windows are re-derived as
    // the difference from the plain timing, then re-applied.
    for (const auto& [key, window] : overrides) {
        auto it = plan.windows_.find(key);
        if (it == plan.windows_.end()) continue;
        double extraDelay = it->second.start - plan.timing_.delay;
        double fadeScale = plan.timing_.fade > 0.0
                               ? (it->second.end - it->second.start) /
                                     plan.timing_.fade
                               : 1.0;
        double start = window.start + extraDelay;
        double fade = (window.end - window.start) * fadeScale;
        it->second = KeyTiming{start, start + fade};
    }
    return plan;
}

double FadePlan::duration() const {
    double end = 0.0;
    for (const auto& [key, window] : windows_) end = std::max(end, window.end);
    return end;
}
std::optional<KeyTiming> FadePlan::keyTiming(
    FixtureId fixture, const std::string& attribute) const {
    auto it = windows_.find({fixture, prog2::normalizeAttr(attribute)});
    if (it == windows_.end()) return std::nullopt;
    return it->second;
}
ValueMap FadePlan::sample(double timeSeconds) const {
    double t = finite(timeSeconds) && timeSeconds > 0.0 ? timeSeconds : 0.0;
    ValueMap out;
    for (const auto& [key, window] : windows_) {
        auto fromValue = lookup(from_, key.first, key.second);
        auto toValue = lookup(to_, key.first, key.second);
        if (t < window.start) {
            if (fromValue) out[key.first][key.second] = *fromValue;
        } else if (t >= window.end) {
            if (toValue) out[key.first][key.second] = *toValue;
        } else {
            double alpha = prog5::easeValue(
                timing_.easing, (t - window.start) / (window.end - window.start));
            double from = fromValue.value_or(0.0);
            double to = toValue.value_or(0.0);
            out[key.first][key.second] =
                prog2::clamp01(from + (to - from) * alpha);
        }
    }
    return out;
}
double FadePlan::progress(double timeSeconds) const {
    double total = duration();
    if (total <= 0.0) return 1.0;
    double t = finite(timeSeconds) ? timeSeconds : 0.0;
    return std::clamp(t / total, 0.0, 1.0);
}
std::size_t FadePlan::inFlight(double timeSeconds) const {
    double t = finite(timeSeconds) ? timeSeconds : 0.0;
    std::size_t n = 0;
    for (const auto& [key, window] : windows_)
        if (t >= window.start && t < window.end) ++n;
    return n;
}
std::vector<std::pair<double, ValueMap>> FadePlan::frames(
    std::size_t count) const {
    double total = duration();
    if (total <= 0.0) return {{0.0, sample(0.0)}};
    count = std::clamp<std::size_t>(count, 2, 1000);
    std::vector<std::pair<double, ValueMap>> out;
    for (std::size_t i = 0; i < count; ++i) {
        double t = total * static_cast<double>(i) /
                   static_cast<double>(count - 1);
        out.emplace_back(t, sample(t));
    }
    return out;
}
FadePlan FadePlan::retarget(ValueMap newTo, double atTime,
                            std::optional<FadeTiming> timing) const {
    return FadePlan(sample(atTime), std::move(newTo),
                    timing.value_or(timing_), order_);
}

// ============================================================== generative
std::string randomDistributionName(RandomDistribution d) {
    switch (d) {
        case RandomDistribution::Uniform: return "uniform";
        case RandomDistribution::Gaussian: return "gaussian";
        case RandomDistribution::Binary: return "binary";
    }
    return "uniform";
}
std::optional<RandomDistribution> randomDistributionFromName(
    const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "uniform") return RandomDistribution::Uniform;
    if (n == "gaussian" || n == "normal") return RandomDistribution::Gaussian;
    if (n == "binary") return RandomDistribution::Binary;
    return std::nullopt;
}
std::string paletteModeName(PaletteMode m) {
    switch (m) {
        case PaletteMode::Cycle: return "cycle";
        case PaletteMode::PingPong: return "pingpong";
        case PaletteMode::SeededRandom: return "random";
    }
    return "cycle";
}
std::optional<PaletteMode> paletteModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "cycle") return PaletteMode::Cycle;
    if (n == "pingpong" || n == "ping_pong") return PaletteMode::PingPong;
    if (n == "random") return PaletteMode::SeededRandom;
    return std::nullopt;
}

namespace {
double snapTo(double value, double step) {
    if (!finite(step) || step <= 0.0) return prog2::clamp01(value);
    return prog2::clamp01(std::round(value / step) * step);
}
} // namespace

ValueMap randomValues(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute, const RandomSpec& spec) {
    ValueMap out;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return out;
    double lo = prog2::clamp01(spec.min), hi = prog2::clamp01(spec.max);
    if (lo > hi) std::swap(lo, hi);
    double probability = prog2::clamp01(spec.binaryProbability);
    Rng rng(spec.seed);
    for (FixtureId id : dedupeFixtures(fixtures)) {
        double value = lo;
        switch (spec.distribution) {
            case RandomDistribution::Uniform:
                value = lo + (hi - lo) * rng.uniform();
                break;
            case RandomDistribution::Binary:
                value = rng.uniform() < probability ? hi : lo;
                break;
            case RandomDistribution::Gaussian: {
                double u1 = std::max(rng.uniform(), 1e-12);
                double u2 = rng.uniform();
                double z = std::sqrt(-2.0 * std::log(u1)) *
                           std::cos(6.283185307179586 * u2);
                value = (lo + hi) / 2.0 + z * (hi - lo) / 6.0;
                value = std::clamp(value, lo, hi);
                break;
            }
        }
        if (spec.quantizeStep > 0.0)
            value = std::clamp(snapTo(value, spec.quantizeStep), lo, hi);
        out[id][attr] = prog2::clamp01(value);
    }
    return out;
}

ValueMap shuffleValues(const ValueMap& values, const std::string& attribute,
                       std::uint64_t seed) {
    ValueMap out = sanitiseValues(values);
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> fixtures;
    std::vector<double> pool;
    for (const auto& [id, attrs] : out) {
        auto it = attrs.find(attr);
        if (it != attrs.end()) {
            fixtures.push_back(id);
            pool.push_back(it->second);
        }
    }
    Rng rng(seed);
    for (std::size_t i = pool.size(); i > 1; --i) {
        std::size_t j = static_cast<std::size_t>(rng.next() % i);
        std::swap(pool[i - 1], pool[j]);
    }
    for (std::size_t i = 0; i < fixtures.size(); ++i)
        out[fixtures[i]][attr] = pool[i];
    return out;
}

ValueMap distributeValues(const std::vector<FixtureId>& fixtures,
                          const std::string& attribute,
                          const std::vector<double>& palette,
                          PaletteMode mode, std::uint64_t seed) {
    ValueMap out;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || palette.empty()) return out;
    std::vector<FixtureId> ids = dedupeFixtures(fixtures);
    Rng rng(seed);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        std::size_t index = 0;
        switch (mode) {
            case PaletteMode::Cycle: index = i % palette.size(); break;
            case PaletteMode::PingPong: {
                if (palette.size() == 1) { index = 0; break; }
                std::size_t period = 2 * palette.size() - 2;
                std::size_t pos = i % period;
                index = pos < palette.size() ? pos : period - pos;
                break;
            }
            case PaletteMode::SeededRandom:
                index = static_cast<std::size_t>(rng.next() % palette.size());
                break;
        }
        out[ids[i]][attr] = prog2::clamp01(palette[index]);
    }
    return out;
}

ValueMap quantizeValues(const ValueMap& values, double step,
                        const std::set<std::string>& attributes) {
    ValueMap out = sanitiseValues(values);
    if (!finite(step) || step <= 0.0) return out;
    std::set<std::string> filter;
    for (const std::string& attr : attributes)
        filter.insert(prog2::normalizeAttr(attr));
    for (auto& [id, attrs] : out)
        for (auto& [attr, value] : attrs)
            if (filter.empty() || filter.count(attr) > 0)
                value = snapTo(value, step);
    return out;
}

double toPercent(double value) {
    return std::round(prog2::clamp01(value) * 1000.0) / 10.0;
}
double fromPercent(double percent) {
    if (!finite(percent)) return 0.0;
    return prog2::clamp01(percent / 100.0);
}
int toDmx8(double value) {
    return static_cast<int>(std::lround(prog2::clamp01(value) * 255.0));
}
double fromDmx8(int dmx) {
    return static_cast<double>(std::clamp(dmx, 0, 255)) / 255.0;
}
std::pair<int, int> toDmx16(double value) {
    long total = std::lround(prog2::clamp01(value) * 65535.0);
    return {static_cast<int>(total >> 8), static_cast<int>(total & 0xff)};
}
double fromDmx16(int coarse, int fine) {
    int total = (std::clamp(coarse, 0, 255) << 8) | std::clamp(fine, 0, 255);
    return static_cast<double>(total) / 65535.0;
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog8Desk::desk() {
    return prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog8Desk::desk() const {
    return prog7.prog6.prog5.prog4.prog3.desk;
}

bool Prog8Desk::startChaser(int id) {
    const Chaser* chaser = chasers.find(id);
    if (chaser == nullptr) return false;
    runner.load(*chaser);
    runner.play();
    prog7.prog6.prog5.journal.record("chaser", "start", chaser->name,
                                     chaser->steps.size(), 0, true);
    return true;
}

EditReport Prog8Desk::applyValues(const ValueMap& values, bool merge) {
    EditReport report;
    report.blind = desk().blind();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    if (!merge) state.entries.clear();
    for (const auto& [id, attrs] : sanitiseValues(values))
        for (const auto& [attr, value] : attrs) {
            if (desk().park.isParked(id, attr)) {
                ++report.skippedParked;
                continue;
            }
            prog2::AttrEntry entry;
            auto existing = state.entries.find(id);
            if (existing != state.entries.end()) {
                auto ai = existing->second.find(attr);
                if (ai != existing->second.end()) entry = ai->second;
            }
            entry.value = value;
            entry.active = true;
            state.entries[id][attr] = entry;
            ++report.applied;
        }
    desk().activeProgrammer().restore(std::move(state));
    return report;
}

ChaseSample Prog8Desk::tickChaser(double dtSeconds, bool apply,
                                  EditReport* reportOut) {
    ChaseSample sample = runner.advance(dtSeconds);
    if (apply && runner.loaded()) {
        EditReport report = applyValues(sample.values, true);
        if (reportOut != nullptr) *reportOut = report;
    } else if (reportOut != nullptr) {
        *reportOut = EditReport{};
        reportOut->blind = desk().blind();
    }
    return sample;
}

namespace {
std::vector<FixtureId> selectionIds(const prog2::ProgrammerDesk& desk) {
    return desk.activeProgrammer().selection().ids();
}
} // namespace

EditReport Prog8Desk::randomizeSelection(const std::string& attribute,
                                         const RandomSpec& spec) {
    ValueMap values = randomValues(selectionIds(desk()), attribute, spec);
    EditReport report = applyValues(values, true);
    prog7.prog6.prog5.journal.record(
        "generative", "randomize",
        prog2::normalizeAttr(attribute) + " seed " +
            std::to_string(spec.seed),
        report.applied, report.skippedParked, true);
    return report;
}
EditReport Prog8Desk::shuffleSelection(const std::string& attribute,
                                       std::uint64_t seed) {
    std::string attr = prog2::normalizeAttr(attribute);
    ValueMap subset;
    ValueMap active = desk().activeProgrammer().activeValues();
    for (FixtureId id : selectionIds(desk()))
        if (auto value = lookup(active, id, attr)) subset[id][attr] = *value;
    EditReport report = applyValues(shuffleValues(subset, attr, seed), true);
    prog7.prog6.prog5.journal.record("generative", "shuffle", attr,
                                     report.applied, report.skippedParked,
                                     true);
    return report;
}
EditReport Prog8Desk::distributeSelection(const std::string& attribute,
                                          const std::vector<double>& palette,
                                          PaletteMode mode,
                                          std::uint64_t seed) {
    ValueMap values =
        distributeValues(selectionIds(desk()), attribute, palette, mode, seed);
    EditReport report = applyValues(values, true);
    prog7.prog6.prog5.journal.record(
        "generative", "distribute", prog2::normalizeAttr(attribute),
        report.applied, report.skippedParked, true);
    return report;
}

FadePlan Prog8Desk::fadePlanTo(const ValueMap& target,
                               const FadeTiming& timing) const {
    return FadePlan(desk().activeProgrammer().activeValues(), target, timing,
                    selectionIds(desk()));
}

std::vector<std::string> Prog8Desk::validateAll(double loopDuration) const {
    std::vector<std::string> problems = prog7.validateAll(loopDuration);
    auto append = [&](const std::vector<std::string>& more) {
        problems.insert(problems.end(), more.begin(), more.end());
    };
    append(chasers.validate());
    append(dependencies.validate());
    for (const std::string& dangling : references().danglingReferences())
        problems.push_back("reference: " + dangling);
    return problems;
}

ResolvedMap Prog8Desk::resolve(const ValueMap& base,
                               bool previewBlind) const {
    ResolvedMap resolved = prog7.prog6.resolve(base, previewBlind);
    dependencies.applyToResolved(resolved, desk().park.values());
    prog7.interlocks.applyToResolved(resolved);  // safety last
    return resolved;
}
ResolvedMap Prog8Desk::resolveRate(const ValueMap& base, double dtSeconds,
                                   bool previewBlind) {
    ResolvedMap resolved = prog7.prog6.resolve(base, previewBlind);
    dependencies.applyToResolved(resolved, desk().park.values());
    prog7.interlocks.applyToResolved(
        resolved, lastOutput_.value_or(ValueMap{}),
        lastOutput_ ? dtSeconds : 0.0);
    lastOutput_ = prog2::flatten(resolved);
    return resolved;
}

// ------------------------------------------------------------- persistence
namespace {
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<Json> array;
    std::map<std::string, Json> object;
    static Json makeBool(bool b) {
        Json j; j.type = Type::Bool; j.boolean = b; return j;
    }
    static Json makeNumber(double n) {
        Json j; j.type = Type::Number; j.number = n; return j;
    }
    static Json makeString(std::string s) {
        Json j; j.type = Type::String; j.str = std::move(s); return j;
    }
    static Json makeArray(std::vector<Json> a = {}) {
        Json j; j.type = Type::Array; j.array = std::move(a); return j;
    }
    static Json makeObject(std::map<std::string, Json> o = {}) {
        Json j; j.type = Type::Object; j.object = std::move(o); return j;
    }
    [[nodiscard]] const Json* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    [[nodiscard]] double num(double fallback = 0.0) const {
        return type == Type::Number ? number : fallback;
    }
    [[nodiscard]] int integer(int fallback = 0) const {
        return type == Type::Number ? static_cast<int>(number) : fallback;
    }
    [[nodiscard]] bool flag(bool fallback = false) const {
        return type == Type::Bool ? boolean : fallback;
    }
    [[nodiscard]] std::string text(const std::string& fallback = "") const {
        return type == Type::String ? str : fallback;
    }
};
struct JsonParser {
    std::string_view s;
    std::size_t pos = 0;
    bool ok = true;
    int depth = 0;
    void ws() {
        while (pos < s.size() &&
               std::isspace(static_cast<unsigned char>(s[pos])))
            ++pos;
    }
    bool consume(char c) {
        ws();
        if (pos < s.size() && s[pos] == c) { ++pos; return true; }
        return false;
    }
    Json parseValue() {
        if (++depth > 200) { ok = false; return {}; }
        Json out = parseInner();
        --depth;
        return out;
    }
    Json parseInner() {
        ws();
        if (pos >= s.size()) { ok = false; return {}; }
        char c = s[pos];
        if (c == '{') {
            ++pos;
            Json out = Json::makeObject();
            if (consume('}')) return out;
            while (true) {
                Json key = parseValue();
                if (!ok || key.type != Json::Type::String || !consume(':')) {
                    ok = false;
                    return {};
                }
                out.object[key.str] = parseValue();
                if (!ok) return {};
                if (consume('}')) return out;
                if (!consume(',')) { ok = false; return {}; }
            }
        }
        if (c == '[') {
            ++pos;
            Json out = Json::makeArray();
            if (consume(']')) return out;
            while (true) {
                out.array.push_back(parseValue());
                if (!ok) return {};
                if (consume(']')) return out;
                if (!consume(',')) { ok = false; return {}; }
            }
        }
        if (c == '"') {
            ++pos;
            std::string out;
            while (pos < s.size() && s[pos] != '"') {
                if (s[pos] == '\\' && pos + 1 < s.size()) {
                    char e = s[++pos];
                    switch (e) {
                        case 'n': out += '\n'; break;
                        case 't': out += '\t'; break;
                        case 'r': out += '\r'; break;
                        case 'b': out += '\b'; break;
                        case 'f': out += '\f'; break;
                        case 'u': {
                            if (pos + 4 >= s.size()) { ok = false; return {}; }
                            unsigned code = 0;
                            for (int i = 0; i < 4; ++i) {
                                char h = s[++pos];
                                code *= 16;
                                if (h >= '0' && h <= '9') code += h - '0';
                                else if (h >= 'a' && h <= 'f')
                                    code += 10 + h - 'a';
                                else if (h >= 'A' && h <= 'F')
                                    code += 10 + h - 'A';
                                else { ok = false; return {}; }
                            }
                            if (code < 0x80) {
                                out += static_cast<char>(code);
                            } else if (code < 0x800) {
                                out += static_cast<char>(0xc0 | (code >> 6));
                                out += static_cast<char>(0x80 | (code & 0x3f));
                            } else {
                                out += static_cast<char>(0xe0 | (code >> 12));
                                out +=
                                    static_cast<char>(0x80 | ((code >> 6) & 0x3f));
                                out += static_cast<char>(0x80 | (code & 0x3f));
                            }
                            break;
                        }
                        default: out += e; break;
                    }
                    ++pos;
                } else {
                    out += s[pos++];
                }
            }
            if (pos >= s.size()) { ok = false; return {}; }
            ++pos;  // closing quote
            return Json::makeString(std::move(out));
        }
        if (s.substr(pos, 4) == "true") {
            pos += 4;
            return Json::makeBool(true);
        }
        if (s.substr(pos, 5) == "false") {
            pos += 5;
            return Json::makeBool(false);
        }
        if (s.substr(pos, 4) == "null") {
            pos += 4;
            return {};
        }
        std::size_t start = pos;
        while (pos < s.size() &&
               (std::isdigit(static_cast<unsigned char>(s[pos])) ||
                s[pos] == '-' || s[pos] == '+' || s[pos] == '.' ||
                s[pos] == 'e' || s[pos] == 'E'))
            ++pos;
        if (start == pos) { ok = false; return {}; }
        try {
            return Json::makeNumber(
                std::stod(std::string(s.substr(start, pos - start))));
        } catch (...) {
            ok = false;
            return {};
        }
    }
};
std::optional<Json> parseJson(const std::string& text) {
    JsonParser parser{text};
    Json value = parser.parseValue();
    parser.ws();
    if (!parser.ok || parser.pos != text.size()) return std::nullopt;
    return value;
}
std::string escapeJson(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '\r': out += "\\r"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out + "\"";
}
std::string dumpJson(const Json& json) {
    switch (json.type) {
        case Json::Type::Null: return "null";
        case Json::Type::Bool: return json.boolean ? "true" : "false";
        case Json::Type::Number: {
            if (!finite(json.number)) return "0";
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.17g", json.number);
            return buf;
        }
        case Json::Type::String: return escapeJson(json.str);
        case Json::Type::Array: {
            std::string out = "[";
            bool first = true;
            for (const Json& item : json.array) {
                if (!first) out += ",";
                first = false;
                out += dumpJson(item);
            }
            return out + "]";
        }
        case Json::Type::Object: {
            std::string out = "{";
            bool first = true;
            for (const auto& [key, value] : json.object) {
                if (!first) out += ",";
                first = false;
                out += escapeJson(key) + ":" + dumpJson(value);
            }
            return out + "}";
        }
    }
    return "null";
}
Json valuesToJson(const ValueMap& values) {
    Json out = Json::makeObject();
    for (const auto& [id, attrs] : values) {
        Json fixture = Json::makeObject();
        for (const auto& [attr, value] : attrs)
            fixture.object[attr] = Json::makeNumber(value);
        out.object[std::to_string(id)] = std::move(fixture);
    }
    return out;
}
ValueMap valuesFromJson(const Json* json) {
    ValueMap out;
    if (json == nullptr || json->type != Json::Type::Object) return out;
    for (const auto& [idText, attrs] : json->object) {
        int id = 0;
        try { id = std::stoi(idText); } catch (...) { continue; }
        if (attrs.type != Json::Type::Object) continue;
        for (const auto& [attr, value] : attrs.object)
            if (value.type == Json::Type::Number)
                out[id][attr] = value.number;
    }
    return sanitiseValues(out);
}
Json chaserToJson(const Chaser& chaser) {
    Json steps = Json::makeArray();
    for (const ChaseStep& step : chaser.steps) {
        Json item = Json::makeObject();
        item.object["label"] = Json::makeString(step.label);
        item.object["values"] = valuesToJson(step.values);
        item.object["fade"] = Json::makeNumber(step.fade);
        item.object["hold"] = Json::makeNumber(step.hold);
        item.object["enabled"] = Json::makeBool(step.enabled);
        steps.array.push_back(std::move(item));
    }
    Json out = Json::makeObject();
    out.object["id"] = Json::makeNumber(chaser.id);
    out.object["name"] = Json::makeString(chaser.name);
    out.object["description"] = Json::makeString(chaser.description);
    out.object["locked"] = Json::makeBool(chaser.locked);
    out.object["direction"] =
        Json::makeString(chaseDirectionName(chaser.direction));
    out.object["beatTimed"] = Json::makeBool(chaser.beatTimed);
    out.object["bpm"] = Json::makeNumber(chaser.bpm);
    out.object["loops"] = Json::makeNumber(chaser.loops);
    out.object["endBehavior"] =
        Json::makeString(chaseEndName(chaser.endBehavior));
    out.object["easing"] = Json::makeString(prog5::easingName(chaser.easing));
    out.object["revision"] =
        Json::makeNumber(static_cast<double>(chaser.revision));
    out.object["steps"] = std::move(steps);
    return out;
}
std::optional<Chaser> chaserFromJson(const Json& json) {
    if (json.type != Json::Type::Object) return std::nullopt;
    Chaser chaser;
    chaser.id = json.find("id") ? json.find("id")->integer() : 0;
    chaser.name = json.find("name") ? json.find("name")->text() : "";
    chaser.description =
        json.find("description") ? json.find("description")->text() : "";
    chaser.locked = json.find("locked") && json.find("locked")->flag();
    if (const Json* v = json.find("direction"))
        chaser.direction =
            chaseDirectionFromName(v->text()).value_or(ChaseDirection::Forward);
    chaser.beatTimed =
        json.find("beatTimed") && json.find("beatTimed")->flag();
    chaser.bpm = json.find("bpm") ? json.find("bpm")->num(120.0) : 120.0;
    chaser.loops = json.find("loops") ? json.find("loops")->integer() : 0;
    if (const Json* v = json.find("endBehavior"))
        chaser.endBehavior =
            chaseEndFromName(v->text()).value_or(ChaseEnd::HoldLast);
    if (const Json* v = json.find("easing"))
        chaser.easing =
            prog5::easingFromName(v->text()).value_or(Easing::Linear);
    chaser.revision = static_cast<std::uint64_t>(
        json.find("revision") ? json.find("revision")->num() : 0.0);
    if (const Json* steps = json.find("steps");
        steps != nullptr && steps->type == Json::Type::Array)
        for (const Json& item : steps->array) {
            ChaseStep step;
            step.label = item.find("label") ? item.find("label")->text() : "";
            step.values = valuesFromJson(item.find("values"));
            step.fade = item.find("fade") ? item.find("fade")->num() : 0.0;
            step.hold = item.find("hold") ? item.find("hold")->num(1.0) : 1.0;
            step.enabled = !item.find("enabled") ||
                           item.find("enabled")->flag(true);
            chaser.steps.push_back(std::move(step));
        }
    return sanitiseChaser(std::move(chaser));
}
Json ruleToJson(const DependencyRule& rule) {
    Json fixtures = Json::makeArray();
    for (FixtureId id : rule.fixtures)
        fixtures.array.push_back(Json::makeNumber(id));
    Json out = Json::makeObject();
    out.object["id"] = Json::makeNumber(rule.id);
    out.object["name"] = Json::makeString(rule.name);
    out.object["enabled"] = Json::makeBool(rule.enabled);
    out.object["priority"] = Json::makeNumber(rule.priority);
    out.object["fixtures"] = std::move(fixtures);
    out.object["kind"] = Json::makeString(depKindName(rule.kind));
    out.object["targetAttribute"] = Json::makeString(rule.targetAttribute);
    out.object["sourceAttribute"] = Json::makeString(rule.sourceAttribute);
    out.object["sourceFixture"] = Json::makeNumber(rule.sourceFixture);
    out.object["secondAttribute"] = Json::makeString(rule.secondAttribute);
    out.object["conditionAttribute"] =
        Json::makeString(rule.conditionAttribute);
    out.object["a"] = Json::makeNumber(rule.a);
    out.object["b"] = Json::makeNumber(rule.b);
    out.object["threshold"] = Json::makeNumber(rule.threshold);
    out.object["notes"] = Json::makeString(rule.notes);
    return out;
}
std::optional<DependencyRule> ruleFromJson(const Json& json) {
    if (json.type != Json::Type::Object) return std::nullopt;
    DependencyRule rule;
    rule.id = json.find("id") ? json.find("id")->integer() : 0;
    rule.name = json.find("name") ? json.find("name")->text() : "";
    rule.enabled = !json.find("enabled") || json.find("enabled")->flag(true);
    rule.priority =
        json.find("priority") ? json.find("priority")->integer() : 0;
    if (const Json* fixtures = json.find("fixtures");
        fixtures != nullptr && fixtures->type == Json::Type::Array)
        for (const Json& item : fixtures->array)
            rule.fixtures.push_back(item.integer());
    if (const Json* v = json.find("kind"))
        rule.kind = depKindFromName(v->text()).value_or(DepKind::Scale);
    rule.targetAttribute =
        json.find("targetAttribute") ? json.find("targetAttribute")->text() : "";
    rule.sourceAttribute =
        json.find("sourceAttribute") ? json.find("sourceAttribute")->text() : "";
    rule.sourceFixture =
        json.find("sourceFixture") ? json.find("sourceFixture")->integer() : 0;
    rule.secondAttribute =
        json.find("secondAttribute") ? json.find("secondAttribute")->text() : "";
    rule.conditionAttribute = json.find("conditionAttribute")
                                  ? json.find("conditionAttribute")->text()
                                  : "";
    rule.a = json.find("a") ? json.find("a")->num(1.0) : 1.0;
    rule.b = json.find("b") ? json.find("b")->num() : 0.0;
    rule.threshold =
        json.find("threshold") ? json.find("threshold")->num() : 0.0;
    rule.notes = json.find("notes") ? json.find("notes")->text() : "";
    return sanitiseRule(std::move(rule));
}
} // namespace

std::string Prog8Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(8);
    if (auto prog7Json = parseJson(prog7.toJson()))
        root.object["prog7"] = std::move(*prog7Json);
    Json chaserArray = Json::makeArray();
    for (const Chaser& chaser : chasers.list())
        chaserArray.array.push_back(chaserToJson(chaser));
    root.object["chasers"] = std::move(chaserArray);
    Json ruleArray = Json::makeArray();
    for (const DependencyRule& rule : dependencies.list())
        ruleArray.array.push_back(ruleToJson(rule));
    root.object["dependencies"] = std::move(ruleArray);
    if (runner.loaded()) {
        Json runnerJson = Json::makeObject();
        runnerJson.object["chaser"] = chaserToJson(*runner.chaser());
        runnerJson.object["elapsed"] = Json::makeNumber(runner.elapsed());
        runnerJson.object["playing"] = Json::makeBool(runner.playing());
        runnerJson.object["speed"] = Json::makeNumber(runner.speed());
        root.object["runner"] = std::move(runnerJson);
    }
    return dumpJson(root);
}

bool Prog8Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error != nullptr) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog8: malformed JSON");
    const Json* prog7Json = root->find("prog7");
    if (prog7Json == nullptr) return fail("prog8: missing prog7 section");
    Prog8Desk next;
    std::string prog7Error;
    if (!next.prog7.fromJson(dumpJson(*prog7Json), &prog7Error))
        return fail("prog8: " + prog7Error);
    if (const Json* array = root->find("chasers")) {
        if (array->type != Json::Type::Array)
            return fail("prog8: chasers is not an array");
        for (const Json& item : array->array) {
            auto chaser = chaserFromJson(item);
            if (!chaser || !next.chasers.add(*chaser, false, true))
                return fail("prog8: invalid or duplicate chaser");
        }
    }
    if (const Json* array = root->find("dependencies")) {
        if (array->type != Json::Type::Array)
            return fail("prog8: dependencies is not an array");
        for (const Json& item : array->array) {
            auto rule = ruleFromJson(item);
            if (!rule || !next.dependencies.add(*rule))
                return fail("prog8: invalid or duplicate dependency rule");
        }
    }
    if (const Json* runnerJson = root->find("runner")) {
        const Json* chaserJson = runnerJson->find("chaser");
        auto chaser = chaserJson ? chaserFromJson(*chaserJson) : std::nullopt;
        if (!chaser) return fail("prog8: invalid runner chaser");
        next.runner.load(*chaser);
        double speed = runnerJson->find("speed")
                           ? runnerJson->find("speed")->num(1.0)
                           : 1.0;
        next.runner.setSpeed(speed);
        double elapsed = runnerJson->find("elapsed")
                             ? runnerJson->find("elapsed")->num()
                             : 0.0;
        if (!next.runner.seek(elapsed))
            return fail("prog8: invalid runner elapsed");
        if (runnerJson->find("playing") &&
            runnerJson->find("playing")->flag())
            next.runner.play();
    }
    *this = std::move(next);
    if (error != nullptr) error->clear();
    return true;
}

} // namespace lumen::prog8
