// S07.05 multi-break (multi-part) fixture patching.
//
// A fixture type/mode may declare several independent breaks (main,
// pixel, aux, ...), each with its own footprint, and each break is
// patched to its own universe/address. This module owns that model
// end to end: typed validation, collision detection across breaks and
// against the pre-existing (single-break) patch, atomic batch
// patch/unpatch/repatch, undo/redo, per-universe occupancy and a
// virtual DMX snapshot proving values land at the right
// universe/address per break.
//
// DEMO/VIRTUAL ONLY: the snapshot is an in-memory map. Nothing here
// emits DMX/Art-Net/sACN or touches hardware (SAFETY.md).
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::multibreak {

enum class Error {
    Ok = 0,
    UnknownFixture,    // type id not in catalog
    UnknownMode,       // mode not declared by the type
    DuplicateBreak,    // same break id twice in one request / type def
    MissingBreak,      // a declared break was not patched
    UnknownBreak,      // break id not declared by the mode
    Overlap,           // collides with another break or existing patch
    Overflow,          // address + footprint - 1 > 512
    InvalidAddress,    // address < 1
    InvalidUniverse,   // universe < 1
    DuplicateFixture,  // instance id already patched / twice in batch
    UnknownInstance,   // unpatch/repatch/values for absent id
    EmptyBatch,        // batch with no requests
    InvalidValue,      // value list longer than the break footprint
    InvalidTypeDef,    // malformed catalog entry
    NothingToUndo,
    NothingToRedo,
};

const char* errorName(Error e);

struct Result {
    bool ok = false;
    Error error = Error::Ok;
    std::string message;
    explicit operator bool() const { return ok; }
};

struct BreakDef {
    std::string id;                    // "main", "pixel", "aux", ...
    int footprint = 0;                 // DMX channels, 1..512
    std::vector<std::string> channels; // optional names (<= footprint)
};

struct ModeDef {
    std::string name;
    std::vector<BreakDef> breaks;      // >= 1, ids unique
};

struct FixtureType {
    std::string id;
    std::string name;
    std::vector<ModeDef> modes;
};

struct BreakPatch {
    std::string breakId;
    int universe = 1;                  // >= 1
    int address = 1;                   // 1..512, start channel
};

struct PatchRequest {
    int instanceId = 0;
    std::string typeId;
    std::string modeName;
    std::string name;
    std::vector<BreakPatch> breaks;    // exactly the mode's breaks
};

struct PatchedBreak {
    std::string breakId;
    int universe = 1;
    int address = 1;
    int footprint = 0;
    std::vector<std::uint8_t> values;  // size == footprint
    int end() const { return address + footprint - 1; }
};

struct Instance {
    int id = 0;
    std::string typeId;
    std::string modeName;
    std::string name;
    std::vector<PatchedBreak> breaks;
};

// A pre-existing single-break patch entry (the rest of the rig), so
// multi-break patching collides against reality, not an empty show.
struct ExistingRange {
    std::string label;
    int universe = 1;
    int address = 1;
    int footprint = 0;
    int end() const { return address + footprint - 1; }
};

struct OccupancyRange {
    std::string label;   // "701 main" / existing label
    std::string kind;    // "break" | "existing"
    int start = 0;
    int end = 0;
};

class MultiBreakPatch {
public:
    // Catalog. Rejects malformed/duplicate definitions (typed error).
    Result registerType(const FixtureType& type);
    const FixtureType* findType(const std::string& id) const;
    const std::vector<FixtureType>& types() const { return types_; }

    // Seed the pre-existing patch. Validated like any other range
    // (overflow/overlap rejected, state unchanged on failure).
    Result addExisting(const ExistingRange& range);
    const std::vector<ExistingRange>& existing() const { return existing_; }

    // Patch one fixture (all breaks) or a batch: all-or-nothing.
    // A failed batch leaves instances and undo history untouched.
    Result patch(const PatchRequest& req);
    Result patchBatch(const std::vector<PatchRequest>& reqs);
    Result unpatch(int instanceId);
    Result unpatchBatch(const std::vector<int>& ids);
    // Re-address every break of one instance atomically (split a
    // fixture across universes, or merge it back into one).
    Result repatch(int instanceId, const std::vector<BreakPatch>& breaks);

    Result undo();
    Result redo();
    bool canUndo() const { return !undoStack_.empty(); }
    bool canRedo() const { return !redoStack_.empty(); }

    const Instance* findInstance(int id) const;
    const std::vector<Instance>& instances() const { return instances_; }
    int nextInstanceId() const;

    // Set channel values of one break (<= footprint; rest zeroed only
    // when a full-length list is given, otherwise prefix is written).
    Result setBreakValues(int instanceId, const std::string& breakId,
                          const std::vector<std::uint8_t>& values);
    // Deterministic demo pattern per break (main/pixel/aux differ).
    Result setDemoValues(int instanceId);

    // Per-universe occupancy (existing + breaks), sorted by start.
    std::vector<OccupancyRange> occupancy(int universe) const;
    int usedChannels(int universe) const;
    std::vector<int> universes() const;  // sorted, from existing+breaks

    // Virtual DMX snapshot: universe -> 512 slots. Only patched
    // breaks contribute; existing ranges stay dark (not ours to drive).
    std::map<int, std::array<std::uint8_t, 512>> snapshot() const;

    std::string stateJson() const;
    Error lastError() const { return lastError_; }
    const std::string& lastMessage() const { return lastMessage_; }

private:
    Result fail(Error e, std::string msg);
    Result validateRequests(const std::vector<PatchRequest>& reqs,
                            int ignoreInstanceId,
                            std::vector<Instance>& built) const;
    void commit(std::vector<Instance> next);

    std::vector<FixtureType> types_;
    std::vector<ExistingRange> existing_;
    std::vector<Instance> instances_;
    std::vector<std::vector<Instance>> undoStack_, redoStack_;
    Error lastError_ = Error::Ok;
    std::string lastMessage_;
};

// Original demo catalog (generic types, no copied fixture data) plus a
// small pre-existing patch to collide against.
MultiBreakPatch makeDemo();

}  // namespace lumen::multibreak

// ---- C ABI for the ctypes bridge (src/app/multibreak_bridge.py) ----
// Break spec: "main:1:17,pixel:2:1,aux:1:100"  (break:universe:addr)
// Batch spec: requests joined by ';', fields by '|':
//   "701|lumen-pixelbar-x|Main+Pixel|Bar 1|main:1:17,pixel:2:1,aux:1:100"
extern "C" {
void* lumen_multibreak_create_demo();
void lumen_multibreak_destroy(void* eng);
const char* lumen_multibreak_state_json(void* eng);
const char* lumen_multibreak_last_error(void* eng);
int lumen_multibreak_last_error_code(void* eng);
int lumen_multibreak_patch(void* eng, int id, const char* type,
                           const char* mode, const char* name,
                           const char* breaksSpec);
int lumen_multibreak_patch_batch(void* eng, const char* batchSpec);
int lumen_multibreak_unpatch(void* eng, int id);
int lumen_multibreak_unpatch_batch(void* eng, const char* idsCsv);
int lumen_multibreak_repatch(void* eng, int id, const char* breaksSpec);
int lumen_multibreak_undo(void* eng);
int lumen_multibreak_redo(void* eng);
int lumen_multibreak_set_values(void* eng, int id, const char* breakId,
                                const char* valuesCsv);
int lumen_multibreak_demo_values(void* eng, int id);
}
