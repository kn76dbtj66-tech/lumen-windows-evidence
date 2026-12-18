#pragma once
// Fixture profiles, patching (collision-safe, atomic batch, undo/redo), groups.
#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::core {

struct ChannelDef {
    std::string attribute;          // e.g. "DIMMER", "PAN", "RED"
    int bits = 8;                   // 8/16/24/32
    double defaultValue = 0.0;      // normalized 0..1
    [[nodiscard]] int byteWidth() const { return bits / 8; }
};

struct FixtureMode {
    std::string name;
    std::vector<ChannelDef> channels;
    [[nodiscard]] int footprint() const;                       // DMX slots
    [[nodiscard]] int attributeOffset(const std::string& attribute) const; // 0-based slot or -1
    [[nodiscard]] const ChannelDef* findAttribute(const std::string& attribute) const;
};

struct FixtureProfile {
    std::string id;                 // unique key, e.g. "generic-dimmer"
    std::string manufacturer;
    std::string name;
    std::vector<FixtureMode> modes;
    [[nodiscard]] const FixtureMode* findMode(const std::string& modeName) const;
};

struct FixtureInstance {
    int id = 0;                     // fixture number (>0, unique)
    std::string name;
    std::string profileId;
    std::string modeName;
    int universe = 1;
    int address = 1;                // 1..512
};

struct Group {
    int id = 0;
    std::string name;
    std::vector<int> fixtureIds;    // ordered, unique
};

struct PatchResult {
    bool ok = false;
    std::string error;              // empty when ok
    static PatchResult success() { return {true, {}}; }
    static PatchResult fail(std::string e) { return {false, std::move(e)}; }
};

class PatchManager {
public:
    // profiles
    PatchResult addProfile(FixtureProfile profile);   // validates modes/channels/bits
    [[nodiscard]] const FixtureProfile* profile(const std::string& id) const;
    [[nodiscard]] std::vector<FixtureProfile> profiles() const;
    [[nodiscard]] int footprintOf(const FixtureInstance& f) const; // -1 if unknown profile/mode

    // patch operations (each is one undo step)
    PatchResult patch(FixtureInstance fixture);
    PatchResult patchBatch(const std::vector<FixtureInstance>& fixtures); // atomic: all or none
    PatchResult unpatch(int fixtureId);
    PatchResult move(int fixtureId, int universe, int address);
    PatchResult duplicate(int sourceId, int newId, int universe, int address);
    PatchResult rename(int fixtureId, std::string name);

    [[nodiscard]] const FixtureInstance* fixture(int id) const;
    [[nodiscard]] std::vector<FixtureInstance> fixtures() const; // sorted by id
    [[nodiscard]] std::size_t fixtureCount() const { return fixtures_.size(); }
    // occupancy[universe][channel-1] = fixture id, 0 = free
    [[nodiscard]] std::array<int, 512> occupancy(int universe) const;
    [[nodiscard]] bool isFree(int universe, int address, int footprint, int ignoreFixtureId = 0) const;
    // First free address for a footprint in a universe, or -1.
    [[nodiscard]] int findFreeAddress(int universe, int footprint) const;
    [[nodiscard]] std::vector<std::string> validate() const; // human-readable problems

    // groups (also undoable)
    PatchResult createGroup(int id, std::string name, std::vector<int> fixtureIds = {});
    PatchResult deleteGroup(int id);
    PatchResult addToGroup(int groupId, int fixtureId);
    PatchResult removeFromGroup(int groupId, int fixtureId);
    [[nodiscard]] const Group* group(int id) const;
    [[nodiscard]] std::vector<Group> groups() const;

    // undo / redo (memento stack over fixtures+groups; profiles are library data)
    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const { return !undoStack_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redoStack_.empty(); }
    void clearHistory();

    // Bulk state replacement used by project load (clears history).
    void setState(std::vector<FixtureInstance> fixtures, std::vector<Group> groups);
    void clear(); // fixtures+groups, keeps profiles, clears history

private:
    struct State { std::map<int, FixtureInstance> fixtures; std::map<int, Group> groups; };
    PatchResult validateFixture(const FixtureInstance& f, const std::map<int, FixtureInstance>& against) const;
    void pushUndo();

    std::map<std::string, FixtureProfile> profiles_;
    std::map<int, FixtureInstance> fixtures_;
    std::map<int, Group> groups_;
    std::vector<State> undoStack_;
    std::vector<State> redoStack_;
};

// Built-in generic profiles used by the demo show and tests.
FixtureProfile makeDimmerProfile();
FixtureProfile makeRgbwProfile();
FixtureProfile makeMovingHeadProfile();

} // namespace lumen::core
