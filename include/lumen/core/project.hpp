#pragma once
// .lumen project files: versioned JSON, checksum, atomic save,
// autosave/recovery, schema migration stub, demo show builder.
#include "lumen/core/console.hpp"
#include "lumen/core/fixture.hpp"
#include "lumen/core/json.hpp"
#include <cstdint>
#include <string>

namespace lumen::core {

inline constexpr int kProjectVersion = 1;
// Whole-file load cap, checked via file_size BEFORE reading (finding F1):
// a .lumen show is pretty JSON; 64 MiB holds ~100k cues yet bounds a crafted
// multi-GB file. Aligns with the persist zip entry cap (kMaxEntryBytes).
inline constexpr std::uintmax_t kMaxProjectFileBytes = 64u * 1024 * 1024;

struct ProjectResult {
    bool ok = false;
    std::string error;
    static ProjectResult success() { return {true, {}}; }
    static ProjectResult fail(std::string e) { return {false, std::move(e)}; }
};

class Project {
public:
    std::string name = "Untitled Show";
    PatchManager patch;
    Console console;
    // Opaque executor-layer state (pages/faders/group masters/sequences),
    // produced and consumed by the engine layer; core only stores it so
    // the .lumen envelope (checksum included) carries it. Empty = none
    // saved (older show files load unchanged).
    std::string executorState;

    [[nodiscard]] json::Value toJson() const;          // full envelope w/ checksum
    ProjectResult fromJson(const json::Value& envelope); // verifies checksum, migrates
    [[nodiscard]] std::string serialize(bool pretty = true) const;
    ProjectResult deserialize(const std::string& text);

    // Atomic save: write "<path>.tmp" then rename over <path>.
    ProjectResult save(const std::string& path) const;
    ProjectResult load(const std::string& path);

    // Autosave lives at "<path>.autosave".
    ProjectResult autosave(const std::string& path) const;
    [[nodiscard]] static bool hasRecovery(const std::string& path);
    ProjectResult recover(const std::string& path);    // load the autosave file
    static void clearAutosave(const std::string& path);

    static std::string checksum(const std::string& payload); // FNV-1a 64, hex
    // Migration stub: upgrades older payload versions in place to current.
    static ProjectResult migrate(json::Value& payload, int fromVersion);

    static Project demoShow();
};

} // namespace lumen::core
