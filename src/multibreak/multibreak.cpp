// S07.05 multi-break fixture patching — implementation.
// Demo/virtual only: snapshot is in-memory, nothing emits DMX.
#include "lumen/multibreak/multibreak.hpp"

#include <algorithm>
#include <cstdio>
#include <set>
#include <utility>

namespace lumen::multibreak {
namespace {

bool overlaps(int aStart, int aEnd, int bStart, int bEnd) {
    return aStart <= bEnd && bStart <= aEnd;
}

std::string esc(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) out += c;
    }
    return out;
}


}  // namespace

const char* errorName(Error e) {
    switch (e) {
        case Error::Ok: return "ok";
        case Error::UnknownFixture: return "unknown-fixture";
        case Error::UnknownMode: return "unknown-mode";
        case Error::DuplicateBreak: return "duplicate-break";
        case Error::MissingBreak: return "missing-break";
        case Error::UnknownBreak: return "unknown-break";
        case Error::Overlap: return "overlap";
        case Error::Overflow: return "overflow";
        case Error::InvalidAddress: return "invalid-address";
        case Error::InvalidUniverse: return "invalid-universe";
        case Error::DuplicateFixture: return "duplicate-fixture";
        case Error::UnknownInstance: return "unknown-instance";
        case Error::EmptyBatch: return "empty-batch";
        case Error::InvalidValue: return "invalid-value";
        case Error::InvalidTypeDef: return "invalid-type-def";
        case Error::NothingToUndo: return "nothing-to-undo";
        case Error::NothingToRedo: return "nothing-to-redo";
    }
    return "unknown";
}

Result MultiBreakPatch::fail(Error e, std::string msg) {
    lastError_ = e;
    lastMessage_ = std::move(msg);
    return Result{false, e, lastMessage_};
}

const FixtureType* MultiBreakPatch::findType(const std::string& id) const {
    for (const auto& t : types_) if (t.id == id) return &t;
    return nullptr;
}

Result MultiBreakPatch::registerType(const FixtureType& type) {
    auto bad = [&](const std::string& m) { return fail(Error::InvalidTypeDef, m); };
    if (type.id.empty() || type.modes.empty())
        return bad("fixture type needs id and >=1 mode");
    if (findType(type.id))
        return bad("duplicate fixture type: " + type.id);
    std::set<std::string> modeNames;
    for (const auto& mode : type.modes) {
        if (mode.name.empty() || mode.breaks.empty())
            return bad("mode needs name and >=1 break: " + type.id);
        if (!modeNames.insert(mode.name).second)
            return bad("duplicate mode " + mode.name + " in " + type.id);
        std::set<std::string> breakIds;
        for (const auto& b : mode.breaks) {
            if (b.id.empty() || b.footprint < 1 || b.footprint > 512)
                return bad("break footprint must be 1..512: " + type.id +
                           "/" + mode.name + "/" + b.id);
            if (!breakIds.insert(b.id).second)
                return fail(Error::DuplicateBreak,
                            "duplicate break " + b.id + " in " + type.id +
                            "/" + mode.name);
            if (static_cast<int>(b.channels.size()) > b.footprint)
                return bad("channel names exceed footprint: " + b.id);
        }
    }
    types_.push_back(type);
    lastError_ = Error::Ok; lastMessage_.clear();
    return Result{true, Error::Ok, ""};
}

Result MultiBreakPatch::addExisting(const ExistingRange& r) {
    if (r.universe < 1)
        return fail(Error::InvalidUniverse, "existing universe must be >= 1");
    if (r.address < 1 || r.footprint < 1)
        return fail(Error::InvalidAddress, "existing address/footprint invalid");
    if (r.end() > 512)
        return fail(Error::Overflow, "existing range past U" +
                    std::to_string(r.universe) + ".512");
    for (const auto& o : occupancy(r.universe))
        if (overlaps(r.address, r.end(), o.start, o.end))
            return fail(Error::Overlap, "existing range overlaps " + o.label);
    existing_.push_back(r);
    lastError_ = Error::Ok; lastMessage_.clear();
    return Result{true, Error::Ok, ""};
}

const Instance* MultiBreakPatch::findInstance(int id) const {
    for (const auto& i : instances_) if (i.id == id) return &i;
    return nullptr;
}

int MultiBreakPatch::nextInstanceId() const {
    int n = 700;
    for (const auto& i : instances_) n = std::max(n, i.id);
    return n + 1;
}

// Validate a whole set of requests against catalog, existing patch,
// current instances (except ignoreInstanceId, for repatch) and each
// other. On success `built` holds the ready instances; nothing in the
// engine is mutated here, which is what makes batches atomic.
Result MultiBreakPatch::validateRequests(
        const std::vector<PatchRequest>& reqs, int ignoreInstanceId,
        std::vector<Instance>& built) const {
    auto bad = [](Error e, std::string m) { return Result{false, e, std::move(m)}; };
    if (reqs.empty()) return bad(Error::EmptyBatch, "empty patch batch");
    std::set<int> batchIds;
    // Occupied ranges: existing + current instances + this batch so far.
    struct Occ { int universe, start, end; std::string label; };
    std::vector<Occ> occ;
    for (const auto& e : existing_)
        occ.push_back({e.universe, e.address, e.end(), e.label});
    for (const auto& inst : instances_) {
        if (inst.id == ignoreInstanceId) continue;
        for (const auto& b : inst.breaks)
            occ.push_back({b.universe, b.address, b.end(),
                           std::to_string(inst.id) + " " + b.breakId});
    }
    built.clear();
    for (const auto& req : reqs) {
        if (req.instanceId != ignoreInstanceId &&
            (findInstance(req.instanceId) || !batchIds.insert(req.instanceId).second))
            return bad(Error::DuplicateFixture,
                       "fixture id already patched: " +
                       std::to_string(req.instanceId));
        const FixtureType* type = findType(req.typeId);
        if (!type)
            return bad(Error::UnknownFixture, "unknown fixture type: " + req.typeId);
        const ModeDef* mode = nullptr;
        for (const auto& m : type->modes)
            if (m.name == req.modeName) mode = &m;
        if (!mode)
            return bad(Error::UnknownMode, "unknown mode " + req.modeName +
                       " for " + req.typeId);
        std::set<std::string> seen;
        for (const auto& bp : req.breaks) {
            if (!seen.insert(bp.breakId).second)
                return bad(Error::DuplicateBreak,
                           "break patched twice: " + bp.breakId);
            bool known = false;
            for (const auto& bd : mode->breaks)
                if (bd.id == bp.breakId) known = true;
            if (!known)
                return bad(Error::UnknownBreak, "mode " + req.modeName +
                           " has no break " + bp.breakId);
        }
        for (const auto& bd : mode->breaks)
            if (!seen.count(bd.id))
                return bad(Error::MissingBreak,
                           "break not patched: " + bd.id + " (" +
                           req.typeId + "/" + req.modeName + ")");
        Instance inst;
        inst.id = req.instanceId;
        inst.typeId = req.typeId;
        inst.modeName = req.modeName;
        inst.name = req.name.empty() ? type->name : req.name;
        for (const auto& bd : mode->breaks) {  // catalog order, stable
            const BreakPatch* bp = nullptr;
            for (const auto& c : req.breaks)
                if (c.breakId == bd.id) bp = &c;
            if (bp->universe < 1)
                return bad(Error::InvalidUniverse,
                           "universe must be >= 1 (" + bd.id + ")");
            if (bp->address < 1)
                return bad(Error::InvalidAddress,
                           "address must be >= 1 (" + bd.id + ")");
            const int end = bp->address + bd.footprint - 1;
            if (end > 512)
                return bad(Error::Overflow,
                           bd.id + " break " + std::to_string(bd.footprint) +
                           "ch at U" + std::to_string(bp->universe) + "." +
                           std::to_string(bp->address) + " overflows past 512");
            for (const auto& o : occ)
                if (o.universe == bp->universe &&
                    overlaps(bp->address, end, o.start, o.end))
                    return bad(Error::Overlap,
                               bd.id + " break U" +
                               std::to_string(bp->universe) + "." +
                               std::to_string(bp->address) + "-" +
                               std::to_string(end) + " overlaps " + o.label +
                               " (" + std::to_string(o.start) + "-" +
                               std::to_string(o.end) + ")");
            occ.push_back({bp->universe, bp->address, end,
                           std::to_string(req.instanceId) + " " + bd.id});
            PatchedBreak pb;
            pb.breakId = bd.id;
            pb.universe = bp->universe;
            pb.address = bp->address;
            pb.footprint = bd.footprint;
            pb.values.assign(static_cast<std::size_t>(bd.footprint), 0);
            inst.breaks.push_back(std::move(pb));
        }
        built.push_back(std::move(inst));
    }
    return Result{true, Error::Ok, ""};
}

void MultiBreakPatch::commit(std::vector<Instance> next) {
    undoStack_.push_back(instances_);
    if (undoStack_.size() > 100) undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
    instances_ = std::move(next);
    lastError_ = Error::Ok;
    lastMessage_.clear();
}

Result MultiBreakPatch::patch(const PatchRequest& req) {
    return patchBatch({req});
}

Result MultiBreakPatch::patchBatch(const std::vector<PatchRequest>& reqs) {
    std::vector<Instance> built;
    Result r = validateRequests(reqs, -1, built);
    if (!r) return fail(r.error, r.message);
    std::vector<Instance> next = instances_;
    for (auto& b : built) next.push_back(std::move(b));
    commit(std::move(next));
    return Result{true, Error::Ok, ""};
}

Result MultiBreakPatch::unpatch(int instanceId) {
    return unpatchBatch({instanceId});
}

Result MultiBreakPatch::unpatchBatch(const std::vector<int>& ids) {
    if (ids.empty()) return fail(Error::EmptyBatch, "empty unpatch batch");
    std::set<int> seen;
    for (int id : ids) {
        if (!seen.insert(id).second)
            return fail(Error::DuplicateFixture,
                        "id twice in unpatch batch: " + std::to_string(id));
        if (!findInstance(id))
            return fail(Error::UnknownInstance,
                        "no patched fixture " + std::to_string(id));
    }
    std::vector<Instance> next;
    for (const auto& i : instances_)
        if (!seen.count(i.id)) next.push_back(i);
    commit(std::move(next));
    return Result{true, Error::Ok, ""};
}

Result MultiBreakPatch::repatch(int instanceId,
                                const std::vector<BreakPatch>& breaks) {
    const Instance* cur = findInstance(instanceId);
    if (!cur)
        return fail(Error::UnknownInstance,
                    "no patched fixture " + std::to_string(instanceId));
    PatchRequest req{instanceId, cur->typeId, cur->modeName, cur->name, breaks};
    std::vector<Instance> built;
    Result r = validateRequests({req}, instanceId, built);
    if (!r) return fail(r.error, r.message);
    std::vector<Instance> next = instances_;
    for (auto& i : next)
        if (i.id == instanceId) {
            // Keep live values across a move: same breaks, new homes.
            for (auto& nb : built[0].breaks)
                for (const auto& ob : i.breaks)
                    if (ob.breakId == nb.breakId) nb.values = ob.values;
            i = built[0];
        }
    commit(std::move(next));
    return Result{true, Error::Ok, ""};
}

Result MultiBreakPatch::undo() {
    if (undoStack_.empty()) return fail(Error::NothingToUndo, "nothing to undo");
    redoStack_.push_back(instances_);
    instances_ = undoStack_.back();
    undoStack_.pop_back();
    lastError_ = Error::Ok; lastMessage_.clear();
    return Result{true, Error::Ok, ""};
}

Result MultiBreakPatch::redo() {
    if (redoStack_.empty()) return fail(Error::NothingToRedo, "nothing to redo");
    undoStack_.push_back(instances_);
    instances_ = redoStack_.back();
    redoStack_.pop_back();
    lastError_ = Error::Ok; lastMessage_.clear();
    return Result{true, Error::Ok, ""};
}

Result MultiBreakPatch::setBreakValues(
        int instanceId, const std::string& breakId,
        const std::vector<std::uint8_t>& values) {
    for (auto& inst : instances_) {
        if (inst.id != instanceId) continue;
        for (auto& b : inst.breaks) {
            if (b.breakId != breakId) continue;
            if (static_cast<int>(values.size()) > b.footprint)
                return fail(Error::InvalidValue,
                            std::to_string(values.size()) + " values for " +
                            breakId + " break of " +
                            std::to_string(b.footprint) + "ch");
            std::copy(values.begin(), values.end(), b.values.begin());
            lastError_ = Error::Ok; lastMessage_.clear();
            return Result{true, Error::Ok, ""};
        }
        return fail(Error::UnknownBreak,
                    "fixture " + std::to_string(instanceId) +
                    " has no break " + breakId);
    }
    return fail(Error::UnknownInstance,
                "no patched fixture " + std::to_string(instanceId));
}

Result MultiBreakPatch::setDemoValues(int instanceId) {
    const Instance* inst = findInstance(instanceId);
    if (!inst)
        return fail(Error::UnknownInstance,
                    "no patched fixture " + std::to_string(instanceId));
    int bi = 0;
    for (const auto& b : inst->breaks) {
        std::vector<std::uint8_t> v(static_cast<std::size_t>(b.footprint));
        for (int i = 0; i < b.footprint; ++i)
            v[static_cast<std::size_t>(i)] =
                static_cast<std::uint8_t>(255 - ((bi * 64 + i * 7) % 200));
        Result r = setBreakValues(instanceId, b.breakId, v);
        if (!r) return r;
        ++bi;
    }
    return Result{true, Error::Ok, ""};
}

std::vector<OccupancyRange> MultiBreakPatch::occupancy(int universe) const {
    std::vector<OccupancyRange> out;
    for (const auto& e : existing_)
        if (e.universe == universe)
            out.push_back({e.label, "existing", e.address, e.end()});
    for (const auto& inst : instances_)
        for (const auto& b : inst.breaks)
            if (b.universe == universe)
                out.push_back({std::to_string(inst.id) + " " + b.breakId,
                               "break", b.address, b.end()});
    std::sort(out.begin(), out.end(),
              [](const OccupancyRange& a, const OccupancyRange& b) {
                  return a.start < b.start;
              });
    return out;
}

int MultiBreakPatch::usedChannels(int universe) const {
    int n = 0;
    for (const auto& o : occupancy(universe)) n += o.end - o.start + 1;
    return n;
}

std::vector<int> MultiBreakPatch::universes() const {
    std::set<int> us;
    for (const auto& e : existing_) us.insert(e.universe);
    for (const auto& inst : instances_)
        for (const auto& b : inst.breaks) us.insert(b.universe);
    if (us.empty()) us.insert(1);
    return {us.begin(), us.end()};
}

std::map<int, std::array<std::uint8_t, 512>>
MultiBreakPatch::snapshot() const {
    std::map<int, std::array<std::uint8_t, 512>> out;
    for (const auto& inst : instances_)
        for (const auto& b : inst.breaks) {
            auto& uni = out[b.universe];  // zero-initialised
            for (int i = 0; i < b.footprint; ++i)
                uni[static_cast<std::size_t>(b.address - 1 + i)] =
                    b.values[static_cast<std::size_t>(i)];
        }
    return out;
}

std::string MultiBreakPatch::stateJson() const {
    std::string j = "{\"types\":[";
    bool first = true;
    for (const auto& t : types_) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":\"" + esc(t.id) + "\",\"name\":\"" + esc(t.name) +
             "\",\"modes\":[";
        bool fm = true;
        for (const auto& m : t.modes) {
            if (!fm) j += ",";
            fm = false;
            j += "{\"name\":\"" + esc(m.name) + "\",\"breaks\":[";
            bool fb = true;
            for (const auto& b : m.breaks) {
                if (!fb) j += ",";
                fb = false;
                j += "{\"id\":\"" + esc(b.id) + "\",\"footprint\":" +
                     std::to_string(b.footprint) + "}";
            }
            j += "]}";
        }
        j += "]}";
    }
    j += "],\"existing\":[";
    first = true;
    for (const auto& e : existing_) {
        if (!first) j += ",";
        first = false;
        j += "{\"label\":\"" + esc(e.label) + "\",\"universe\":" +
             std::to_string(e.universe) + ",\"address\":" +
             std::to_string(e.address) + ",\"footprint\":" +
             std::to_string(e.footprint) + ",\"end\":" +
             std::to_string(e.end()) + "}";
    }
    j += "],\"instances\":[";
    first = true;
    for (const auto& inst : instances_) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + std::to_string(inst.id) + ",\"type\":\"" +
             esc(inst.typeId) + "\",\"mode\":\"" + esc(inst.modeName) +
             "\",\"name\":\"" + esc(inst.name) + "\",\"breaks\":[";
        bool fb = true;
        for (const auto& b : inst.breaks) {
            if (!fb) j += ",";
            fb = false;
            int nz = 0;
            for (auto v : b.values) if (v) ++nz;
            j += "{\"id\":\"" + esc(b.breakId) + "\",\"universe\":" +
                 std::to_string(b.universe) + ",\"address\":" +
                 std::to_string(b.address) + ",\"footprint\":" +
                 std::to_string(b.footprint) + ",\"end\":" +
                 std::to_string(b.end()) + ",\"nonzero\":" +
                 std::to_string(nz) + ",\"firstValue\":" +
                 std::to_string(b.values.empty() ? 0 : b.values[0]) + "}";
        }
        j += "]}";
    }
    j += "],\"occupancy\":[";
    first = true;
    for (int u : universes()) {
        if (!first) j += ",";
        first = false;
        const int used = usedChannels(u);
        j += "{\"universe\":" + std::to_string(u) + ",\"used\":" +
             std::to_string(used) + ",\"free\":" + std::to_string(512 - used) +
             ",\"ranges\":[";
        bool fr = true;
        for (const auto& o : occupancy(u)) {
            if (!fr) j += ",";
            fr = false;
            j += "{\"label\":\"" + esc(o.label) + "\",\"kind\":\"" + o.kind +
                 "\",\"start\":" + std::to_string(o.start) + ",\"end\":" +
                 std::to_string(o.end) + "}";
        }
        j += "]}";
    }
    j += "],\"snapshot\":[";
    first = true;
    for (const auto& [u, slots] : snapshot()) {
        if (!first) j += ",";
        first = false;
        int nz = 0;
        unsigned checksum = 0;
        for (int i = 0; i < 512; ++i) {
            if (slots[static_cast<std::size_t>(i)]) ++nz;
            checksum = checksum * 31u + slots[static_cast<std::size_t>(i)];
        }
        char hex[16];
        std::snprintf(hex, sizeof hex, "%08x", checksum);
        j += "{\"universe\":" + std::to_string(u) + ",\"nonzero\":" +
             std::to_string(nz) + ",\"checksum\":\"" + hex + "\"}";
    }
    j += "],\"canUndo\":" + std::string(canUndo() ? "true" : "false") +
         ",\"canRedo\":" + std::string(canRedo() ? "true" : "false") +
         ",\"nextId\":" + std::to_string(nextInstanceId()) +
         ",\"errorCode\":\"" + errorName(lastError_) +
         "\",\"disclaimer\":\"Multi-break demo/virtuale: snapshot DMX in "
         "memoria, nessun output fisico. Tipi generici originali.\"}";
    return j;
}

MultiBreakPatch makeDemo() {
    MultiBreakPatch p;
    p.registerType({"lumen-pixelbar-x", "Lumen PixelBar X (demo)", {
        {"Main+Pixel", {{"main", 16, {}}, {"pixel", 48, {}}, {"aux", 4, {}}}},
        {"MainOnly", {{"main", 16, {}}}}}});
    p.registerType({"lumen-spot-dual", "Lumen Spot Dual (demo)", {
        {"Standard", {{"main", 20, {}}, {"aux", 8, {}}}}}});
    p.registerType({"lumen-wash-quad", "Lumen Wash Quad (demo)", {
        {"Cells", {{"main", 24, {}}, {"cells", 36, {}}}}}});
    // Pre-existing rig the new breaks must not collide with.
    p.addExisting({"101 Beam esistente", 1, 1, 16});
    p.addExisting({"201 Wash esistente", 2, 1, 24});
    return p;
}

}  // namespace lumen::multibreak

// ---- C ABI ----
namespace {
using lumen::multibreak::BreakPatch;
using lumen::multibreak::MultiBreakPatch;
using lumen::multibreak::PatchRequest;

MultiBreakPatch* as(void* p) { return static_cast<MultiBreakPatch*>(p); }

bool parseBreaks(const char* spec, std::vector<BreakPatch>& out) {
    if (!spec || !*spec) return false;
    std::string s(spec);
    std::size_t pos = 0;
    while (pos <= s.size()) {
        std::size_t comma = s.find(',', pos);
        std::string tok = s.substr(pos, comma == std::string::npos
                                            ? std::string::npos : comma - pos);
        std::size_t c1 = tok.find(':'), c2 = tok.rfind(':');
        if (c1 == std::string::npos || c1 == c2) return false;
        BreakPatch bp;
        bp.breakId = tok.substr(0, c1);
        try {
            bp.universe = std::stoi(tok.substr(c1 + 1, c2 - c1 - 1));
            bp.address = std::stoi(tok.substr(c2 + 1));
        } catch (...) { return false; }
        out.push_back(bp);
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return !out.empty();
}

thread_local std::string g_json;
thread_local std::string g_err;
}  // namespace

extern "C" {

void* lumen_multibreak_create_demo() {
    return new MultiBreakPatch(lumen::multibreak::makeDemo());
}
void lumen_multibreak_destroy(void* eng) { delete as(eng); }

const char* lumen_multibreak_state_json(void* eng) {
    if (!eng) return "{}";
    g_json = as(eng)->stateJson();
    return g_json.c_str();
}
const char* lumen_multibreak_last_error(void* eng) {
    if (!eng) return "no engine";
    g_err = as(eng)->lastMessage();
    return g_err.c_str();
}
int lumen_multibreak_last_error_code(void* eng) {
    return eng ? static_cast<int>(as(eng)->lastError()) : -1;
}
int lumen_multibreak_patch(void* eng, int id, const char* type,
                           const char* mode, const char* name,
                           const char* breaksSpec) {
    if (!eng || !type || !mode) return 0;
    std::vector<BreakPatch> breaks;
    if (!parseBreaks(breaksSpec, breaks)) return 0;
    PatchRequest req{id, type, mode, name ? name : "", breaks};
    return as(eng)->patch(req) ? 1 : 0;
}
int lumen_multibreak_patch_batch(void* eng, const char* batchSpec) {
    if (!eng || !batchSpec || !*batchSpec) return 0;
    std::vector<PatchRequest> reqs;
    std::string s(batchSpec);
    std::size_t pos = 0;
    while (pos <= s.size()) {
        std::size_t semi = s.find(';', pos);
        std::string tok = s.substr(pos, semi == std::string::npos
                                            ? std::string::npos : semi - pos);
        // id|type|mode|name|breaks
        std::vector<std::string> f;
        std::size_t p2 = 0;
        while (true) {
            std::size_t bar = tok.find('|', p2);
            f.push_back(tok.substr(p2, bar == std::string::npos
                                           ? std::string::npos : bar - p2));
            if (bar == std::string::npos) break;
            p2 = bar + 1;
        }
        if (f.size() != 5) return 0;
        PatchRequest req;
        try { req.instanceId = std::stoi(f[0]); } catch (...) { return 0; }
        req.typeId = f[1]; req.modeName = f[2]; req.name = f[3];
        if (!parseBreaks(f[4].c_str(), req.breaks)) return 0;
        reqs.push_back(req);
        if (semi == std::string::npos) break;
        pos = semi + 1;
    }
    return as(eng)->patchBatch(reqs) ? 1 : 0;
}
int lumen_multibreak_unpatch(void* eng, int id) {
    return eng && as(eng)->unpatch(id) ? 1 : 0;
}
int lumen_multibreak_unpatch_batch(void* eng, const char* idsCsv) {
    if (!eng || !idsCsv || !*idsCsv) return 0;
    std::vector<int> ids;
    std::string s(idsCsv);
    std::size_t pos = 0;
    while (pos <= s.size()) {
        std::size_t comma = s.find(',', pos);
        std::string tok = s.substr(pos, comma == std::string::npos
                                            ? std::string::npos : comma - pos);
        try { ids.push_back(std::stoi(tok)); } catch (...) { return 0; }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return as(eng)->unpatchBatch(ids) ? 1 : 0;
}
int lumen_multibreak_repatch(void* eng, int id, const char* breaksSpec) {
    if (!eng) return 0;
    std::vector<BreakPatch> breaks;
    if (!parseBreaks(breaksSpec, breaks)) return 0;
    return as(eng)->repatch(id, breaks) ? 1 : 0;
}
int lumen_multibreak_undo(void* eng) { return eng && as(eng)->undo() ? 1 : 0; }
int lumen_multibreak_redo(void* eng) { return eng && as(eng)->redo() ? 1 : 0; }
int lumen_multibreak_set_values(void* eng, int id, const char* breakId,
                                const char* valuesCsv) {
    if (!eng || !breakId || !valuesCsv) return 0;
    std::vector<std::uint8_t> vals;
    std::string s(valuesCsv);
    if (!s.empty()) {
        std::size_t pos = 0;
        while (pos <= s.size()) {
            std::size_t comma = s.find(',', pos);
            std::string tok = s.substr(pos, comma == std::string::npos
                                                ? std::string::npos : comma - pos);
            int v = 0;
            try { v = std::stoi(tok); } catch (...) { return 0; }
            if (v < 0 || v > 255) return 0;
            vals.push_back(static_cast<std::uint8_t>(v));
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
    }
    return as(eng)->setBreakValues(id, breakId, vals) ? 1 : 0;
}
int lumen_multibreak_demo_values(void* eng, int id) {
    return eng && as(eng)->setDemoValues(id) ? 1 : 0;
}

}  // extern "C"
