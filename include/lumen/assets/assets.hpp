#pragma once
// S03.03 asset registry with SHA-256 checksums (Vega).
// Registry of show assets (fixture profiles, media, 3D models, gobos, audio)
// keyed by content hash: deduplication by SHA-256, integrity verification,
// missing/corrupt detection, manifest export/import, reference counting.
// SHA-256 implemented here from FIPS 180-4, C++20 stdlib only (no OpenSSL).
// Demo/SIM scope: hashes and metadata only; no DMX/TX/RDM/laser output path.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::assets {

// ---------------------------------------------------------------- SHA-256
class Sha256 {
public:
    static constexpr std::size_t kDigestBytes = 32;
    using Digest = std::array<std::uint8_t, kDigestBytes>;

    Sha256() { reset(); }
    void reset();
    void update(std::span<const std::uint8_t> data);
    void update(std::string_view text);
    // Finalizes (padding + length) and returns the digest; object is reset
    // so it can be reused immediately.
    Digest final();

    static Digest hash(std::span<const std::uint8_t> data);
    static Digest hash(std::string_view text);
    static std::string hashHex(std::span<const std::uint8_t> data);
    static std::string hashHex(std::string_view text);
    static std::string toHex(const Digest& d);
    static std::optional<Digest> fromHex(std::string_view hex);
    static bool isHexDigest(std::string_view hex);

private:
    void compress(const std::uint8_t* block);
    std::array<std::uint32_t, 8> state_{};
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t bufferLen_ = 0;
    std::uint64_t totalLen_ = 0;
};

// ------------------------------------------------------------------- types
enum class AssetKind { Fixture, Media, Model, Gobo, Audio, Other };
enum class Integrity { Unknown, Ok, Missing, Corrupt };

const char* kindName(AssetKind k);
std::optional<AssetKind> parseKind(std::string_view name);
const char* integrityName(Integrity s);

struct AssetEntry {
    std::string id;           // "ast-0001", stable within a registry
    std::string logicalName;  // operator-facing name, e.g. "loop-intro"
    AssetKind kind = AssetKind::Other;
    std::string path;         // relative path inside the show folder
    std::string sha256;       // lowercase hex, 64 chars
    std::uint64_t sizeBytes = 0;
    Integrity status = Integrity::Unknown;
    int pins = 0;             // explicit acquire() reference count
    bool inMemory = false;    // blob bytes held by the registry (vs external)
};

struct RegistryStats {
    std::size_t entries = 0;
    std::size_t blobs = 0;              // unique contents (after dedup)
    std::uint64_t logicalBytes = 0;     // sum over entries
    std::uint64_t storedBytes = 0;      // sum over unique blobs
    std::uint64_t savedBytes = 0;       // logical - stored (dedup saving)
    std::size_t dedupHits = 0;          // registrations reusing a blob
    std::size_t ok = 0, missing = 0, corrupt = 0, unknown = 0;
    std::size_t pinnedEntries = 0;
    int totalPins = 0;
};

struct ImportResult {
    bool ok = false;
    std::size_t imported = 0;
    std::string error;  // "line N: ..." when !ok; registry left untouched
};

// ---------------------------------------------------------------- registry
// Entries reference content blobs by hash. Several entries may share one
// blob (dedup). A blob's reference count is entryRefs + pins; it is erased
// when the last referencing entry is removed. Entries with pins > 0 cannot
// be removed (something in the show is using them).
class AssetRegistry {
public:
    // Register in-memory content. Hash is computed here. Registering the
    // same (logicalName, path, content) again is idempotent and returns
    // the existing id. Same content under a new name/path creates a new
    // entry sharing the blob (dedup hit). Returns "" on invalid input
    // (empty name, unsafe path).
    std::string registerBytes(std::string logicalName, AssetKind kind,
                              std::string path,
                              std::span<const std::uint8_t> data);
    std::string registerText(std::string logicalName, AssetKind kind,
                             std::string path, std::string_view text);

    // Register an external file by expected checksum (bytes not held).
    // sha256Hex must be a 64-char hex digest. Returns "" on invalid input.
    std::string registerExternal(std::string logicalName, AssetKind kind,
                                 std::string path, std::string sha256Hex,
                                 std::uint64_t sizeBytes);

    // Reference counting. acquire/release adjust pins; release below zero
    // fails. remove() fails while pinned; on success the blob refcount
    // drops and an unreferenced blob is erased.
    bool acquire(const std::string& id);
    bool release(const std::string& id);
    bool remove(const std::string& id);
    // Blob refcount (entries + pins) for a hash; -1 if unknown hash.
    int blobRefCount(const std::string& sha256Hex) const;
    // Remove every Missing, unpinned entry; returns how many were pruned.
    std::size_t pruneMissing();

    // Integrity. In-memory entries re-hash their stored blob. External
    // entries are checked against rootDir/path (streamed, not loaded):
    // absent file -> Missing; size or hash mismatch -> Corrupt.
    Integrity verifyEntry(const std::string& id, const std::string& rootDir);
    // Verify supplied bytes against an entry's checksum (no file access).
    Integrity verifyBytes(const std::string& id,
                          std::span<const std::uint8_t> data);
    // Verify all entries; returns stats after verification.
    RegistryStats verifyAll(const std::string& rootDir);

    const AssetEntry* find(const std::string& id) const;
    std::vector<AssetEntry> entries() const;  // sorted by id
    std::vector<AssetEntry> byKind(AssetKind kind) const;
    std::vector<AssetEntry> byStatus(Integrity status) const;
    std::vector<AssetEntry> findByHash(const std::string& sha256Hex) const;
    // Case-insensitive substring over logicalName and path.
    std::vector<AssetEntry> search(std::string_view needle) const;
    // Hashes referenced by more than one entry (dedup groups).
    std::vector<std::string> duplicateHashes() const;
    RegistryStats stats() const;

    // Deterministic text manifest (versioned, tab-separated, escaped).
    // Import is atomic: on any error the registry is left unchanged.
    // Imported entries are external (no bytes) with status Unknown.
    std::string exportManifest() const;
    ImportResult importManifest(std::string_view manifest);

    std::string summary() const;
    void clear();

    // Path safety: relative, no ".." or empty components, no backslash,
    // no leading '/', no NUL/control chars. Applied to every registration.
    static bool isSafeRelativePath(std::string_view path);

private:
    struct Blob {
        std::uint64_t sizeBytes = 0;
        std::vector<std::uint8_t> data;  // empty when external
        bool hasData = false;
        int entryRefs = 0;
    };
    std::string addEntry(std::string name, AssetKind kind, std::string path,
                         std::string hashHex, std::uint64_t size,
                         const std::uint8_t* data, bool hasData);
    void dropBlobRef(const std::string& hashHex);

    std::vector<AssetEntry> entries_;       // insertion order == id order
    std::vector<std::pair<std::string, Blob>> blobs_;  // hash -> blob
    std::size_t dedupHits_ = 0;
    int nextId_ = 1;
    Blob* blobFor(const std::string& hashHex);
    const Blob* blobFor(const std::string& hashHex) const;
    AssetEntry* entryFor(const std::string& id);
};

// Deterministic SIM demo: fixture + media duplicated under two names
// (dedup) + model in memory, one external gobo missing on disk, one
// external audio verified against wrong bytes (corrupt), one pin held.
// No files are written; verification root is a nonexistent folder.
AssetRegistry makeDemoRegistry();

}  // namespace lumen::assets
