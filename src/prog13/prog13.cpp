// LUMEN prog13 implementation. See include/lumen/prog13/prog13.hpp.
#include "lumen/prog13/prog13.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>

namespace lumen::prog13 {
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
double clampOffset(double v) {
    if (!finite(v)) return 0.0;
    return std::max(-1.0, std::min(1.0, v));
}
bool containsText(const std::string& haystack, const std::string& needle) {
    return needle.empty() ||
           lower(haystack).find(lower(needle)) != std::string::npos;
}
template <typename Map>
std::optional<int> nextFree(const Map& map, int from) {
    for (int id = std::max(from, 1); id < std::numeric_limits<int>::max();
         ++id)
        if (map.count(id) == 0) return id;
    return std::nullopt;
}
bool nameTaken(const std::vector<std::string>& names, const std::string& name,
               const std::string& exceptLower = "") {
    std::string wanted = lower(trim(name));
    if (wanted.empty()) return true;
    for (const std::string& existing : names)
        if (lower(existing) == wanted && wanted != exceptLower) return true;
    return false;
}
std::string fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4g", v);
    return buf;
}
EditReport13 fromReport12(const prog12::EditReport12& r) {
    EditReport13 out;
    out.applied = r.applied;
    out.skippedParked = r.skippedParked;
    out.skippedLocked = r.skippedLocked;
    out.skippedDenied = r.skippedDenied;
    out.skippedOther = r.skippedOther;
    out.removed = r.removed;
    out.shaped = r.shaped;
    out.blind = r.blind;
    return out;
}

} // namespace

// ===================================================== relative layer
std::vector<std::string> RelativeOffset::validate() const {
    std::vector<std::string> problems;
    if (!prog2::validFixture(fixture))
        problems.push_back("relative offset with invalid fixture");
    if (prog2::normalizeAttr(attribute).empty())
        problems.push_back("relative offset with empty attribute");
    if (!finite(offset) || offset < -1.0 || offset > 1.0)
        problems.push_back("relative offset outside -1..1");
    return problems;
}

bool RelativeBook::set(FixtureId fixture, const std::string& attribute,
                       double offset) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (!prog2::validFixture(fixture) || attr.empty() || !finite(offset))
        return false;
    double clamped = clampOffset(offset);
    if (std::abs(clamped) < 1e-12) {
        offsets_.erase({fixture, attr});
        return true;
    }
    offsets_[{fixture, attr}] = clamped;
    return true;
}
bool RelativeBook::nudge(FixtureId fixture, const std::string& attribute,
                         double delta) {
    if (!finite(delta)) return false;
    return set(fixture, attribute, offsetFor(fixture, attribute) + delta);
}
bool RelativeBook::remove(FixtureId fixture, const std::string& attribute) {
    return offsets_.erase({fixture, prog2::normalizeAttr(attribute)}) > 0;
}
std::size_t RelativeBook::clearFixture(FixtureId fixture) {
    std::size_t removed = 0;
    for (auto it = offsets_.begin(); it != offsets_.end();)
        if (it->first.first == fixture) {
            it = offsets_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    return removed;
}
std::size_t RelativeBook::clearAttribute(const std::string& attribute) {
    std::string attr = prog2::normalizeAttr(attribute);
    std::size_t removed = 0;
    for (auto it = offsets_.begin(); it != offsets_.end();)
        if (it->first.second == attr) {
            it = offsets_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    return removed;
}
void RelativeBook::invert() {
    for (auto& [key, offset] : offsets_) offset = -offset;
}
std::size_t RelativeBook::scaleAll(double factor) {
    if (!finite(factor)) return 0;
    std::size_t changed = 0;
    for (auto it = offsets_.begin(); it != offsets_.end();) {
        double scaled = clampOffset(it->second * factor);
        if (std::abs(scaled) < 1e-12) {
            it = offsets_.erase(it);
            ++changed;
        } else {
            if (scaled != it->second) ++changed;
            it->second = scaled;
            ++it;
        }
    }
    return changed;
}
bool RelativeBook::setMasterScale(double scale) {
    if (!finite(scale)) return false;
    masterScale = std::max(0.0, std::min(2.0, scale));
    return true;
}
double RelativeBook::offsetFor(FixtureId fixture,
                               const std::string& attribute) const {
    auto it = offsets_.find({fixture, prog2::normalizeAttr(attribute)});
    return it == offsets_.end() ? 0.0 : it->second;
}
double RelativeBook::deltaFor(FixtureId fixture,
                              const std::string& attribute) const {
    return enabled ? offsetFor(fixture, attribute) * masterScale : 0.0;
}
std::vector<RelativeOffset> RelativeBook::list() const {
    std::vector<RelativeOffset> out;
    for (const auto& [key, offset] : offsets_)
        out.push_back({key.first, key.second, offset});
    return out;
}
std::vector<RelativeOffset> RelativeBook::search(
    const std::string& needle) const {
    std::vector<RelativeOffset> out;
    for (const RelativeOffset& o : list())
        if (containsText(o.attribute, needle) ||
            containsText(std::to_string(o.fixture), needle))
            out.push_back(o);
    return out;
}
std::set<FixtureId> RelativeBook::fixtures() const {
    std::set<FixtureId> out;
    for (const auto& [key, offset] : offsets_) out.insert(key.first);
    return out;
}
std::vector<std::string> RelativeBook::validate() const {
    std::vector<std::string> problems;
    if (!finite(masterScale) || masterScale < 0.0 || masterScale > 2.0)
        problems.push_back("relative master scale outside 0..2");
    for (const RelativeOffset& o : list())
        for (const std::string& p : o.validate()) problems.push_back(p);
    return problems;
}
RelativeReport RelativeBook::applyTo(const ValueMap& base,
                                     bool createMissing) const {
    RelativeReport report;
    report.values = base;
    if (!enabled) return report;
    for (const auto& [key, offset] : offsets_) {
        double delta = offset * masterScale;
        if (std::abs(delta) < 1e-12) continue;
        auto fixture = report.values.find(key.first);
        bool present = fixture != report.values.end() &&
                       fixture->second.count(key.second) > 0;
        if (!present && !createMissing) {
            ++report.missing;
            continue;
        }
        double before = present ? fixture->second.at(key.second) : 0.0;
        double raw = prog2::clamp01(before) + delta;
        double after = prog2::clamp01(raw);
        if (std::abs(raw - after) > 1e-12) ++report.clamped;
        if (!present) ++report.created;
        report.values[key.first][key.second] = after;
        ++report.applied;
    }
    return report;
}
std::size_t RelativeBook::captureFrom(const ValueMap& base,
                                      const ValueMap& target,
                                      double epsilon) {
    double eps = finite(epsilon) && epsilon > 0.0 ? epsilon : 1e-9;
    std::size_t stored = 0;
    for (const auto& [fixture, attrs] : target) {
        if (!prog2::validFixture(fixture)) continue;
        for (const auto& [attr, value] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (name.empty() || !finite(value)) continue;
            double baseValue = 0.0;
            auto bf = base.find(fixture);
            if (bf != base.end() && bf->second.count(name))
                baseValue = prog2::clamp01(bf->second.at(name));
            double delta = prog2::clamp01(value) - baseValue;
            if (std::abs(delta) <= eps) {
                offsets_.erase({fixture, name});
            } else if (set(fixture, name, delta)) {
                ++stored;
            }
        }
    }
    return stored;
}
void RelativeBook::setAll(
    std::map<std::pair<FixtureId, std::string>, double> all) {
    offsets_.clear();
    for (const auto& [key, offset] : all) set(key.first, key.second, offset);
}

// =========================================================== cue parts
std::vector<std::string> CuePart::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("cue part with non-positive id");
    if (trim(name).empty()) problems.push_back("cue part with empty name");
    if (!finite(fade) || fade < 0.0 || fade > 3600.0)
        problems.push_back("cue part fade outside 0..3600");
    if (!finite(delay) || delay < 0.0 || delay > 3600.0)
        problems.push_back("cue part delay outside 0..3600");
    return problems;
}

CuePart* PartBook::findMut(int id) {
    auto it = parts_.find(id);
    return it == parts_.end() ? nullptr : &it->second;
}
const CuePart* PartBook::find(int id) const {
    auto it = parts_.find(id);
    return it == parts_.end() ? nullptr : &it->second;
}
const CuePart* PartBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, part] : parts_)
        if (lower(part.name) == wanted) return &part;
    return nullptr;
}
bool PartBook::add(CuePart part, bool replace, bool force) {
    part.name = trim(part.name);
    part.fade = prog2::clampTime(part.fade);
    part.delay = prog2::clampTime(part.delay);
    if (!part.validate().empty()) return false;
    auto existing = parts_.find(part.id);
    if (existing != parts_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
    }
    std::vector<std::string> names;
    for (const auto& [id, other] : parts_)
        if (id != part.id) names.push_back(other.name);
    if (nameTaken(names, part.name)) return false;
    parts_[part.id] = std::move(part);
    return true;
}
bool PartBook::remove(int id, bool force, int reassignTo) {
    const CuePart* part = find(id);
    if (!part) return false;
    if (part->locked && !force) return false;
    if (reassignTo != 0 && (reassignTo == id || !find(reassignTo)))
        return false;
    for (auto it = assignments_.begin(); it != assignments_.end();) {
        if (it->second == id) {
            if (reassignTo != 0) {
                it->second = reassignTo;
                ++it;
            } else {
                it = assignments_.erase(it);
            }
        } else {
            ++it;
        }
    }
    parts_.erase(id);
    return true;
}
bool PartBook::rename(int id, std::string name) {
    CuePart* part = findMut(id);
    if (!part) return false;
    std::vector<std::string> names;
    for (const auto& [otherId, other] : parts_)
        if (otherId != id) names.push_back(other.name);
    if (nameTaken(names, name)) return false;
    part->name = trim(name);
    return true;
}
bool PartBook::setLocked(int id, bool locked) {
    CuePart* part = findMut(id);
    if (!part) return false;
    part->locked = locked;
    return true;
}
bool PartBook::setTiming(int id, double fade, double delay) {
    CuePart* part = findMut(id);
    if (!part || !finite(fade) || !finite(delay)) return false;
    part->fade = prog2::clampTime(fade);
    part->delay = prog2::clampTime(delay);
    return true;
}
bool PartBook::duplicate(int id, int newId, std::string name) {
    const CuePart* part = find(id);
    if (!part) return false;
    CuePart copy = *part;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
std::vector<CuePart> PartBook::list() const {
    std::vector<CuePart> out;
    for (const auto& [id, part] : parts_) out.push_back(part);
    return out;
}
std::vector<CuePart> PartBook::search(const std::string& needle) const {
    std::vector<CuePart> out;
    for (const CuePart& part : list())
        if (containsText(part.name, needle) ||
            containsText(part.notes, needle))
            out.push_back(part);
    return out;
}
std::optional<int> PartBook::nextFreeId(int from) const {
    return nextFree(parts_, from);
}
bool PartBook::assign(FixtureId fixture, const std::string& attribute,
                      int partId) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (!prog2::validFixture(fixture) || attr.empty() || !find(partId))
        return false;
    assignments_[{fixture, attr}] = partId;
    return true;
}
bool PartBook::unassign(FixtureId fixture, const std::string& attribute) {
    return assignments_.erase(
               {fixture, prog2::normalizeAttr(attribute)}) > 0;
}
std::size_t PartBook::clearFixture(FixtureId fixture) {
    std::size_t removed = 0;
    for (auto it = assignments_.begin(); it != assignments_.end();)
        if (it->first.first == fixture) {
            it = assignments_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    return removed;
}
std::size_t PartBook::clearPart(int partId) {
    std::size_t removed = 0;
    for (auto it = assignments_.begin(); it != assignments_.end();)
        if (it->second == partId) {
            it = assignments_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    return removed;
}
std::optional<int> PartBook::partOf(FixtureId fixture,
                                    const std::string& attribute) const {
    auto it = assignments_.find({fixture, prog2::normalizeAttr(attribute)});
    if (it == assignments_.end()) return std::nullopt;
    return it->second;
}
std::vector<std::pair<FixtureId, std::string>> PartBook::keysOf(
    int partId) const {
    std::vector<std::pair<FixtureId, std::string>> out;
    for (const auto& [key, id] : assignments_)
        if (id == partId) out.push_back(key);
    return out;  // map order is already fixture/attribute sorted
}
std::vector<FixtureId> PartBook::fixturesOf(int partId) const {
    std::set<FixtureId> seen;
    for (const auto& [key, id] : assignments_)
        if (id == partId) seen.insert(key.first);
    return {seen.begin(), seen.end()};
}
PartSummary PartBook::summary(int partId) const {
    PartSummary out;
    out.partId = partId;
    std::set<FixtureId> fixtures;
    for (const auto& [key, id] : assignments_) {
        if (id != partId) continue;
        ++out.keys;
        fixtures.insert(key.first);
        ++out.perAttribute[key.second];
    }
    out.fixtures = fixtures.size();
    return out;
}
std::vector<std::string> PartBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const CuePart& part : list()) {
        for (const std::string& p : part.validate())
            problems.push_back(p + " (part " + std::to_string(part.id) + ")");
        if (!names.insert(lower(part.name)).second)
            problems.push_back("duplicate cue part name: " + part.name);
    }
    for (const auto& [key, id] : assignments_) {
        if (!find(id))
            problems.push_back("assignment to unknown part " +
                               std::to_string(id));
        if (!prog2::validFixture(key.first) || key.second.empty())
            problems.push_back("assignment with invalid key");
    }
    return problems;
}
void PartBook::setAll(
    std::map<int, CuePart> parts,
    std::map<std::pair<FixtureId, std::string>, int> assignments) {
    parts_.clear();
    assignments_.clear();
    for (auto& [id, part] : parts) {
        part.id = id;
        add(std::move(part), true, true);
    }
    for (const auto& [key, id] : assignments)
        assign(key.first, key.second, id);
}

// ====================================================== fixture aliases
std::string normalizeAlias(const std::string& alias) {
    std::string out;
    bool pendingDash = false;
    for (unsigned char c : trim(alias)) {
        if (std::isspace(c)) {
            pendingDash = !out.empty();
            continue;
        }
        if (pendingDash) {
            out += '-';
            pendingDash = false;
        }
        out += static_cast<char>(std::tolower(c));
    }
    return out;
}
bool validAlias(const std::string& alias) {
    // Judged on the normalised form, so "Front Left" is valid.
    std::string name = normalizeAlias(alias);
    if (name.empty()) return false;
    bool allDigits = true;
    for (unsigned char c : name) {
        if (!std::isdigit(c)) allDigits = false;
        if (!std::isalnum(c) && c != '-' && c != '_') return false;
    }
    if (allDigits) return false;
    for (const char* keyword :
         {"all", "odd", "even", "thru", "through", "step"})
        if (name == keyword) return false;
    return true;
}

bool AliasBook::add(const std::string& alias, FixtureId fixture,
                    bool replace) {
    std::string name = normalizeAlias(alias);
    if (!validAlias(name) || !prog2::validFixture(fixture)) return false;
    auto existing = byAlias_.find(name);
    if (existing != byAlias_.end() && existing->second != fixture &&
        !replace)
        return false;
    byAlias_[name] = fixture;
    return true;
}
bool AliasBook::remove(const std::string& alias) {
    return byAlias_.erase(normalizeAlias(alias)) > 0;
}
bool AliasBook::rename(const std::string& from, const std::string& to) {
    std::string oldName = normalizeAlias(from);
    std::string newName = normalizeAlias(to);
    auto it = byAlias_.find(oldName);
    if (it == byAlias_.end() || !validAlias(newName)) return false;
    if (oldName == newName) return false;
    if (byAlias_.count(newName)) return false;
    FixtureId fixture = it->second;
    byAlias_.erase(it);
    byAlias_[newName] = fixture;
    return true;
}
std::size_t AliasBook::clearFixture(FixtureId fixture) {
    std::size_t removed = 0;
    for (auto it = byAlias_.begin(); it != byAlias_.end();)
        if (it->second == fixture) {
            it = byAlias_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    return removed;
}
std::optional<FixtureId> AliasBook::resolve(const std::string& alias) const {
    auto it = byAlias_.find(normalizeAlias(alias));
    if (it == byAlias_.end()) return std::nullopt;
    return it->second;
}
std::vector<std::string> AliasBook::aliasesOf(FixtureId fixture) const {
    std::vector<std::string> out;
    for (const auto& [alias, id] : byAlias_)
        if (id == fixture) out.push_back(alias);
    return out;
}
std::set<FixtureId> AliasBook::aliasedFixtures() const {
    std::set<FixtureId> out;
    for (const auto& [alias, id] : byAlias_) out.insert(id);
    return out;
}
std::vector<std::string> AliasBook::search(const std::string& needle) const {
    std::string wanted = normalizeAlias(needle);
    std::vector<std::string> out;
    for (const auto& [alias, id] : byAlias_)
        if (wanted.empty() || alias.find(wanted) != std::string::npos)
            out.push_back(alias);
    return out;
}
std::size_t AliasBook::autoName(const std::vector<FixtureId>& fixtures,
                                const std::string& prefix, int start) {
    std::string base = normalizeAlias(prefix);
    if (base.empty() || !validAlias(base + "-1")) return 0;
    std::size_t added = 0;
    int counter = std::max(start, 1);
    for (FixtureId fixture : fixtures) {
        if (!prog2::validFixture(fixture)) continue;
        std::string candidate;
        do {
            candidate = base + "-" + std::to_string(counter++);
        } while (byAlias_.count(candidate) &&
                 byAlias_.at(candidate) != fixture);
        if (add(candidate, fixture)) ++added;
    }
    return added;
}
AliasSelection AliasBook::parseList(const std::string& text) const {
    AliasSelection out;
    std::string token;
    auto flush = [&]() {
        if (token.empty()) return;
        std::string name = normalizeAlias(token);
        token.clear();
        if (name.empty()) return;
        auto fixture = resolve(name);
        if (!fixture) {
            if (std::find(out.unknown.begin(), out.unknown.end(), name) ==
                out.unknown.end())
                out.unknown.push_back(name);
        } else if (std::find(out.fixtures.begin(), out.fixtures.end(),
                             *fixture) == out.fixtures.end()) {
            out.fixtures.push_back(*fixture);
        }
    };
    for (char c : text) {
        if (c == ',' || c == '+' ||
            std::isspace(static_cast<unsigned char>(c)))
            flush();
        else
            token += c;
    }
    flush();
    return out;
}
std::vector<std::string> AliasBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [alias, fixture] : byAlias_) {
        if (!validAlias(alias) || normalizeAlias(alias) != alias)
            problems.push_back("invalid alias: " + alias);
        if (!prog2::validFixture(fixture))
            problems.push_back("alias with invalid fixture: " + alias);
    }
    return problems;
}
void AliasBook::setAll(std::map<std::string, FixtureId> all) {
    byAlias_.clear();
    for (const auto& [alias, fixture] : all) add(alias, fixture, true);
}

// ==================================================== programmer checks
std::string checkKindName(CheckKind k) {
    switch (k) {
        case CheckKind::MaxValue: return "max";
        case CheckKind::MinValue: return "min";
        case CheckKind::Present: return "present";
        case CheckKind::Absent: return "absent";
        case CheckKind::AllEqual: return "all-equal";
        case CheckKind::MonotonicUp: return "monotonic-up";
        case CheckKind::MonotonicDown: return "monotonic-down";
        case CheckKind::SumMax: return "sum-max";
    }
    return "max";
}
std::optional<CheckKind> checkKindFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (CheckKind k : {CheckKind::MaxValue, CheckKind::MinValue,
                        CheckKind::Present, CheckKind::Absent,
                        CheckKind::AllEqual, CheckKind::MonotonicUp,
                        CheckKind::MonotonicDown, CheckKind::SumMax})
        if (checkKindName(k) == n) return k;
    return std::nullopt;
}
std::string checkSeverityName(CheckSeverity s) {
    switch (s) {
        case CheckSeverity::Info: return "info";
        case CheckSeverity::Warning: return "warning";
        case CheckSeverity::Error: return "error";
    }
    return "warning";
}
std::optional<CheckSeverity> checkSeverityFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (CheckSeverity s : {CheckSeverity::Info, CheckSeverity::Warning,
                            CheckSeverity::Error})
        if (checkSeverityName(s) == n) return s;
    return std::nullopt;
}

std::vector<std::string> ProgrammerCheck::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("check with non-positive id");
    if (trim(name).empty()) problems.push_back("check with empty name");
    if (prog2::normalizeAttr(attribute).empty())
        problems.push_back("check with empty attribute");
    if (!finite(threshold))
        problems.push_back("check with non-finite threshold");
    if ((kind == CheckKind::MaxValue || kind == CheckKind::MinValue) &&
        finite(threshold) && (threshold < 0.0 || threshold > 1.0))
        problems.push_back("check value threshold outside 0..1");
    if (kind == CheckKind::AllEqual && finite(threshold) && threshold < 0.0)
        problems.push_back("check epsilon below zero");
    if (kind == CheckKind::SumMax && finite(threshold) && threshold < 0.0)
        problems.push_back("check sum budget below zero");
    for (FixtureId fixture : fixtures)
        if (!prog2::validFixture(fixture))
            problems.push_back("check scope with invalid fixture");
    return problems;
}

std::size_t CheckReport::errors() const {
    std::size_t n = 0;
    for (const CheckViolation& v : violations)
        if (v.severity == CheckSeverity::Error) ++n;
    return n;
}
std::size_t CheckReport::warnings() const {
    std::size_t n = 0;
    for (const CheckViolation& v : violations)
        if (v.severity == CheckSeverity::Warning) ++n;
    return n;
}
std::size_t CheckReport::infos() const {
    std::size_t n = 0;
    for (const CheckViolation& v : violations)
        if (v.severity == CheckSeverity::Info) ++n;
    return n;
}

CheckReport evaluateChecks(const EntryMap& entries,
                           const std::vector<ProgrammerCheck>& checks,
                           const std::vector<FixtureId>& order,
                           const std::vector<FixtureId>& universe) {
    CheckReport report;
    std::vector<ProgrammerCheck> sorted = checks;
    std::sort(sorted.begin(), sorted.end(),
              [](const ProgrammerCheck& a, const ProgrammerCheck& b) {
                  return a.id < b.id;
              });
    for (const ProgrammerCheck& check : sorted) {
        if (!check.enabled) continue;
        ++report.checksRun;
        std::size_t before = report.violations.size();
        std::string attr = prog2::normalizeAttr(check.attribute);
        // Scope, duplicate-free, in written order.
        std::vector<FixtureId> scope;
        auto addScope = [&](FixtureId id) {
            if (prog2::validFixture(id) &&
                std::find(scope.begin(), scope.end(), id) == scope.end())
                scope.push_back(id);
        };
        if (!check.fixtures.empty()) {
            for (FixtureId id : check.fixtures) addScope(id);
        } else if (!universe.empty()) {
            for (FixtureId id : universe) addScope(id);
        } else {
            for (const auto& [id, attrs] : entries) addScope(id);
        }
        auto valueOf = [&](FixtureId id) -> std::optional<double> {
            auto fixture = entries.find(id);
            if (fixture == entries.end()) return std::nullopt;
            auto entry = fixture->second.find(attr);
            if (entry == fixture->second.end()) return std::nullopt;
            if (check.activeOnly && !entry->second.active)
                return std::nullopt;
            return prog2::clamp01(entry->second.value);
        };
        auto violate = [&](FixtureId fixture, double value, double limit,
                           const std::string& message) {
            CheckViolation v;
            v.checkId = check.id;
            v.fixture = fixture;
            v.attribute = attr;
            v.value = value;
            v.limit = limit;
            v.severity = check.severity;
            v.message = message;
            report.violations.push_back(std::move(v));
        };
        const std::string label = check.name + ": " + attr;
        switch (check.kind) {
            case CheckKind::MaxValue:
            case CheckKind::MinValue:
                for (FixtureId id : scope) {
                    auto value = valueOf(id);
                    if (!value) continue;
                    bool bad = check.kind == CheckKind::MaxValue
                                   ? *value > check.threshold + 1e-12
                                   : *value < check.threshold - 1e-12;
                    if (bad)
                        violate(id, *value, check.threshold,
                                label + " is " + fmt(*value) + " on fixture " +
                                    std::to_string(id) +
                                    (check.kind == CheckKind::MaxValue
                                         ? ", above "
                                         : ", below ") +
                                    fmt(check.threshold));
                }
                break;
            case CheckKind::Present:
                for (FixtureId id : scope)
                    if (!valueOf(id))
                        violate(id, 0.0, 0.0,
                                label + " missing on fixture " +
                                    std::to_string(id));
                break;
            case CheckKind::Absent:
                for (FixtureId id : scope)
                    if (auto value = valueOf(id))
                        violate(id, *value, 0.0,
                                label + " present on fixture " +
                                    std::to_string(id));
                break;
            case CheckKind::AllEqual: {
                std::optional<double> first;
                double spread = 0.0;
                double lo = 1.0, hi = 0.0;
                for (FixtureId id : scope) {
                    auto value = valueOf(id);
                    if (!value) continue;
                    if (!first) first = value;
                    lo = std::min(lo, *value);
                    hi = std::max(hi, *value);
                }
                if (first) {
                    spread = hi - lo;
                    if (spread > check.threshold + 1e-12)
                        violate(0, spread, check.threshold,
                                label + " spread " + fmt(spread) +
                                    " exceeds " + fmt(check.threshold));
                }
                break;
            }
            case CheckKind::MonotonicUp:
            case CheckKind::MonotonicDown: {
                std::vector<FixtureId> walk;
                if (!order.empty()) {
                    for (FixtureId id : order)
                        if (std::find(scope.begin(), scope.end(), id) !=
                                scope.end() &&
                            std::find(walk.begin(), walk.end(), id) ==
                                walk.end())
                            walk.push_back(id);
                } else {
                    walk = scope;
                }
                std::optional<std::pair<FixtureId, double>> previous;
                for (FixtureId id : walk) {
                    auto value = valueOf(id);
                    if (!value) continue;
                    if (previous) {
                        bool bad = check.kind == CheckKind::MonotonicUp
                                       ? *value < previous->second - 1e-12
                                       : *value > previous->second + 1e-12;
                        if (bad)
                            violate(id, *value, previous->second,
                                    label + " breaks monotonic order at "
                                            "fixture " +
                                        std::to_string(id) + " (" +
                                        fmt(previous->second) + " -> " +
                                        fmt(*value) + ")");
                    }
                    previous = {{id, *value}};
                }
                break;
            }
            case CheckKind::SumMax: {
                double sum = 0.0;
                for (FixtureId id : scope)
                    if (auto value = valueOf(id)) sum += *value;
                if (sum > check.threshold + 1e-12)
                    violate(0, sum, check.threshold,
                            label + " sum " + fmt(sum) + " exceeds " +
                                fmt(check.threshold));
                break;
            }
        }
        if (report.violations.size() == before) ++report.checksPassed;
    }
    return report;
}
std::string formatCheckReport(const CheckReport& report) {
    std::ostringstream out;
    out << "checks: " << report.checksPassed << "/" << report.checksRun
        << " passed, " << report.violations.size() << " violations ("
        << report.errors() << " errors, " << report.warnings()
        << " warnings, " << report.infos() << " info)";
    for (const CheckViolation& v : report.violations)
        out << "\n[" << checkSeverityName(v.severity) << "] " << v.message;
    return out.str();
}

ProgrammerCheck* CheckBook::findMut(int id) {
    auto it = checks_.find(id);
    return it == checks_.end() ? nullptr : &it->second;
}
const ProgrammerCheck* CheckBook::find(int id) const {
    auto it = checks_.find(id);
    return it == checks_.end() ? nullptr : &it->second;
}
const ProgrammerCheck* CheckBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, check] : checks_)
        if (lower(check.name) == wanted) return &check;
    return nullptr;
}
bool CheckBook::add(ProgrammerCheck check, bool replace, bool force) {
    (void)force;  // checks have no lock; kept for book uniformity
    check.name = trim(check.name);
    check.attribute = prog2::normalizeAttr(check.attribute);
    std::vector<FixtureId> scope;
    for (FixtureId id : check.fixtures)
        if (prog2::validFixture(id) &&
            std::find(scope.begin(), scope.end(), id) == scope.end())
            scope.push_back(id);
    check.fixtures = std::move(scope);
    if (!check.validate().empty()) return false;
    if (checks_.count(check.id) && !replace) return false;
    std::vector<std::string> names;
    for (const auto& [id, other] : checks_)
        if (id != check.id) names.push_back(other.name);
    if (nameTaken(names, check.name)) return false;
    checks_[check.id] = std::move(check);
    return true;
}
bool CheckBook::remove(int id) { return checks_.erase(id) > 0; }
bool CheckBook::rename(int id, std::string name) {
    ProgrammerCheck* check = findMut(id);
    if (!check) return false;
    std::vector<std::string> names;
    for (const auto& [otherId, other] : checks_)
        if (otherId != id) names.push_back(other.name);
    if (nameTaken(names, name)) return false;
    check->name = trim(name);
    return true;
}
bool CheckBook::setEnabled(int id, bool enabled) {
    ProgrammerCheck* check = findMut(id);
    if (!check) return false;
    check->enabled = enabled;
    return true;
}
bool CheckBook::duplicate(int id, int newId, std::string name) {
    const ProgrammerCheck* check = find(id);
    if (!check) return false;
    ProgrammerCheck copy = *check;
    copy.id = newId;
    copy.name = std::move(name);
    return add(std::move(copy));
}
std::vector<ProgrammerCheck> CheckBook::list() const {
    std::vector<ProgrammerCheck> out;
    for (const auto& [id, check] : checks_) out.push_back(check);
    return out;
}
std::vector<ProgrammerCheck> CheckBook::search(
    const std::string& needle) const {
    std::vector<ProgrammerCheck> out;
    for (const ProgrammerCheck& check : list())
        if (containsText(check.name, needle) ||
            containsText(check.attribute, needle) ||
            containsText(check.notes, needle))
            out.push_back(check);
    return out;
}
std::optional<int> CheckBook::nextFreeId(int from) const {
    return nextFree(checks_, from);
}
std::vector<std::string> CheckBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const ProgrammerCheck& check : list()) {
        for (const std::string& p : check.validate())
            problems.push_back(p + " (check " + std::to_string(check.id) +
                               ")");
        if (!names.insert(lower(check.name)).second)
            problems.push_back("duplicate check name: " + check.name);
    }
    return problems;
}
void CheckBook::setChecks(std::map<int, ProgrammerCheck> checks) {
    checks_.clear();
    for (auto& [id, check] : checks) {
        check.id = id;
        add(std::move(check), true, true);
    }
}

// ========================================================= mirror pairs
std::string mirrorDirectionName(MirrorDirection d) {
    switch (d) {
        case MirrorDirection::LeftToRight: return "left-to-right";
        case MirrorDirection::RightToLeft: return "right-to-left";
        case MirrorDirection::Average: return "average";
    }
    return "left-to-right";
}
std::optional<MirrorDirection> mirrorDirectionFromName(
    const std::string& name) {
    std::string n = lower(trim(name));
    for (MirrorDirection d : {MirrorDirection::LeftToRight,
                              MirrorDirection::RightToLeft,
                              MirrorDirection::Average})
        if (mirrorDirectionName(d) == n) return d;
    return std::nullopt;
}

bool MirrorBook::pair(FixtureId left, FixtureId right, bool replace) {
    if (!prog2::validFixture(left) || !prog2::validFixture(right) ||
        left == right)
        return false;
    if (partnerOf(left) == std::optional<FixtureId>(right)) return true;
    if ((isPaired(left) || isPaired(right)) && !replace) return false;
    unpair(left);
    unpair(right);
    pairs_[left] = right;
    return true;
}
bool MirrorBook::unpair(FixtureId fixture) {
    if (pairs_.erase(fixture) > 0) return true;
    for (auto it = pairs_.begin(); it != pairs_.end(); ++it)
        if (it->second == fixture) {
            pairs_.erase(it);
            return true;
        }
    return false;
}
std::optional<FixtureId> MirrorBook::partnerOf(FixtureId fixture) const {
    auto it = pairs_.find(fixture);
    if (it != pairs_.end()) return it->second;
    for (const auto& [left, right] : pairs_)
        if (right == fixture) return left;
    return std::nullopt;
}
std::vector<MirrorPair> MirrorBook::pairs() const {
    std::vector<MirrorPair> out;
    for (const auto& [left, right] : pairs_) out.push_back({left, right});
    return out;
}
std::size_t MirrorBook::autoPair(const std::vector<FixtureId>& order,
                                 AutoPairMode mode, bool replace) {
    std::vector<FixtureId> clean;
    for (FixtureId id : order)
        if (prog2::validFixture(id) &&
            std::find(clean.begin(), clean.end(), id) == clean.end())
            clean.push_back(id);
    std::size_t made = 0;
    if (mode == AutoPairMode::Adjacent) {
        for (std::size_t i = 0; i + 1 < clean.size(); i += 2)
            if (pair(clean[i], clean[i + 1], replace)) ++made;
    } else {
        for (std::size_t i = 0; i < clean.size() / 2; ++i)
            if (pair(clean[i], clean[clean.size() - 1 - i], replace))
                ++made;
    }
    return made;
}
void MirrorBook::useConventionInversions() {
    invertedAttributes.insert("pan");
    invertedAttributes.insert("pan-fine");
}
bool MirrorBook::inverts(const std::string& attribute) const {
    return invertedAttributes.count(prog2::normalizeAttr(attribute)) > 0;
}
double MirrorBook::mirroredValue(const std::string& attribute,
                                 double value) const {
    double v = prog2::clamp01(value);
    return inverts(attribute) ? 1.0 - v : v;
}
std::vector<std::string> MirrorBook::validate() const {
    std::vector<std::string> problems;
    std::set<FixtureId> seen;
    for (const MirrorPair& p : pairs()) {
        if (!prog2::validFixture(p.left) || !prog2::validFixture(p.right) ||
            p.left == p.right)
            problems.push_back("invalid mirror pair");
        if (!seen.insert(p.left).second || !seen.insert(p.right).second)
            problems.push_back("fixture in more than one mirror pair");
    }
    for (const std::string& attr : invertedAttributes)
        if (prog2::normalizeAttr(attr).empty() ||
            prog2::normalizeAttr(attr) != attr)
            problems.push_back("invalid inverted attribute: " + attr);
    return problems;
}
void MirrorBook::setAll(std::map<FixtureId, FixtureId> pairs,
                        std::set<std::string> inverted) {
    pairs_.clear();
    invertedAttributes.clear();
    for (const std::string& attr : inverted) {
        std::string name = prog2::normalizeAttr(attr);
        if (!name.empty()) invertedAttributes.insert(name);
    }
    for (const auto& [left, right] : pairs) pair(left, right);
}

ValueMap planMirror(const ValueMap& values, const MirrorBook& book,
                    MirrorDirection direction,
                    const std::string& attribute,
                    std::optional<FeatureGroup> feature) {
    std::string only = prog2::normalizeAttr(attribute);
    ValueMap plan;
    auto wanted = [&](const std::string& attr) {
        return (only.empty() || attr == only) &&
               (!feature || prog2::featureOf(attr) == *feature);
    };
    auto valueOf = [&](FixtureId id,
                       const std::string& attr) -> std::optional<double> {
        auto fixture = values.find(id);
        if (fixture == values.end()) return std::nullopt;
        auto entry = fixture->second.find(attr);
        if (entry == fixture->second.end() || !finite(entry->second))
            return std::nullopt;
        return prog2::clamp01(entry->second);
    };
    for (const MirrorPair& pair : book.pairs()) {
        std::set<std::string> attrs;
        for (FixtureId id : {pair.left, pair.right}) {
            auto fixture = values.find(id);
            if (fixture == values.end()) continue;
            for (const auto& [attr, value] : fixture->second)
                if (wanted(attr)) attrs.insert(attr);
        }
        for (const std::string& attr : attrs) {
            auto left = valueOf(pair.left, attr);
            auto right = valueOf(pair.right, attr);
            switch (direction) {
                case MirrorDirection::LeftToRight:
                    if (left)
                        plan[pair.right][attr] =
                            book.mirroredValue(attr, *left);
                    break;
                case MirrorDirection::RightToLeft:
                    if (right)
                        plan[pair.left][attr] =
                            book.mirroredValue(attr, *right);
                    break;
                case MirrorDirection::Average:
                    if (left && right) {
                        // Average in left space: bring the right
                        // value across, mean, write both sides.
                        double rightInLeft =
                            book.mirroredValue(attr, *right);
                        double mean = (*left + rightInLeft) / 2.0;
                        plan[pair.left][attr] = mean;
                        plan[pair.right][attr] =
                            book.mirroredValue(attr, mean);
                    } else if (left) {
                        plan[pair.right][attr] =
                            book.mirroredValue(attr, *left);
                    } else if (right) {
                        plan[pair.left][attr] =
                            book.mirroredValue(attr, *right);
                    }
                    break;
            }
        }
    }
    return plan;
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog13Desk::desk() {
    return prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3
        .desk;
}
const prog2::ProgrammerDesk& Prog13Desk::desk() const {
    return prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3
        .desk;
}
void Prog13Desk::journal(const std::string& kind, const std::string& label,
                         std::size_t applied, std::size_t skipped, bool ok) {
    prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.journal.record(
        kind, label, "", applied, skipped, ok);
}
bool Prog13Desk::guard(FixtureId fixture, const std::string& attribute,
                       std::optional<double> value,
                       EditReport13& report) const {
    if (desk().park.isParked(fixture, attribute)) {
        ++report.skippedParked;
        return false;
    }
    if (prog12.prog11.prog10.prog9.locks.isLocked(fixture, attribute)) {
        ++report.skippedLocked;
        return false;
    }
    if (!prog12.prog11.prog10.operators.allows(fixture, attribute, value)) {
        ++report.skippedDenied;
        return false;
    }
    return true;
}

EditReport13 Prog13Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    return fromReport12(prog12.setAttribute(attribute, value, fade, delay));
}
EditReport13 Prog13Desk::applyValues(const ValueMap& values, bool merge) {
    return fromReport12(prog12.applyValues(values, merge));
}

std::size_t Prog13Desk::setRelativeSelection(const std::string& attribute,
                                             double offset) {
    std::size_t done = 0;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        if (relative.set(id, attribute, offset)) ++done;
    journal("relative", "set " + prog2::normalizeAttr(attribute), done, 0,
            done > 0);
    return done;
}
std::size_t Prog13Desk::nudgeRelativeSelection(const std::string& attribute,
                                               double delta) {
    std::size_t done = 0;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        if (relative.nudge(id, attribute, delta)) ++done;
    journal("relative", "nudge " + prog2::normalizeAttr(attribute), done, 0,
            done > 0);
    return done;
}
RelativeReport Prog13Desk::previewRelative(const ValueMap& base,
                                           bool previewBlind) const {
    return relative.applyTo(prog12.outputValues(base, previewBlind), true);
}
EditReport13 Prog13Desk::bakeRelative(const ValueMap& base,
                                      bool requireExisting,
                                      bool clearAfter) {
    EditReport13 report;
    report.blind = desk().blind();
    if (!relative.enabled || relative.size() == 0) {
        journal("relative", "bake", 0, 0, relative.enabled);
        return report;
    }
    const EntryMap& entries = desk().activeProgrammer().entries();
    ValueMap values;
    std::vector<std::pair<FixtureId, std::string>> attempted;
    for (const RelativeOffset& offset : relative.list()) {
        std::optional<double> current;
        auto fixture = entries.find(offset.fixture);
        if (fixture != entries.end() &&
            fixture->second.count(offset.attribute))
            current = fixture->second.at(offset.attribute).value;
        if (!current) {
            auto baseFixture = base.find(offset.fixture);
            if (baseFixture != base.end() &&
                baseFixture->second.count(offset.attribute) &&
                finite(baseFixture->second.at(offset.attribute)))
                current = baseFixture->second.at(offset.attribute);
        }
        if (!current && requireExisting) {
            ++report.skippedOther;
            continue;
        }
        double baked = prog2::clamp01(prog2::clamp01(current.value_or(0.0)) +
                                      relative.deltaFor(offset.fixture,
                                                        offset.attribute));
        values[offset.fixture][offset.attribute] = baked;
        attempted.push_back({offset.fixture, offset.attribute});
    }
    EditReport13 written = fromReport12(prog12.applyValues(values, true));
    written.skippedOther += report.skippedOther;
    written.blind = report.blind;
    if (clearAfter) {
        for (const auto& [fixture, attr] : attempted) {
            // Re-run the guard exactly as prog12 did (shaped value)
            // to learn whether this key actually landed.
            EditReport13 probe;
            double shaped = prog12.shaping.shape(
                fixture, attr, values.at(fixture).at(attr));
            if (guard(fixture, attr, shaped, probe))
                relative.remove(fixture, attr);
        }
    }
    journal("relative", "bake", written.applied, written.skipped());
    return written;
}

EditReport13 Prog13Desk::assignSelectionToPart(
    int partId, const std::string& attribute) {
    EditReport13 report;
    report.blind = desk().blind();
    std::string attr = prog2::normalizeAttr(attribute);
    if (!parts.find(partId)) {
        report.skippedOther = 1;
        journal("parts", "assign", 0, 1, false);
        return report;
    }
    const prog2::Programmer& programmer = desk().activeProgrammer();
    for (FixtureId id : programmer.selection().ids()) {
        if (!attr.empty()) {
            if (parts.assign(id, attr, partId)) ++report.applied;
            continue;
        }
        auto fixture = programmer.entries().find(id);
        if (fixture == programmer.entries().end() || fixture->second.empty()) {
            ++report.skippedOther;
            continue;
        }
        for (const auto& [name, entry] : fixture->second)
            if (parts.assign(id, name, partId)) ++report.applied;
    }
    journal("parts", "assign to part " + std::to_string(partId),
            report.applied, report.skipped());
    return report;
}
EditReport13 Prog13Desk::applyPartTiming(int partId, bool selectedOnly) {
    EditReport13 report;
    report.blind = desk().blind();
    const CuePart* part = parts.find(partId);
    if (!part) {
        report.skippedOther = 1;
        journal("parts", "apply timing", 0, 1, false);
        return report;
    }
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    std::set<FixtureId> scope;
    if (selectedOnly)
        for (FixtureId id : state.selection.ids()) scope.insert(id);
    for (const auto& [fixture, attr] : parts.keysOf(partId)) {
        if (selectedOnly && scope.count(fixture) == 0) continue;
        auto fixtureIt = state.entries.find(fixture);
        if (fixtureIt == state.entries.end() ||
            fixtureIt->second.count(attr) == 0) {
            ++report.skippedOther;
            continue;
        }
        if (!guard(fixture, attr, std::nullopt, report)) continue;
        prog2::AttrEntry& entry = state.entries[fixture][attr];
        entry.fade = part->fade;
        entry.delay = part->delay;
        ++report.applied;
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("parts", "timing of part " + std::to_string(partId),
            report.applied, report.skipped());
    return report;
}
std::vector<std::pair<FixtureId, std::string>> Prog13Desk::orphanPartKeys(
    int partId) const {
    std::vector<std::pair<FixtureId, std::string>> out;
    const EntryMap& entries = desk().activeProgrammer().entries();
    for (const auto& key : parts.keysOf(partId)) {
        auto fixture = entries.find(key.first);
        if (fixture == entries.end() || fixture->second.count(key.second) == 0)
            out.push_back(key);
    }
    return out;
}

AliasSelection Prog13Desk::selectAliases(const std::string& text,
                                         prog2::RecallMode mode) {
    AliasSelection named = aliases.parseList(text);
    if (!named.fixtures.empty())
        desk().activeProgrammer().select(named.fixtures, mode);
    journal("aliases", "select " + trim(text), named.fixtures.size(),
            named.unknown.size(), !named.fixtures.empty());
    return named;
}
std::size_t Prog13Desk::autoNameSelection(const std::string& prefix,
                                          int start) {
    std::size_t added = aliases.autoName(
        desk().activeProgrammer().selection().ids(), prefix, start);
    journal("aliases", "auto-name " + normalizeAlias(prefix), added, 0,
            added > 0);
    return added;
}

CheckReport Prog13Desk::runChecks(
    const std::vector<FixtureId>& universe) const {
    std::vector<FixtureId> scope =
        universe.empty() ? prog12.knownFixtures() : universe;
    return evaluateChecks(desk().activeProgrammer().entries(), checks.list(),
                          desk().activeProgrammer().selection().ids(),
                          scope);
}

EditReport13 Prog13Desk::applyMirror(MirrorDirection direction,
                                     const std::string& attribute,
                                     std::optional<FeatureGroup> feature,
                                     bool selectedOnly) {
    EditReport13 report;
    report.blind = desk().blind();
    ValueMap values = desk().activeProgrammer().allValues();
    MirrorBook scoped = mirrors;
    if (selectedOnly) {
        std::set<FixtureId> selected;
        for (FixtureId id : desk().activeProgrammer().selection().ids())
            selected.insert(id);
        scoped.clear();
        scoped.invertedAttributes = mirrors.invertedAttributes;
        for (const MirrorPair& pair : mirrors.pairs())
            if (selected.count(pair.left) || selected.count(pair.right))
                scoped.pair(pair.left, pair.right);
        for (FixtureId id : selected)
            if (!mirrors.isPaired(id)) ++report.skippedOther;
    }
    ValueMap plan = planMirror(values, scoped, direction, attribute, feature);
    if (plan.empty()) {
        ++report.skippedOther;
        journal("mirror", mirrorDirectionName(direction), 0,
                report.skipped(), false);
        return report;
    }
    EditReport13 written = fromReport12(prog12.applyValues(plan, true));
    written.skippedOther += report.skippedOther;
    written.blind = report.blind;
    journal("mirror", mirrorDirectionName(direction), written.applied,
            written.skipped());
    return written;
}
std::size_t Prog13Desk::autoPairSelection(AutoPairMode mode, bool replace) {
    std::size_t made = mirrors.autoPair(
        desk().activeProgrammer().selection().ids(), mode, replace);
    journal("mirror", "auto-pair", made, 0, made > 0);
    return made;
}
std::vector<FixtureId> Prog13Desk::selectionPartners() const {
    std::vector<FixtureId> out;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        if (auto partner = mirrors.partnerOf(id))
            if (std::find(out.begin(), out.end(), *partner) == out.end())
                out.push_back(*partner);
    return out;
}

std::vector<std::string> Prog13Desk::validateAll(
    double loopDuration) const {
    std::vector<std::string> problems = prog12.validateAll(loopDuration);
    for (const std::string& p : relative.validate())
        problems.push_back("relative: " + p);
    for (const std::string& p : parts.validate())
        problems.push_back("parts: " + p);
    for (const std::string& p : aliases.validate())
        problems.push_back("aliases: " + p);
    for (const std::string& p : checks.validate())
        problems.push_back("checks: " + p);
    for (const std::string& p : mirrors.validate())
        problems.push_back("mirrors: " + p);
    return problems;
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
    static Json makeObject() {
        Json j; j.type = Type::Object; return j;
    }
    [[nodiscard]] const Json* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    [[nodiscard]] double num(double fallback = 0.0) const {
        return type == Type::Number && finite(number) ? number : fallback;
    }
    [[nodiscard]] bool flag(bool fallback = false) const {
        return type == Type::Bool ? boolean : fallback;
    }
    [[nodiscard]] std::string text(const std::string& fallback = "") const {
        return type == Type::String ? str : fallback;
    }
};
struct JsonParser {
    const char* p;
    const char* end;
    bool fail = false;
    void ws() {
        while (p < end && std::isspace(static_cast<unsigned char>(*p))) ++p;
    }
    bool consume(char c) {
        ws();
        if (p < end && *p == c) { ++p; return true; }
        return false;
    }
    Json value() {
        ws();
        if (p >= end) { fail = true; return {}; }
        if (*p == '{') return objectValue();
        if (*p == '[') return arrayValue();
        if (*p == '"') {
            Json j = Json::makeString(stringValue());
            return fail ? Json{} : j;
        }
        if (p + 4 <= end && std::strncmp(p, "true", 4) == 0) {
            p += 4; return Json::makeBool(true);
        }
        if (p + 5 <= end && std::strncmp(p, "false", 5) == 0) {
            p += 5; return Json::makeBool(false);
        }
        if (p + 4 <= end && std::strncmp(p, "null", 4) == 0) {
            p += 4; return {};
        }
        char* tail = nullptr;
        double number = std::strtod(p, &tail);
        if (tail == p || tail > end) { fail = true; return {}; }
        p = tail;
        return Json::makeNumber(number);
    }
    std::string stringValue() {
        std::string out;
        if (!consume('"')) { fail = true; return out; }
        while (p < end && *p != '"') {
            if (*p == '\\' && p + 1 < end) {
                ++p;
                switch (*p) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'u': {
                        if (p + 4 >= end) { fail = true; return out; }
                        unsigned code = 0;
                        for (int i = 1; i <= 4; ++i) {
                            char c = p[i];
                            code <<= 4;
                            if (c >= '0' && c <= '9') code += c - '0';
                            else if (c >= 'a' && c <= 'f')
                                code += 10 + c - 'a';
                            else if (c >= 'A' && c <= 'F')
                                code += 10 + c - 'A';
                            else { fail = true; return out; }
                        }
                        p += 4;
                        if (code < 0x80) {
                            out += static_cast<char>(code);
                        } else if (code < 0x800) {
                            out += static_cast<char>(0xc0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        } else {
                            out += static_cast<char>(0xe0 | (code >> 12));
                            out += static_cast<char>(
                                0x80 | ((code >> 6) & 0x3f));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        }
                        break;
                    }
                    default: out += *p; break;
                }
                ++p;
            } else {
                out += *p++;
            }
        }
        if (p >= end) { fail = true; return out; }
        ++p;
        return out;
    }
    Json objectValue() {
        Json j = Json::makeObject();
        consume('{');
        if (consume('}')) return j;
        while (true) {
            ws();
            std::string key = stringValue();
            if (fail || !consume(':')) { fail = true; return {}; }
            j.object[key] = value();
            if (fail) return {};
            if (consume('}')) return j;
            if (!consume(',')) { fail = true; return {}; }
        }
    }
    Json arrayValue() {
        Json j = Json::makeArray();
        consume('[');
        if (consume(']')) return j;
        while (true) {
            j.array.push_back(value());
            if (fail) return {};
            if (consume(']')) return j;
            if (!consume(',')) { fail = true; return {}; }
        }
    }
};
std::optional<Json> parseJson(const std::string& text) {
    JsonParser parser{text.data(), text.data() + text.size()};
    Json value = parser.value();
    parser.ws();
    if (parser.fail || parser.p != parser.end) return std::nullopt;
    return value;
}
void dumpJsonInto(const Json& json, std::string& out) {
    switch (json.type) {
        case Json::Type::Null: out += "null"; break;
        case Json::Type::Bool: out += json.boolean ? "true" : "false"; break;
        case Json::Type::Number: {
            if (!finite(json.number)) { out += "0"; break; }
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.17g", json.number);
            out += buf;
            break;
        }
        case Json::Type::String: {
            out += '"';
            for (char c : json.str) {
                switch (c) {
                    case '"': out += "\\\""; break;
                    case '\\': out += "\\\\"; break;
                    case '\n': out += "\\n"; break;
                    case '\t': out += "\\t"; break;
                    case '\r': out += "\\r"; break;
                    default:
                        if (static_cast<unsigned char>(c) < 0x20) {
                            char buf[8];
                            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                            out += buf;
                        } else {
                            out += c;
                        }
                }
            }
            out += '"';
            break;
        }
        case Json::Type::Array: {
            out += '[';
            for (std::size_t i = 0; i < json.array.size(); ++i) {
                if (i) out += ',';
                dumpJsonInto(json.array[i], out);
            }
            out += ']';
            break;
        }
        case Json::Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& [key, value] : json.object) {
                if (!first) out += ',';
                first = false;
                dumpJsonInto(Json::makeString(key), out);
                out += ':';
                dumpJsonInto(value, out);
            }
            out += '}';
            break;
        }
    }
}
Json keyJson(FixtureId fixture, const std::string& attribute) {
    Json j = Json::makeObject();
    j.object["fixture"] = Json::makeNumber(fixture);
    j.object["attribute"] = Json::makeString(attribute);
    return j;
}
} // namespace

std::string Prog13Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(13);
    root.object["prog12"] = Json::makeString(prog12.toJson());

    Json relativeJson = Json::makeObject();
    relativeJson.object["enabled"] = Json::makeBool(relative.enabled);
    relativeJson.object["masterScale"] =
        Json::makeNumber(relative.masterScale);
    Json offsets = Json::makeArray();
    for (const RelativeOffset& o : relative.list()) {
        Json j = keyJson(o.fixture, o.attribute);
        j.object["offset"] = Json::makeNumber(o.offset);
        offsets.array.push_back(std::move(j));
    }
    relativeJson.object["offsets"] = std::move(offsets);
    root.object["relative"] = std::move(relativeJson);

    Json partsJson = Json::makeObject();
    Json partList = Json::makeArray();
    for (const CuePart& part : parts.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(part.id);
        j.object["name"] = Json::makeString(part.name);
        j.object["fade"] = Json::makeNumber(part.fade);
        j.object["delay"] = Json::makeNumber(part.delay);
        j.object["locked"] = Json::makeBool(part.locked);
        j.object["notes"] = Json::makeString(part.notes);
        partList.array.push_back(std::move(j));
    }
    partsJson.object["parts"] = std::move(partList);
    Json assignments = Json::makeArray();
    for (const auto& [key, partId] : parts.assignments()) {
        Json j = keyJson(key.first, key.second);
        j.object["part"] = Json::makeNumber(partId);
        assignments.array.push_back(std::move(j));
    }
    partsJson.object["assignments"] = std::move(assignments);
    root.object["parts"] = std::move(partsJson);

    Json aliasesJson = Json::makeArray();
    for (const auto& [alias, fixture] : aliases.all()) {
        Json j = Json::makeObject();
        j.object["alias"] = Json::makeString(alias);
        j.object["fixture"] = Json::makeNumber(fixture);
        aliasesJson.array.push_back(std::move(j));
    }
    root.object["aliases"] = std::move(aliasesJson);

    Json checksJson = Json::makeArray();
    for (const ProgrammerCheck& check : checks.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(check.id);
        j.object["name"] = Json::makeString(check.name);
        j.object["kind"] = Json::makeString(checkKindName(check.kind));
        j.object["attribute"] = Json::makeString(check.attribute);
        j.object["threshold"] = Json::makeNumber(check.threshold);
        Json fixtures = Json::makeArray();
        for (FixtureId id : check.fixtures)
            fixtures.array.push_back(Json::makeNumber(id));
        j.object["fixtures"] = std::move(fixtures);
        j.object["activeOnly"] = Json::makeBool(check.activeOnly);
        j.object["enabled"] = Json::makeBool(check.enabled);
        j.object["severity"] =
            Json::makeString(checkSeverityName(check.severity));
        j.object["notes"] = Json::makeString(check.notes);
        checksJson.array.push_back(std::move(j));
    }
    root.object["checks"] = std::move(checksJson);

    Json mirrorsJson = Json::makeObject();
    Json pairList = Json::makeArray();
    for (const MirrorPair& pair : mirrors.pairs()) {
        Json j = Json::makeObject();
        j.object["left"] = Json::makeNumber(pair.left);
        j.object["right"] = Json::makeNumber(pair.right);
        pairList.array.push_back(std::move(j));
    }
    mirrorsJson.object["pairs"] = std::move(pairList);
    Json inverted = Json::makeArray();
    for (const std::string& attr : mirrors.invertedAttributes)
        inverted.array.push_back(Json::makeString(attr));
    mirrorsJson.object["inverted"] = std::move(inverted);
    root.object["mirrors"] = std::move(mirrorsJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog13Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog13: malformed JSON");
    const Json* prog12Json = root->find("prog12");
    if (prog12Json == nullptr || prog12Json->type != Json::Type::String)
        return fail("prog13: missing prog12 document");

    // Build into a scratch desk first: malformed input (including a
    // malformed nested prog12 document) mutates nothing.
    Prog13Desk scratch;
    std::string nestedError;
    if (!scratch.prog12.fromJson(prog12Json->str, &nestedError))
        return fail("prog13: nested prog12 invalid: " + nestedError);

    if (const Json* rel = root->find("relative");
        rel && rel->type == Json::Type::Object) {
        if (const Json* v = rel->find("enabled"))
            scratch.relative.enabled = v->flag(true);
        if (const Json* v = rel->find("masterScale"))
            scratch.relative.setMasterScale(v->num(1.0));
        if (const Json* list = rel->find("offsets");
            list && list->type == Json::Type::Array) {
            std::map<std::pair<FixtureId, std::string>, double> all;
            for (const Json& item : list->array) {
                FixtureId fixture = 0;
                std::string attr;
                double offset = 0.0;
                if (const Json* v = item.find("fixture"))
                    fixture = static_cast<FixtureId>(v->num());
                if (const Json* v = item.find("attribute"))
                    attr = v->text();
                if (const Json* v = item.find("offset")) offset = v->num();
                all[{fixture, attr}] = offset;
            }
            scratch.relative.setAll(std::move(all));
        }
    }
    if (const Json* partsJson = root->find("parts");
        partsJson && partsJson->type == Json::Type::Object) {
        std::map<int, CuePart> partMap;
        if (const Json* list = partsJson->find("parts");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                CuePart part;
                if (const Json* v = item.find("id"))
                    part.id = static_cast<int>(v->num());
                if (const Json* v = item.find("name")) part.name = v->text();
                if (const Json* v = item.find("fade")) part.fade = v->num();
                if (const Json* v = item.find("delay")) part.delay = v->num();
                if (const Json* v = item.find("locked"))
                    part.locked = v->flag();
                if (const Json* v = item.find("notes"))
                    part.notes = v->text();
                if (part.id > 0) partMap[part.id] = std::move(part);
            }
        std::map<std::pair<FixtureId, std::string>, int> assignments;
        if (const Json* list = partsJson->find("assignments");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                FixtureId fixture = 0;
                std::string attr;
                int partId = 0;
                if (const Json* v = item.find("fixture"))
                    fixture = static_cast<FixtureId>(v->num());
                if (const Json* v = item.find("attribute"))
                    attr = v->text();
                if (const Json* v = item.find("part"))
                    partId = static_cast<int>(v->num());
                assignments[{fixture, attr}] = partId;
            }
        scratch.parts.setAll(std::move(partMap), std::move(assignments));
    }
    if (const Json* list = root->find("aliases");
        list && list->type == Json::Type::Array) {
        std::map<std::string, FixtureId> all;
        for (const Json& item : list->array) {
            std::string alias;
            FixtureId fixture = 0;
            if (const Json* v = item.find("alias")) alias = v->text();
            if (const Json* v = item.find("fixture"))
                fixture = static_cast<FixtureId>(v->num());
            all[alias] = fixture;
        }
        scratch.aliases.setAll(std::move(all));
    }
    if (const Json* list = root->find("checks");
        list && list->type == Json::Type::Array) {
        std::map<int, ProgrammerCheck> all;
        for (const Json& item : list->array) {
            ProgrammerCheck check;
            if (const Json* v = item.find("id"))
                check.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) check.name = v->text();
            if (const Json* v = item.find("kind"))
                if (auto kind = checkKindFromName(v->text()))
                    check.kind = *kind;
            if (const Json* v = item.find("attribute"))
                check.attribute = v->text();
            if (const Json* v = item.find("threshold"))
                check.threshold = v->num(1.0);
            if (const Json* v = item.find("fixtures");
                v && v->type == Json::Type::Array)
                for (const Json& id : v->array)
                    check.fixtures.push_back(
                        static_cast<FixtureId>(id.num()));
            if (const Json* v = item.find("activeOnly"))
                check.activeOnly = v->flag(true);
            if (const Json* v = item.find("enabled"))
                check.enabled = v->flag(true);
            if (const Json* v = item.find("severity"))
                if (auto severity = checkSeverityFromName(v->text()))
                    check.severity = *severity;
            if (const Json* v = item.find("notes")) check.notes = v->text();
            if (check.id > 0) all[check.id] = std::move(check);
        }
        scratch.checks.setChecks(std::move(all));
    }
    if (const Json* mirrorsJson = root->find("mirrors");
        mirrorsJson && mirrorsJson->type == Json::Type::Object) {
        std::map<FixtureId, FixtureId> pairMap;
        if (const Json* list = mirrorsJson->find("pairs");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                FixtureId left = 0, right = 0;
                if (const Json* v = item.find("left"))
                    left = static_cast<FixtureId>(v->num());
                if (const Json* v = item.find("right"))
                    right = static_cast<FixtureId>(v->num());
                pairMap[left] = right;
            }
        std::set<std::string> inverted;
        if (const Json* list = mirrorsJson->find("inverted");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) inverted.insert(item.text());
        scratch.mirrors.setAll(std::move(pairMap), std::move(inverted));
    }

    *this = std::move(scratch);
    if (error) error->clear();
    return true;
}

} // namespace lumen::prog13
