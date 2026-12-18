// S03.04 recent files / project browser depth (Vega).
// Standalone recent-projects registry: MRU ordering, pin/unpin,
// remove-missing, search/filter, dedupe by canonical path, persistence
// encode/decode with checksum, capacity cap. C++20 stdlib only, no
// filesystem access in the core (existence is caller-supplied, so the
// logic is deterministic and testable), no DMX/network output.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace lumen::recent {

inline constexpr std::size_t kDefaultCapacity = 50;
inline constexpr std::size_t kMaxCapacity = 500;
inline constexpr std::size_t kMaxPathLen = 1024;
inline constexpr std::size_t kMaxNameLen = 200;

struct ThumbnailMeta {
    std::string path;            // cached thumbnail file (may be empty)
    int width = 0;
    int height = 0;
    std::int64_t bytes = 0;
    std::string hash;            // caller-computed content hash, opaque
    bool valid() const {
        return width >= 0 && height >= 0 && bytes >= 0 &&
               width <= 8192 && height <= 8192;
    }
    bool present() const { return !path.empty() && width > 0 && height > 0; }
};

struct Entry {
    std::string path;            // canonical path (dedupe key)
    std::string name;            // display name (derived if not given)
    std::int64_t lastOpened = 0; // epoch seconds, caller clock
    std::int64_t firstSeen = 0;
    int openCount = 0;
    bool pinned = false;
    bool missing = false;        // caller-reported absence on disk
    ThumbnailMeta thumbnail;
};

// Lexical canonicalisation only (no disk): backslash -> slash, collapse
// duplicate separators, resolve "." / ".." lexically, drop trailing
// slash (root kept), uppercase a Windows drive letter. Empty/invalid
// input yields "". ".." that would escape an absolute root is clamped.
std::string canonicalPath(const std::string& raw);
// Dedupe key: canonical path, case-folded for Windows-drive paths
// (case-insensitive filesystems), exact otherwise.
std::string dedupeKey(const std::string& canonical);
// Display name derived from a path: file stem, or last component.
std::string deriveName(const std::string& canonical);

enum class Filter { All, Pinned, Unpinned, Missing, Present };
enum class Sort { Mru, PinnedFirst, NameAsc, OldestFirst };

struct Stats {
    std::size_t total = 0, pinned = 0, missing = 0, withThumbnail = 0;
    std::size_t capacity = 0;
    std::int64_t newest = 0, oldest = 0;
};

class Registry {
  public:
    explicit Registry(std::size_t capacity = kDefaultCapacity);

    std::size_t capacity() const { return capacity_; }
    // Shrinking evicts least-recently-opened unpinned entries. Returns
    // false (unchanged) for capacity 0 or > kMaxCapacity.
    bool setCapacity(std::size_t capacity);
    std::size_t size() const { return entries_.size(); }
    bool empty() const { return entries_.empty(); }
    const std::string& lastError() const { return error_; }

    // Record an open (insert or touch). Dedupe by canonical path:
    // re-opening updates lastOpened (never moves backwards), bumps
    // openCount, refreshes name/thumbnail when supplied, clears the
    // missing flag, and moves the entry to the MRU front. New entries
    // over capacity evict the LRU unpinned entry; if every entry is
    // pinned the insert is rejected (pinned are never evicted).
    bool recordOpen(const std::string& path, std::int64_t now,
                    const std::string& name = "",
                    const ThumbnailMeta& thumb = {});
    // Touch without rename/thumbnail change; false if unknown.
    bool touch(const std::string& path, std::int64_t now);
    bool pin(const std::string& path, bool pinned = true);
    bool togglePin(const std::string& path);
    bool rename(const std::string& path, const std::string& name);
    bool setThumbnail(const std::string& path, const ThumbnailMeta& thumb);
    bool setMissing(const std::string& path, bool missing = true);
    bool remove(const std::string& path);
    // Remove every entry flagged missing; returns how many went.
    std::size_t removeMissing();
    // Flag+remove using a caller existence predicate over canonical
    // paths (the core never stats the disk itself).
    std::size_t pruneMissing(
        const std::function<bool(const std::string&)>& exists);
    std::size_t clearUnpinned();
    void clear();

    const Entry* find(const std::string& path) const;
    // MRU order (most recently opened first; ties: later insert first).
    std::vector<Entry> entries() const { return entries_; }
    // Browser view: search (case-insensitive substring over name+path,
    // empty = all) + filter + sort. Does not mutate the registry.
    std::vector<Entry> browse(const std::string& query = "",
                              Filter filter = Filter::All,
                              Sort sort = Sort::PinnedFirst) const;
    Stats stats() const;

    // Persistence: versioned text with FNV-1a-64 checksum over the
    // payload. decode() is atomic: on any error the registry is left
    // untouched and lastError() says why.
    std::string encode() const;
    bool decode(const std::string& text);

  private:
    std::size_t indexOf(const std::string& path) const;  // npos if absent
    void evictToCapacity();  // LRU unpinned first; pinned exempt
    bool fail(const std::string& why) { error_ = why; return false; }

    std::size_t capacity_;
    std::vector<Entry> entries_;  // MRU order, front = most recent
    std::string error_;
};

// FNV-1a 64, exposed for tests/tools verifying encoded payloads.
std::uint64_t checksum(const std::string& payload);

}  // namespace lumen::recent
