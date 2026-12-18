#pragma once
// StageDesigner data model: stage objects, hierarchy, transforms, snap/grid,
// duplicate/distribute, saved cameras, undo/redo. Pure model — no rendering,
// no physical output (demo mode).
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::modules {

enum class StageObjectKind {
    Stage, Truss, Tower, Pedana /*riser/platform*/, Quinta /*wing/flat*/,
    LedWall, FixturePlaceholder, Generic
};
const char* toString(StageObjectKind k);
std::optional<StageObjectKind> stageObjectKindFromString(const std::string& s);

struct StageObject {
    std::uint64_t id = 0;          // 0 = unassigned (model assigns)
    std::uint64_t parentId = 0;    // 0 = root
    StageObjectKind kind = StageObjectKind::Generic;
    std::string name;
    Transform transform{};
    Vec3 sizeM{1, 1, 1};           // bounding size in metres
    std::string fixtureRef;        // for FixturePlaceholder: patch/profile ref (opaque)
    bool visible = true;
    bool locked = false;
    bool operator==(const StageObject& o) const {
        return id == o.id && parentId == o.parentId && kind == o.kind && name == o.name &&
               transform == o.transform && sizeM == o.sizeM && fixtureRef == o.fixtureRef &&
               visible == o.visible && locked == o.locked;
    }
};

struct SavedCamera {
    std::string name;
    Vec3 position{0, 2, 12};
    Vec3 target{0, 1.5, 0};
    double fovDeg = 45.0;
};

struct StageResult { bool ok = false; std::string error; std::uint64_t id = 0; };

class StageDesigner {
public:
    // Mutations push an undo snapshot (full state; fine for authoring scale).
    StageResult addObject(StageObject obj);
    bool removeObject(std::uint64_t id, bool removeChildren = true);
    bool renameObject(std::uint64_t id, std::string name);
    bool setTransform(std::uint64_t id, const Transform& t);
    bool moveObject(std::uint64_t id, const Vec3& deltaM);
    bool setParent(std::uint64_t id, std::uint64_t parentId); // rejects cycles/self
    bool setVisible(std::uint64_t id, bool v);
    bool setLocked(std::uint64_t id, bool v);

    [[nodiscard]] const StageObject* find(std::uint64_t id) const;
    [[nodiscard]] const std::vector<StageObject>& objects() const { return objects_; }
    [[nodiscard]] std::vector<std::uint64_t> childrenOf(std::uint64_t id) const;
    [[nodiscard]] std::vector<std::uint64_t> descendantsOf(std::uint64_t id) const;
    [[nodiscard]] std::optional<Transform> worldTransform(std::uint64_t id) const;
    [[nodiscard]] Aabb worldBounds(std::uint64_t id) const; // incl. descendants
    [[nodiscard]] Aabb sceneBounds() const;

    // Snap/grid
    void setGrid(double stepM, bool snapEnabled);
    [[nodiscard]] double gridStep() const { return gridStepM_; }
    [[nodiscard]] bool snapEnabled() const { return snap_; }
    [[nodiscard]] double snapValue(double v) const;
    [[nodiscard]] Vec3 snapPoint(const Vec3& p) const;
    bool moveObjectSnapped(std::uint64_t id, const Vec3& newPosM);

    // Duplicate (deep, incl. children) with offset; returns new root id (0=fail).
    std::uint64_t duplicateObject(std::uint64_t id, const Vec3& offsetM);
    // Evenly distribute >=3 objects along an axis between min/max of current
    // positions (endpoints fixed). axis: 0=x 1=y 2=z.
    bool distribute(const std::vector<std::uint64_t>& ids, int axis);
    // Linear array: count copies (incl. original spacing step) — returns new ids.
    std::vector<std::uint64_t> arrayCopy(std::uint64_t id, int count, const Vec3& stepM);

    // Cameras
    bool saveCamera(SavedCamera cam);           // upsert by name
    bool removeCamera(const std::string& name);
    [[nodiscard]] const SavedCamera* camera(const std::string& name) const;
    [[nodiscard]] const std::vector<SavedCamera>& cameras() const { return cameras_; }

    // Undo/redo
    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const { return !undoStack_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redoStack_.empty(); }
    void clearHistory();

    // Serialization (JSON via lumen::core::json)
    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& text, std::string* error = nullptr);

private:
    struct Snapshot { std::vector<StageObject> objects; std::vector<SavedCamera> cameras; std::uint64_t nextId; };
    void pushUndo();
    StageObject* findMut(std::uint64_t id);
    std::vector<StageObject> objects_;
    std::vector<SavedCamera> cameras_;
    std::uint64_t nextId_ = 1;
    double gridStepM_ = 0.25;
    bool snap_ = true;
    std::vector<Snapshot> undoStack_, redoStack_;
};

} // namespace lumen::modules
