#pragma once
// S17.04 stage asset library (truss/deck/backline/backdrop/barrier).
// Original parametric catalog (24 assets, nominal metric dimensions and
// masses — planning estimates, NOT manufacturer data, NOT rigging /
// structural / crowd-safety certification) plus a validated stage
// layout: OBB (SAT) collision + stage/venue bounds, atomic batches,
// undo/redo, mass/footprint summary, JSON save/load with size cap and
// schema version. Demo/planning only: no DMX/network/machinery output,
// parametric boxes only (no GLB meshes), not merged into .lumen save.
#include <cstddef>
#include <string>
#include <vector>

namespace lumen::stageassets {

inline constexpr std::size_t kCatalogCount = 24;
inline constexpr std::size_t kMaxInstances = 512;
inline constexpr std::size_t kMaxBatch = 128;
inline constexpr std::size_t kMaxJsonBytes = 256 * 1024;
inline constexpr int kSchemaVersion = 1;

enum class Category { Truss, Deck, Backline, Backdrop, Barrier };
const char* categoryKey(Category c);          // "truss" | "deck" | ...
bool categoryFromKey(const std::string& k, Category& out);

struct Asset {
    std::string id, name, nameIt;
    Category category;
    double widthM, depthM, heightM;  // footprint X/Z, height Y (metres)
    double massKg;                   // nominal planning estimate
    bool scalable;                   // false = scale locked to catalog
    bool allowOutsideStage;          // site assets: venue margin instead
    std::vector<std::string> tags;
};

const std::vector<Asset>& catalog();
const Asset* findAsset(const std::string& id);

struct SearchQuery {
    std::string text;              // id/name/nameIt/tags/category substring
    std::string category;          // "" or "all" = any, else category key
    double minWidthM = 0, maxWidthM = 0;    // 0 = unbounded
    double maxHeightM = 0, maxMassKg = 0;   // 0 = unbounded
    bool sortByMass = false;       // else catalog order
};
// Invalid category key -> empty result (callers surface it via searchJson).
std::vector<const Asset*> search(const SearchQuery& q);

enum class ErrorCode {
    Ok, UnknownAsset, UnknownInstance, InvalidValue, ScaleLocked,
    OutOfBounds, Collision, EmptyBatch, BatchTooLarge, LayoutFull,
    InvalidStage, JsonTooLarge, JsonSchema, JsonCorrupt, NothingToUndo,
    NothingToRedo
};
const char* errorKey(ErrorCode c);

struct Result {
    bool ok = false;
    ErrorCode code = ErrorCode::InvalidValue;
    std::string message;
    int uid = 0;          // placed/affected instance (0 = none)
    int conflictUid = 0;  // colliding instance, when code == Collision
};

struct Placement {
    std::string assetId;
    double x = 0, z = 0;      // centre, metres; stage x in [-W/2,W/2],
                              // z in [-D/2,D/2], back of stage = -z
    double yawDeg = 0;        // normalised to [0,360)
    double scale = 1;         // uniform; locked assets require exactly 1
    double baseYM = 0;        // elevation of the asset base (stacking)
};

struct Instance {
    int uid = 0;
    Placement p;
};

struct Summary {
    std::size_t count = 0;
    double totalMassKg = 0;       // scalable mass scales with scale^2
    double footprintM2 = 0;       // sum of scaled width*depth
    double stageAreaM2 = 0;
    double coveragePct = 0;       // footprint / stage area * 100
    double minX = 0, maxX = 0, minZ = 0, maxZ = 0;  // OBB corner bbox
    std::size_t perCategory[5] = {};
    double massPerCategory[5] = {};
};

class Layout {
public:
    Layout(double stageWidthM = 12, double stageDepthM = 8,
           double venueMarginM = 3);

    double stageWidthM() const { return w_; }
    double stageDepthM() const { return d_; }
    double venueMarginM() const { return margin_; }
    const std::vector<Instance>& instances() const { return inst_; }
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // All mutators validate fully before committing (atomic) and push
    // one undo step on success; failures leave the layout untouched.
    Result setStage(double widthM, double depthM, double marginM);
    Result place(const Placement& p);
    Result placeBatch(const std::vector<Placement>& batch);
    Result remove(int uid);
    Result removeBatch(const std::vector<int>& uids);
    Result move(int uid, double x, double z);
    Result rotate(int uid, double yawDeg);
    Result setScale(int uid, double scale);
    Result clear();
    Result undo();
    Result redo();

    Summary summary() const;
    std::string toJson() const;
    // Atomic: corrupt/oversize/wrong-schema input changes nothing.
    Result fromJson(const std::string& text);

private:
    struct Snapshot {
        double w, d, margin;
        std::vector<Instance> inst;
        int nextUid;
    };
    Snapshot snap() const;
    void restore(const Snapshot& s);
    void pushUndo();
    Result validate(const Placement& p, int excludeUid,
                    const std::vector<Instance>& against) const;

    double w_, d_, margin_;
    std::vector<Instance> inst_;
    int nextUid_ = 1;
    std::vector<Snapshot> undo_, redo_;
};

// JSON views for the bridge/QML (catalog, search results, layout state).
std::string catalogJson();
std::string searchJson(const SearchQuery& q);
std::string stateJson(const Layout& layout);

}  // namespace lumen::stageassets
