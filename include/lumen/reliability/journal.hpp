#pragma once
// Autosave journal: append-only write-ahead log for show edits.
//
// Record format (one per line, space separated, payloads base64 so any bytes
// survive):   LJR1 <seq> <tsMs> <typeB64> <payloadB64> <crc32hex>
//             SNAP <seq> <tsMs> <payloadB64> <crc32hex>   (checkpoint)
// The CRC covers everything before it on the line. Replay validates CRC and
// strictly increasing seq; the first bad/torn record (the classic crash
// mid-append) stops replay and is reported as a corrupt tail — everything
// before it is trustworthy, nothing after it is guessed at.
#include "lumen/reliability/common.hpp"

namespace lumen::reliability {

struct JournalEntry {
    std::uint64_t seq = 0;
    std::int64_t tsMs = 0;
    std::string type;    // e.g. "cue.add", "patch.set", "autosave"
    std::string payload; // opaque (usually a JSON intent / show snapshot)
};

struct ReplayResult {
    bool ok = false;               // journal readable (corrupt tail is not fatal)
    std::string error;
    bool hasSnapshot = false;
    std::string snapshot;          // payload of last valid SNAP record
    std::uint64_t snapshotSeq = 0;
    std::vector<JournalEntry> entries; // valid entries after the snapshot
    std::uint64_t lastSeq = 0;
    std::size_t corruptTailBytes = 0;  // bytes from first bad record to EOF
    std::vector<std::string> warnings;
};

class AutosaveJournal {
public:
    // Opens (creating parent dirs). Existing content is scanned so seq
    // continues monotonically; a corrupt tail is left in place until
    // truncateCorruptTail()/compact() is called explicitly.
    Result open(const std::string& path);
    [[nodiscard]] const std::string& path() const { return path_; }
    [[nodiscard]] std::uint64_t nextSeq() const { return nextSeq_; }
    [[nodiscard]] bool hasCorruptTail() const { return corruptTailBytes_ > 0; }

    Result append(const std::string& type, const std::string& payload,
                  std::int64_t tsMs);
    // Checkpoint: full-state snapshot; replay then only needs later entries.
    Result checkpoint(const std::string& snapshotPayload, std::int64_t tsMs);

    ReplayResult replay() const;
    // Drop the corrupt tail (keeps every valid record byte-for-byte).
    Result truncateCorruptTail();
    // Rewrite atomically as last snapshot + entries after it.
    Result compact();
    // Autosave policy helper: true when enough time/edits passed since the
    // last checkpoint (or no checkpoint exists yet).
    [[nodiscard]] bool checkpointDue(std::int64_t nowMsValue,
                                     std::int64_t intervalMs,
                                     std::size_t maxEntries) const;

private:
    std::string path_;
    std::uint64_t nextSeq_ = 1;
    std::size_t corruptTailBytes_ = 0;
    std::int64_t lastCheckpointMs_ = 0;
    std::size_t entriesSinceCheckpoint_ = 0;
    Result appendRecord(const std::string& lineBody);
};

} // namespace lumen::reliability
