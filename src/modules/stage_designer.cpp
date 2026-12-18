#include "lumen/modules/stage_designer.hpp"
#include "lumen/core/json.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::modules {
namespace json = lumen::core::json;

const char* toString(StageObjectKind k) {
    switch (k) {
        case StageObjectKind::Stage: return "stage";
        case StageObjectKind::Truss: return "truss";
        case StageObjectKind::Tower: return "tower";
        case StageObjectKind::Pedana: return "pedana";
        case StageObjectKind::Quinta: return "quinta";
        case StageObjectKind::LedWall: return "led-wall";
        case StageObjectKind::FixturePlaceholder: return "fixture";
        case StageObjectKind::Generic: return "generic";
    }
    return "generic";
}
std::optional<StageObjectKind> stageObjectKindFromString(const std::string& s) {
    for (auto k : {StageObjectKind::Stage, StageObjectKind::Truss, StageObjectKind::Tower,
                   StageObjectKind::Pedana, StageObjectKind::Quinta, StageObjectKind::LedWall,
                   StageObjectKind::FixturePlaceholder, StageObjectKind::Generic})
        if (s == toString(k)) return k;
    return std::nullopt;
}

void StageDesigner::pushUndo() {
    undoStack_.push_back({objects_, cameras_, nextId_});
    if (undoStack_.size() > 200) undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
}
const StageObject* StageDesigner::find(std::uint64_t id) const {
    for (auto& o : objects_) if (o.id == id) return &o;
    return nullptr;
}
StageObject* StageDesigner::findMut(std::uint64_t id) {
    for (auto& o : objects_) if (o.id == id) return &o;
    return nullptr;
}

StageResult StageDesigner::addObject(StageObject obj) {
    if (obj.parentId != 0 && !find(obj.parentId)) return {false, "parent not found", 0};
    if (obj.id != 0 && find(obj.id)) return {false, "id already exists", 0};
    if (obj.sizeM.x < 0 || obj.sizeM.y < 0 || obj.sizeM.z < 0) return {false, "negative size", 0};
    pushUndo();
    if (obj.id == 0) obj.id = nextId_++;
    else nextId_ = std::max(nextId_, obj.id + 1);
    if (obj.name.empty()) obj.name = std::string(toString(obj.kind)) + "-" + std::to_string(obj.id);
    objects_.push_back(obj);
    return {true, "", obj.id};
}

std::vector<std::uint64_t> StageDesigner::childrenOf(std::uint64_t id) const {
    std::vector<std::uint64_t> out;
    for (auto& o : objects_) if (o.parentId == id) out.push_back(o.id);
    return out;
}
std::vector<std::uint64_t> StageDesigner::descendantsOf(std::uint64_t id) const {
    std::vector<std::uint64_t> out, stack = childrenOf(id);
    while (!stack.empty()) {
        auto cur = stack.back(); stack.pop_back();
        out.push_back(cur);
        for (auto c : childrenOf(cur)) stack.push_back(c);
    }
    return out;
}

bool StageDesigner::removeObject(std::uint64_t id, bool removeChildren) {
    if (!find(id)) return false;
    pushUndo();
    std::set<std::uint64_t> kill{id};
    if (removeChildren) for (auto d : descendantsOf(id)) kill.insert(d);
    else for (auto& o : objects_) if (o.parentId == id) o.parentId = find(id)->parentId;
    objects_.erase(std::remove_if(objects_.begin(), objects_.end(),
                                  [&](const StageObject& o) { return kill.count(o.id) > 0; }),
                   objects_.end());
    return true;
}

bool StageDesigner::renameObject(std::uint64_t id, std::string name) {
    auto* o = findMut(id); if (!o || name.empty()) return false;
    pushUndo(); o->name = std::move(name); return true;
}
bool StageDesigner::setTransform(std::uint64_t id, const Transform& t) {
    auto* o = findMut(id); if (!o || o->locked) return false;
    pushUndo(); o->transform = t; return true;
}
bool StageDesigner::moveObject(std::uint64_t id, const Vec3& deltaM) {
    auto* o = findMut(id); if (!o || o->locked) return false;
    pushUndo(); o->transform.position = o->transform.position + deltaM; return true;
}
bool StageDesigner::setParent(std::uint64_t id, std::uint64_t parentId) {
    auto* o = findMut(id); if (!o) return false;
    if (parentId == id) return false;
    if (parentId != 0 && !find(parentId)) return false;
    for (auto d : descendantsOf(id)) if (d == parentId) return false; // cycle
    pushUndo(); o->parentId = parentId; return true;
}
bool StageDesigner::setVisible(std::uint64_t id, bool v) {
    auto* o = findMut(id); if (!o) return false; pushUndo(); o->visible = v; return true;
}
bool StageDesigner::setLocked(std::uint64_t id, bool v) {
    auto* o = findMut(id); if (!o) return false; pushUndo(); o->locked = v; return true;
}

std::optional<Transform> StageDesigner::worldTransform(std::uint64_t id) const {
    const StageObject* o = find(id);
    if (!o) return std::nullopt;
    Transform t = o->transform;
    std::uint64_t p = o->parentId;
    int guard = 0;
    while (p != 0 && guard++ < 1000) {
        const StageObject* parent = find(p);
        if (!parent) break;
        t = composeTransform(parent->transform, t);
        p = parent->parentId;
    }
    return t;
}

Aabb StageDesigner::worldBounds(std::uint64_t id) const {
    Aabb box;
    std::vector<std::uint64_t> ids{id};
    for (auto d : descendantsOf(id)) ids.push_back(d);
    for (auto cur : ids) {
        const StageObject* o = find(cur);
        auto wt = worldTransform(cur);
        if (!o || !wt) continue;
        Vec3 h{o->sizeM.x / 2, o->sizeM.y / 2, o->sizeM.z / 2};
        for (int sx : {-1, 1}) for (int sy : {-1, 1}) for (int sz : {-1, 1})
            box.expand(transformPoint(*wt, {h.x * sx, h.y * sy, h.z * sz}));
    }
    return box;
}
Aabb StageDesigner::sceneBounds() const {
    Aabb box;
    for (auto& o : objects_) if (o.parentId == 0) box.expand(worldBounds(o.id));
    return box;
}

void StageDesigner::setGrid(double stepM, bool snapEnabled) {
    gridStepM_ = std::max(0.001, stepM); snap_ = snapEnabled;
}
double StageDesigner::snapValue(double v) const {
    if (!snap_) return v;
    return std::round(v / gridStepM_) * gridStepM_;
}
Vec3 StageDesigner::snapPoint(const Vec3& p) const {
    return {snapValue(p.x), snapValue(p.y), snapValue(p.z)};
}
bool StageDesigner::moveObjectSnapped(std::uint64_t id, const Vec3& newPosM) {
    auto* o = findMut(id); if (!o || o->locked) return false;
    pushUndo(); o->transform.position = snapPoint(newPosM); return true;
}

std::uint64_t StageDesigner::duplicateObject(std::uint64_t id, const Vec3& offsetM) {
    const StageObject* src = find(id);
    if (!src) return 0;
    // Collect subtree in parent-before-child order.
    std::vector<std::uint64_t> order{id};
    for (std::size_t i = 0; i < order.size(); ++i)
        for (auto c : childrenOf(order[i])) order.push_back(c);
    pushUndo();
    std::map<std::uint64_t, std::uint64_t> remap;
    std::uint64_t newRoot = 0;
    // Copy sources first (objects_ will grow).
    std::vector<StageObject> copies;
    for (auto cur : order) copies.push_back(*find(cur));
    for (auto& copy : copies) {
        std::uint64_t oldId = copy.id;
        copy.id = nextId_++;
        remap[oldId] = copy.id;
        if (oldId == id) {
            newRoot = copy.id;
            copy.transform.position = copy.transform.position + offsetM;
            copy.name += " copy";
        } else {
            copy.parentId = remap[copy.parentId];
        }
        objects_.push_back(copy);
    }
    return newRoot;
}

bool StageDesigner::distribute(const std::vector<std::uint64_t>& ids, int axis) {
    if (ids.size() < 3 || axis < 0 || axis > 2) return false;
    std::vector<StageObject*> objs;
    for (auto id : ids) { auto* o = findMut(id); if (!o || o->locked) return false; objs.push_back(o); }
    auto coord = [&](StageObject* o) {
        return axis == 0 ? o->transform.position.x : axis == 1 ? o->transform.position.y
                                                                : o->transform.position.z;
    };
    std::sort(objs.begin(), objs.end(), [&](StageObject* a, StageObject* b) { return coord(a) < coord(b); });
    double lo = coord(objs.front()), hi = coord(objs.back());
    pushUndo();
    for (std::size_t i = 0; i < objs.size(); ++i) {
        double v = lo + (hi - lo) * static_cast<double>(i) / static_cast<double>(objs.size() - 1);
        if (axis == 0) objs[i]->transform.position.x = v;
        else if (axis == 1) objs[i]->transform.position.y = v;
        else objs[i]->transform.position.z = v;
    }
    return true;
}

std::vector<std::uint64_t> StageDesigner::arrayCopy(std::uint64_t id, int count, const Vec3& stepM) {
    std::vector<std::uint64_t> out;
    if (!find(id) || count < 2) return out;
    // duplicateObject pushes its own undo each time; acceptable (stepwise undo).
    for (int i = 1; i < count; ++i) {
        auto nid = duplicateObject(id, stepM * static_cast<double>(i));
        if (nid) out.push_back(nid);
    }
    return out;
}

bool StageDesigner::saveCamera(SavedCamera cam) {
    if (cam.name.empty() || cam.fovDeg <= 0 || cam.fovDeg >= 180) return false;
    pushUndo();
    for (auto& c : cameras_) if (c.name == cam.name) { c = cam; return true; }
    cameras_.push_back(std::move(cam));
    return true;
}
bool StageDesigner::removeCamera(const std::string& name) {
    auto it = std::find_if(cameras_.begin(), cameras_.end(),
                           [&](const SavedCamera& c) { return c.name == name; });
    if (it == cameras_.end()) return false;
    pushUndo(); cameras_.erase(it); return true;
}
const SavedCamera* StageDesigner::camera(const std::string& name) const {
    for (auto& c : cameras_) if (c.name == name) return &c;
    return nullptr;
}

bool StageDesigner::undo() {
    if (undoStack_.empty()) return false;
    redoStack_.push_back({objects_, cameras_, nextId_});
    auto s = undoStack_.back(); undoStack_.pop_back();
    objects_ = s.objects; cameras_ = s.cameras; nextId_ = s.nextId;
    return true;
}
bool StageDesigner::redo() {
    if (redoStack_.empty()) return false;
    undoStack_.push_back({objects_, cameras_, nextId_});
    auto s = redoStack_.back(); redoStack_.pop_back();
    objects_ = s.objects; cameras_ = s.cameras; nextId_ = s.nextId;
    return true;
}
void StageDesigner::clearHistory() { undoStack_.clear(); redoStack_.clear(); }

namespace {
json::Value vecJson(const Vec3& v) {
    return json::Value(json::Value::Array{json::Value(v.x), json::Value(v.y), json::Value(v.z)});
}
Vec3 vecFrom(const json::Value* v, Vec3 fb = {}) {
    if (!v || !v->isArray() || v->asArray().size() != 3) return fb;
    return {v->asArray()[0].asNumber(), v->asArray()[1].asNumber(), v->asArray()[2].asNumber()};
}
} // namespace

std::string StageDesigner::toJson() const {
    json::Value root(json::Value::Object{});
    root.set("format", "lumen-stage");
    root.set("version", 1);
    json::Value objs(json::Value::Array{});
    for (auto& o : objects_) {
        json::Value j(json::Value::Object{});
        j.set("id", static_cast<long long>(o.id));
        j.set("parentId", static_cast<long long>(o.parentId));
        j.set("kind", toString(o.kind));
        j.set("name", o.name);
        j.set("position", vecJson(o.transform.position));
        j.set("rotationDeg", vecJson(o.transform.rotationDeg));
        j.set("scale", vecJson(o.transform.scale));
        j.set("sizeM", vecJson(o.sizeM));
        j.set("fixtureRef", o.fixtureRef);
        j.set("visible", o.visible);
        j.set("locked", o.locked);
        objs.push(std::move(j));
    }
    root.set("objects", std::move(objs));
    json::Value cams(json::Value::Array{});
    for (auto& c : cameras_) {
        json::Value j(json::Value::Object{});
        j.set("name", c.name);
        j.set("position", vecJson(c.position));
        j.set("target", vecJson(c.target));
        j.set("fovDeg", c.fovDeg);
        cams.push(std::move(j));
    }
    root.set("cameras", std::move(cams));
    root.set("gridStepM", gridStepM_);
    root.set("snapEnabled", snap_);
    return root.dump(true);
}

bool StageDesigner::fromJson(const std::string& text, std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok) { if (error) *error = parsed.error; return false; }
    const auto& root = parsed.value;
    const auto* objs = root.find("objects");
    if (!objs || !objs->isArray()) { if (error) *error = "missing objects array"; return false; }
    std::vector<StageObject> loaded;
    std::set<std::uint64_t> ids;
    std::uint64_t maxId = 0;
    for (auto& j : objs->asArray()) {
        StageObject o;
        o.id = static_cast<std::uint64_t>(j.find("id") ? j.find("id")->asInt() : 0);
        o.parentId = static_cast<std::uint64_t>(j.find("parentId") ? j.find("parentId")->asInt() : 0);
        auto kind = stageObjectKindFromString(j.find("kind") ? j.find("kind")->asString() : "generic");
        if (!kind || o.id == 0 || ids.count(o.id)) {
            if (error) *error = "invalid or duplicate object id/kind";
            return false;
        }
        ids.insert(o.id); maxId = std::max(maxId, o.id);
        o.kind = *kind;
        o.name = j.find("name") ? j.find("name")->asString() : "";
        o.transform.position = vecFrom(j.find("position"));
        o.transform.rotationDeg = vecFrom(j.find("rotationDeg"));
        o.transform.scale = vecFrom(j.find("scale"), {1, 1, 1});
        o.sizeM = vecFrom(j.find("sizeM"), {1, 1, 1});
        o.fixtureRef = j.find("fixtureRef") ? j.find("fixtureRef")->asString() : "";
        o.visible = j.find("visible") ? j.find("visible")->asBool(true) : true;
        o.locked = j.find("locked") ? j.find("locked")->asBool(false) : false;
        loaded.push_back(o);
    }
    for (auto& o : loaded)
        if (o.parentId != 0 && !ids.count(o.parentId)) {
            if (error) *error = "dangling parentId";
            return false;
        }
    pushUndo();
    objects_ = std::move(loaded);
    nextId_ = maxId + 1;
    cameras_.clear();
    if (const auto* cams = root.find("cameras"); cams && cams->isArray())
        for (auto& j : cams->asArray()) {
            SavedCamera c;
            c.name = j.find("name") ? j.find("name")->asString() : "";
            c.position = vecFrom(j.find("position"), c.position);
            c.target = vecFrom(j.find("target"), c.target);
            c.fovDeg = j.find("fovDeg") ? j.find("fovDeg")->asNumber(45) : 45;
            if (!c.name.empty()) cameras_.push_back(c);
        }
    if (const auto* g = root.find("gridStepM")) gridStepM_ = std::max(0.001, g->asNumber(0.25));
    if (const auto* s = root.find("snapEnabled")) snap_ = s->asBool(true);
    return true;
}

} // namespace lumen::modules
