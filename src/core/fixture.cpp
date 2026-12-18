#include "lumen/core/fixture.hpp"
#include <algorithm>
#include <climits>
#include <set>
#include <string_view>
#include <utility>

namespace lumen::core {
namespace {

// Per-operation footprint memo: profiles/modes repeat across fixtures, so
// footprintOf (profile map lookup + mode scan + channel sum) is paid once
// per distinct profile/mode instead of once per fixture pair. Keys are
// views into fixture strings that outlive the operation; compared by value.
struct FootprintCache {
    const PatchManager& pm;
    struct Entry { std::string_view profile, mode; int fp; };
    std::vector<Entry> entries{};
    int of(const FixtureInstance& f) {
        for (const auto& e : entries)
            if (e.profile == f.profileId && e.mode == f.modeName) return e.fp;
        const int fp = pm.footprintOf(f);
        entries.push_back({f.profileId, f.modeName, fp});
        return fp;
    }
};

bool overlaps(const FixtureInstance& a, int afp, const FixtureInstance& b, int bfp) {
    return (long long)a.address < (long long)b.address + bfp &&
           (long long)b.address < (long long)a.address + afp;
}

// validateFixture semantics against `against` (minus ignoreId, 0 = none)
// plus `priorCount` not-yet-inserted batch fixtures, without copying the
// fixture map. Error precedence/messages identical to the original:
// id, duplicate, unknown profile/mode, universe, address range, then
// collision with the smallest-id overlapping fixture.
PatchResult validateAgainst(const FixtureInstance& f,
                            const std::map<int, FixtureInstance>& against,
                            int ignoreId, const FixtureInstance* prior,
                            std::size_t priorCount, FootprintCache& cache) {
    if (f.id <= 0) return PatchResult::fail("fixture id must be > 0");
    bool dup = f.id != ignoreId && against.count(f.id) != 0;
    for (std::size_t i = 0; i < priorCount && !dup; ++i) dup = prior[i].id == f.id;
    if (dup) return PatchResult::fail("fixture " + std::to_string(f.id) + " already patched");
    const int fp = cache.of(f);
    if (fp < 0) return PatchResult::fail("unknown profile/mode: " + f.profileId + "/" + f.modeName);
    if (f.universe < 1) return PatchResult::fail("universe must be >= 1");
    if (f.address < 1 || fp < 1 || fp > 512 || f.address > 513 - fp)
        return PatchResult::fail("address " + std::to_string(f.address) + " + footprint " +
                                 std::to_string(fp) + " exceeds universe");
    bool found = false;
    int collider = 0;
    for (const auto& [id, other] : against) { // id order: first hit is smallest
        if (id == ignoreId || other.universe != f.universe) continue;
        const int ofp = cache.of(other);
        if (ofp >= 0 && overlaps(f, fp, other, ofp)) { found = true; collider = id; break; }
    }
    for (std::size_t i = 0; i < priorCount; ++i) {
        const FixtureInstance& other = prior[i];
        if (other.universe != f.universe || (found && other.id >= collider)) continue;
        const int ofp = cache.of(other);
        if (ofp >= 0 && overlaps(f, fp, other, ofp)) { found = true; collider = other.id; }
    }
    if (found)
        return PatchResult::fail("collision with fixture " + std::to_string(collider) +
                                 " in universe " + std::to_string(f.universe));
    return PatchResult::success();
}

} // namespace

int FixtureMode::footprint() const {
    int n = 0; for (const auto& c : channels) n += c.byteWidth(); return n;
}
int FixtureMode::attributeOffset(const std::string& attribute) const {
    int off = 0;
    for (const auto& c : channels) {
        if (c.attribute == attribute) return off;
        off += c.byteWidth();
    }
    return -1;
}
const ChannelDef* FixtureMode::findAttribute(const std::string& attribute) const {
    for (const auto& c : channels) if (c.attribute == attribute) return &c;
    return nullptr;
}
const FixtureMode* FixtureProfile::findMode(const std::string& modeName) const {
    for (const auto& m : modes) if (m.name == modeName) return &m;
    return nullptr;
}

PatchResult PatchManager::addProfile(FixtureProfile profile) {
    if (profile.id.empty()) return PatchResult::fail("profile id is empty");
    if (profile.modes.empty()) return PatchResult::fail("profile " + profile.id + " has no modes");
    std::set<std::string> modeNames;
    for (const auto& m : profile.modes) {
        if (m.name.empty() || !modeNames.insert(m.name).second)
            return PatchResult::fail("duplicate/empty mode name in " + profile.id);
        if (m.channels.empty()) return PatchResult::fail("mode " + m.name + " has no channels");
        std::set<std::string> attrs;
        for (const auto& c : m.channels) {
            if (c.attribute.empty() || !attrs.insert(c.attribute).second)
                return PatchResult::fail("duplicate/empty attribute in mode " + m.name);
            if (c.bits != 8 && c.bits != 16 && c.bits != 24 && c.bits != 32)
                return PatchResult::fail("attribute " + c.attribute + " has invalid bits");
        }
        if (m.footprint() > 512) return PatchResult::fail("mode " + m.name + " footprint > 512");
    }
    profiles_[profile.id] = std::move(profile);
    return PatchResult::success();
}
const FixtureProfile* PatchManager::profile(const std::string& id) const {
    auto it = profiles_.find(id); return it == profiles_.end() ? nullptr : &it->second;
}
std::vector<FixtureProfile> PatchManager::profiles() const {
    std::vector<FixtureProfile> out; out.reserve(profiles_.size());
    for (const auto& [_, p] : profiles_) out.push_back(p);
    return out;
}
int PatchManager::footprintOf(const FixtureInstance& f) const {
    const FixtureProfile* p = profile(f.profileId);
    if (!p) return -1;
    const FixtureMode* m = p->findMode(f.modeName);
    return m ? m->footprint() : -1;
}

PatchResult PatchManager::validateFixture(const FixtureInstance& f,
                                          const std::map<int, FixtureInstance>& against) const {
    FootprintCache cache{*this};
    return validateAgainst(f, against, 0, nullptr, 0, cache);
}
void PatchManager::pushUndo() {
    undoStack_.push_back(State{fixtures_, groups_});
    if (undoStack_.size() > 200) undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
}
PatchResult PatchManager::patch(FixtureInstance fixture) {
    if (auto r = validateFixture(fixture, fixtures_); !r.ok) return r;
    pushUndo();
    fixtures_[fixture.id] = std::move(fixture);
    return PatchResult::success();
}
PatchResult PatchManager::patchBatch(const std::vector<FixtureInstance>& fixtures) {
    // Validate against current fixtures + earlier batch entries in place
    // (no trial copy of the whole map); insert only if all pass (atomic).
    FootprintCache cache{*this};
    for (std::size_t i = 0; i < fixtures.size(); ++i)
        if (auto r = validateAgainst(fixtures[i], fixtures_, 0, fixtures.data(), i, cache); !r.ok)
            return r; // atomic: nothing applied
    pushUndo();
    for (const auto& f : fixtures) fixtures_[f.id] = f;
    return PatchResult::success();
}
PatchResult PatchManager::unpatch(int fixtureId) {
    if (!fixtures_.count(fixtureId)) return PatchResult::fail("no fixture " + std::to_string(fixtureId));
    pushUndo();
    fixtures_.erase(fixtureId);
    for (auto& [_, g] : groups_)
        g.fixtureIds.erase(std::remove(g.fixtureIds.begin(), g.fixtureIds.end(), fixtureId), g.fixtureIds.end());
    return PatchResult::success();
}
PatchResult PatchManager::move(int fixtureId, int universe, int address) {
    auto it = fixtures_.find(fixtureId);
    if (it == fixtures_.end()) return PatchResult::fail("no fixture " + std::to_string(fixtureId));
    FixtureInstance moved = it->second;
    moved.universe = universe; moved.address = address;
    FootprintCache cache{*this};
    if (auto r = validateAgainst(moved, fixtures_, fixtureId, nullptr, 0, cache); !r.ok) return r;
    pushUndo();
    fixtures_[fixtureId] = moved;
    return PatchResult::success();
}
PatchResult PatchManager::duplicate(int sourceId, int newId, int universe, int address) {
    auto it = fixtures_.find(sourceId);
    if (it == fixtures_.end()) return PatchResult::fail("no fixture " + std::to_string(sourceId));
    FixtureInstance copy = it->second;
    copy.id = newId; copy.universe = universe; copy.address = address;
    return patch(std::move(copy));
}
PatchResult PatchManager::rename(int fixtureId, std::string name) {
    if (!fixtures_.count(fixtureId)) return PatchResult::fail("no fixture " + std::to_string(fixtureId));
    pushUndo(); fixtures_[fixtureId].name = std::move(name); return PatchResult::success();
}
const FixtureInstance* PatchManager::fixture(int id) const {
    auto it = fixtures_.find(id); return it == fixtures_.end() ? nullptr : &it->second;
}
std::vector<FixtureInstance> PatchManager::fixtures() const {
    std::vector<FixtureInstance> out; out.reserve(fixtures_.size());
    for (const auto& [_, f] : fixtures_) out.push_back(f);
    return out;
}
std::array<int, 512> PatchManager::occupancy(int universe) const {
    std::array<int, 512> occ{}; occ.fill(0);
    FootprintCache cache{*this};
    for (const auto& [id, f] : fixtures_) {
        if (f.universe != universe) continue;
        const int fp = cache.of(f);
        // KC7: setState can force address<1 (or >512); never index OOB.
        if (fp < 1 || f.address < 1 || f.address > 512) continue;
        const int count = std::min(fp, 513 - f.address);
        for (int i = 0; i < count; ++i)
            occ[static_cast<std::size_t>(f.address + i - 1)] = id;
    }
    return occ;
}
bool PatchManager::isFree(int universe, int address, int footprint, int ignoreFixtureId) const {
    if (address < 1 || footprint < 1 || footprint > 512 || address > 513 - footprint) return false;
    const auto occ = occupancy(universe);
    for (int i = 0; i < footprint; ++i) {
        const int occupant = occ[static_cast<std::size_t>(address + i - 1)];
        if (occupant != 0 && occupant != ignoreFixtureId) return false;
    }
    return true;
}
int PatchManager::findFreeAddress(int universe, int footprint) const {
    if (footprint < 1 || footprint > 512) return -1;
    // One occupancy build + sliding window (was: rebuild per candidate).
    // Same result as scanning isFree(): first run of `footprint` free slots.
    const auto occ = occupancy(universe);
    int occupied = 0;
    for (int i = 0; i < footprint; ++i) occupied += occ[static_cast<std::size_t>(i)] != 0;
    if (occupied == 0) return 1;
    for (int a = 2; a <= 513 - footprint; ++a) {
        occupied -= occ[static_cast<std::size_t>(a - 2)] != 0;
        occupied += occ[static_cast<std::size_t>(a + footprint - 2)] != 0;
        if (occupied == 0) return a;
    }
    return -1;
}
std::vector<std::string> PatchManager::validate() const {
    // O(fixtures x footprint + universes x 512), no per-fixture map copies.
    // Per universe, each slot records the two smallest occupant ids, so a
    // fixture's collider is the smallest-id overlapping other fixture --
    // exactly what the old validate-against-rest scan reported (an overlap
    // always covers a slot inside the fixture's own in-range span, even if
    // the other fixture starts before 1 or extends past 512).
    struct Entry { int id; const FixtureInstance* f; int fp; };
    std::vector<Entry> entries{};
    entries.reserve(fixtures_.size());
    FootprintCache cache{*this};
    for (const auto& [id, f] : fixtures_) entries.push_back({id, &f, cache.of(f)});
    const std::size_t n = entries.size();
    std::vector<int> collider(n, 0);
    std::vector<char> hasCollider(n, 0);
    std::vector<std::size_t> order(n);
    for (std::size_t i = 0; i < n; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return entries[a].f->universe < entries[b].f->universe;
    });
    for (std::size_t g = 0; g < n;) {
        std::size_t h = g + 1;
        while (h < n && entries[order[h]].f->universe == entries[order[g]].f->universe) ++h;
        std::array<std::pair<int, int>, 512> occ;
        occ.fill({INT_MAX, INT_MAX});
        for (std::size_t k = g; k < h; ++k) {
            const Entry& e = entries[order[k]];
            if (e.fp < 1) continue; // unknown profile/mode never collides
            const long long lo = std::max<long long>(e.f->address, 1);
            const long long hi = std::min<long long>((long long)e.f->address + e.fp - 1, 512);
            for (long long s = lo; s <= hi; ++s) {
                auto& slot = occ[static_cast<std::size_t>(s - 1)];
                if (e.id < slot.first) { slot.second = slot.first; slot.first = e.id; }
                else if (e.id < slot.second) slot.second = e.id;
            }
        }
        for (std::size_t k = g; k < h; ++k) {
            const std::size_t i = order[k];
            const Entry& e = entries[i];
            const FixtureInstance& f = *e.f;
            // Collision is only reached after the scalar checks pass.
            if (f.id <= 0 || e.fp < 0 || f.universe < 1 || f.address < 1 ||
                e.fp > 512 || f.address > 513 - e.fp)
                continue;
            for (int s = f.address; s < f.address + e.fp; ++s) {
                const auto& slot = occ[static_cast<std::size_t>(s - 1)];
                const int cand = slot.first != e.id ? slot.first : slot.second;
                if (cand != INT_MAX && (!hasCollider[i] || cand < collider[i])) {
                    hasCollider[i] = 1;
                    collider[i] = cand;
                }
            }
        }
        g = h;
    }
    std::vector<std::string> problems;
    for (std::size_t i = 0; i < n; ++i) {
        const Entry& e = entries[i];
        const FixtureInstance& f = *e.f;
        std::string error;
        if (f.id <= 0) error = "fixture id must be > 0";
        else if (f.id != e.id && fixtures_.count(f.id))
            error = "fixture " + std::to_string(f.id) + " already patched";
        else if (e.fp < 0) error = "unknown profile/mode: " + f.profileId + "/" + f.modeName;
        else if (f.universe < 1) error = "universe must be >= 1";
        else if (f.address < 1 || e.fp < 1 || e.fp > 512 || f.address > 513 - e.fp)
            error = "address " + std::to_string(f.address) + " + footprint " +
                    std::to_string(e.fp) + " exceeds universe";
        else if (hasCollider[i])
            error = "collision with fixture " + std::to_string(collider[i]) +
                    " in universe " + std::to_string(f.universe);
        if (!error.empty())
            problems.push_back("fixture " + std::to_string(e.id) + ": " + error);
    }
    for (const auto& [gid, g] : groups_)
        for (int fid : g.fixtureIds)
            if (!fixtures_.count(fid))
                problems.push_back("group " + std::to_string(gid) + " references missing fixture " + std::to_string(fid));
    return problems;
}

PatchResult PatchManager::createGroup(int id, std::string name, std::vector<int> fixtureIds) {
    if (id <= 0) return PatchResult::fail("group id must be > 0");
    if (groups_.count(id)) return PatchResult::fail("group " + std::to_string(id) + " already exists");
    for (int fid : fixtureIds)
        if (!fixtures_.count(fid)) return PatchResult::fail("group references missing fixture " + std::to_string(fid));
    pushUndo();
    Group g; g.id = id; g.name = std::move(name);
    for (int fid : fixtureIds)
        if (std::find(g.fixtureIds.begin(), g.fixtureIds.end(), fid) == g.fixtureIds.end())
            g.fixtureIds.push_back(fid);
    groups_[id] = std::move(g);
    return PatchResult::success();
}
PatchResult PatchManager::deleteGroup(int id) {
    if (!groups_.count(id)) return PatchResult::fail("no group " + std::to_string(id));
    pushUndo(); groups_.erase(id); return PatchResult::success();
}
PatchResult PatchManager::addToGroup(int groupId, int fixtureId) {
    if (!groups_.count(groupId)) return PatchResult::fail("no group " + std::to_string(groupId));
    if (!fixtures_.count(fixtureId)) return PatchResult::fail("no fixture " + std::to_string(fixtureId));
    auto& ids = groups_[groupId].fixtureIds;
    if (std::find(ids.begin(), ids.end(), fixtureId) != ids.end()) return PatchResult::success();
    pushUndo(); groups_[groupId].fixtureIds.push_back(fixtureId); return PatchResult::success();
}
PatchResult PatchManager::removeFromGroup(int groupId, int fixtureId) {
    if (!groups_.count(groupId)) return PatchResult::fail("no group " + std::to_string(groupId));
    pushUndo();
    auto& ids = groups_[groupId].fixtureIds;
    ids.erase(std::remove(ids.begin(), ids.end(), fixtureId), ids.end());
    return PatchResult::success();
}
const Group* PatchManager::group(int id) const {
    auto it = groups_.find(id); return it == groups_.end() ? nullptr : &it->second;
}
std::vector<Group> PatchManager::groups() const {
    std::vector<Group> out; out.reserve(groups_.size()); for (const auto& [_, g] : groups_) out.push_back(g); return out;
}

bool PatchManager::undo() {
    if (undoStack_.empty()) return false;
    redoStack_.push_back(State{fixtures_, groups_});
    State s = std::move(undoStack_.back()); undoStack_.pop_back();
    fixtures_ = std::move(s.fixtures); groups_ = std::move(s.groups);
    return true;
}
bool PatchManager::redo() {
    if (redoStack_.empty()) return false;
    undoStack_.push_back(State{fixtures_, groups_});
    State s = std::move(redoStack_.back()); redoStack_.pop_back();
    fixtures_ = std::move(s.fixtures); groups_ = std::move(s.groups);
    return true;
}
void PatchManager::clearHistory() { undoStack_.clear(); redoStack_.clear(); }
void PatchManager::setState(std::vector<FixtureInstance> fixtures, std::vector<Group> groups) {
    fixtures_.clear(); groups_.clear();
    for (auto& f : fixtures) fixtures_[f.id] = std::move(f);
    for (auto& g : groups) groups_[g.id] = std::move(g);
    clearHistory();
}
void PatchManager::clear() { setState({}, {}); }

FixtureProfile makeDimmerProfile() {
    return {"generic-dimmer", "Generic", "Dimmer",
            {{"1ch", {{"DIMMER", 8, 0.0}}}}};
}
FixtureProfile makeRgbwProfile() {
    return {"generic-rgbw", "Generic", "RGBW Wash",
            {{"5ch", {{"DIMMER", 8, 0.0}, {"RED", 8, 0.0}, {"GREEN", 8, 0.0},
                       {"BLUE", 8, 0.0}, {"WHITE", 8, 0.0}}},
             {"4ch", {{"RED", 8, 0.0}, {"GREEN", 8, 0.0}, {"BLUE", 8, 0.0}, {"WHITE", 8, 0.0}}}}};
}
FixtureProfile makeMovingHeadProfile() {
    return {"generic-spot", "Generic", "Moving Spot",
            {{"standard", {{"PAN", 16, 0.5}, {"TILT", 16, 0.5}, {"DIMMER", 8, 0.0},
                            {"SHUTTER", 8, 1.0}, {"RED", 8, 0.0}, {"GREEN", 8, 0.0},
                            {"BLUE", 8, 0.0}, {"ZOOM", 8, 0.5}, {"FOCUS", 8, 0.5}}}}};
}

} // namespace lumen::core
