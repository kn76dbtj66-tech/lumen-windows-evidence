#pragma once
// LUMEN persistence layer: project database, asset checksum registry,
// recent projects and backup rotation.
//
// Backends (same API, chosen at open()):
//  - Backend::Sqlite    real SQLite via its C API, loaded dynamically at
//                       runtime (dlopen/LoadLibrary: libsqlite3.so.0 /
//                       libsqlite3.dylib / sqlite3.dll). No sqlite3.h and no
//                       link-time dependency, so packaging stays simple and
//                       the app still starts where SQLite is absent.
//  - Backend::AppendLog own append-only log store (one base64-field record
//                       per line, replayed on open, compactable). Used as
//                       the fallback when SQLite is unavailable.
//  - Backend::Auto      SQLite if the library loads, else AppendLog. If the
//                       library loads but the file is corrupt/unopenable,
//                       Auto FAILS (labelled) instead of masking corruption
//                       behind the fallback.
// LUMEN_SQLITE_LIBRARY may name an explicit library path (bundled DLL on
// Windows, or a nonexistent path to exercise the absent-library path);
// when set, only that library is tried.
//
// Timestamps are epoch seconds; pass now=0 to use the system clock
// (tests inject fixed values for determinism).
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lumen::persist {

// v1: initial tables. v2: lookup indexes (projects.modified_at,
// assets.project_id, backups.project_id) + PRAGMA user_version mirror.
// Older databases are migrated in place on open(); newer ones are refused.
inline constexpr int kSchemaVersion = 2;

enum class Backend { Auto, Sqlite, AppendLog };

struct Result {
    bool ok = false;
    std::string error;
    static Result success() { return {true, {}}; }
    static Result fail(std::string e) { return {false, std::move(e)}; }
    explicit operator bool() const { return ok; }
};

// SHA-256 (own implementation, FIPS 180-4) and CRC-32 (IEEE) helpers.
std::string sha256Hex(const std::uint8_t* data, std::size_t size);
inline std::string sha256Hex(const std::string& s) {
    return sha256Hex(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
}
std::uint32_t crc32(const std::uint8_t* data, std::size_t size);
Result sha256File(const std::string& path, std::string& hexOut, std::int64_t& sizeOut);
bool sqliteAvailable(); // true if the SQLite shared library loads
std::string sqliteLibraryVersion(); // e.g. "3.45.1"; "" when unavailable
std::string sqliteLibraryName();    // library that loaded / was requested

struct ProjectRecord {
    std::int64_t id = 0; // 0 = insert
    std::string name;
    std::string path;    // .lumen file path (may be empty for DB-only shows)
    std::string payload; // project JSON envelope (opaque to this layer)
    std::string checksum; // sha256 of payload, maintained by the store
    std::int64_t createdAt = 0;
    std::int64_t modifiedAt = 0;
};

struct AssetRecord {
    std::int64_t id = 0;
    std::int64_t projectId = 0; // 0 = global asset
    std::string kind;           // "gdtf", "mvr", "media", "fixture", ...
    std::string name;
    std::string path;
    std::string checksum; // sha256 of file contents at registration
    std::int64_t size = 0;
    std::int64_t registeredAt = 0;
};

struct RecentEntry {
    std::string path;
    std::string name;
    std::int64_t lastOpenedAt = 0;
    std::int64_t openCount = 0;
};

struct BackupRecord {
    std::int64_t id = 0;
    std::int64_t projectId = 0;
    std::string path; // backup file on disk
    std::string checksum;
    std::int64_t size = 0;
    std::int64_t createdAt = 0;
};

class ProjectDb {
public:
    ProjectDb();
    ~ProjectDb();
    ProjectDb(const ProjectDb&) = delete;
    ProjectDb& operator=(const ProjectDb&) = delete;

    // path: SQLite file, or log file for AppendLog. Parent dirs are created.
    Result open(const std::string& path, Backend backend = Backend::Auto);
    void close();
    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] std::string backendName() const; // "sqlite" | "append-log" | ""
    [[nodiscard]] int schemaVersion() const;
    // "wal" for SQLite (verified at open), "append-log" for the fallback.
    [[nodiscard]] std::string journalMode() const;
    // SQLite: PRAGMA integrity_check + foreign_key_check. AppendLog:
    // payload-checksum sweep. Fails with the first problem found.
    Result integrityCheck();
    // Atomic unit of work (SQLite BEGIN IMMEDIATE/COMMIT, ROLLBACK on a
    // failed Result or exception). AppendLog cannot roll back, so it
    // refuses instead of pretending atomicity.
    Result runInTransaction(const std::function<Result()>& body);

    // Projects -------------------------------------------------------------
    Result upsertProject(ProjectRecord& rec, std::int64_t now = 0); // sets id/checksum
    // Loads verify the stored payload SHA-256: a tampered/corrupt payload
    // is never served (nullopt here; labelled error from loadProject).
    std::optional<ProjectRecord> projectById(std::int64_t id);
    Result loadProject(std::int64_t id, ProjectRecord& out);
    std::optional<ProjectRecord> projectByPath(const std::string& path);
    std::vector<ProjectRecord> listProjects(); // newest modified first, payload omitted
    Result deleteProject(std::int64_t id);     // also drops its assets/backups rows

    // Asset checksum registry ---------------------------------------------
    // Registers (or refreshes) the file at rec.path; checksum/size computed
    // from disk. Keyed by (projectId, path).
    Result registerAsset(AssetRecord& rec, std::int64_t now = 0);
    std::vector<AssetRecord> listAssets(std::int64_t projectId);
    // Recompute the file checksum: ok=false + error if missing or changed.
    Result verifyAsset(const AssetRecord& rec);
    Result removeAsset(std::int64_t id);

    // Recent projects -------------------------------------------------------
    Result touchRecent(const std::string& path, const std::string& name,
                       std::int64_t now = 0);
    std::vector<RecentEntry> recentProjects(int limit = 10);
    Result pruneRecent(int keep); // drop all but the `keep` most recent
    Result clearRecent();

    // Backup rotation -------------------------------------------------------
    // Copies sourcePath into backupDir as "<stem>.<yyyymmdd-hhmmss>.bak"
    // (collision-suffixed), records it, then deletes older backups of the
    // same project beyond keepN (files included). keepN<=0 keeps all.
    Result createBackup(std::int64_t projectId, const std::string& sourcePath,
                        const std::string& backupDir, int keepN,
                        BackupRecord& out, std::int64_t now = 0);
    std::vector<BackupRecord> listBackups(std::int64_t projectId); // newest first

    // Maintenance: VACUUM (SQLite) / log compaction (AppendLog).
    Result compact();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lumen::persist
