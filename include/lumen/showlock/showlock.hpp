#pragma once
// S03.05 — show-file locking / read-only model (Nova). Model only,
// deterministic, no dependencies, no filesystem or DMX/TX access. Time is
// supplied by the caller (seconds, any epoch) so behaviour is fully
// reproducible in tests; the real file lock, heartbeat timer and stale-lock
// dialog live in the platform layer that drives this model.
//
// Ownership: at most one session holds the write lock. Identity is
// (owner, session_id): the same person in a second instance is a different
// holder. Everyone else may open read-only as a registered reader; readers
// never block the writer. A file flagged read-only downgrades every write
// request to a read-only open. Stale = no heartbeat for > stale_after_s;
// expired = > expire_after_s. Takeover of a held lock follows the policy.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::showlock {

inline constexpr std::size_t kMaxName = 64;    // owner / host / show id
inline constexpr std::size_t kMaxReaders = 256;

enum class Access : std::uint8_t { None = 0, ReadOnly = 1, ReadWrite = 2 };

enum class LockState : std::uint8_t {
    Unlocked = 0, Locked = 1, Stale = 2, Expired = 3
};

enum class TakeoverPolicy : std::uint8_t {
    Never = 0,       // a held lock is never taken, even if expired/forced
    WhenStale = 1,   // auto-takeover once stale (expired included)
    WhenExpired = 2, // auto-takeover only once expired
    Force = 3        // stale/expired auto + forced takeover with confirmation
};

enum class Status : std::uint8_t {
    Granted = 0,        // write lock acquired (was free)
    Reacquired = 1,     // same session already held it; heartbeat refreshed
    TookOver = 2,       // write lock taken from a stale/expired/forced holder
    GrantedReadOnly = 3,// opened read-only (voluntary or file is read-only)
    DeniedHeld = 4,     // another session holds a live lock
    DeniedReadOnly = 5, // write requested but file is read-only (strict mode)
    Invalid = 6         // malformed request (empty name, pid/session 0, ...)
};

enum class HeartbeatStatus : std::uint8_t {
    Ok = 0, NoLock = 1, NotOwner = 2, ClockRegression = 3
};

struct Policy {
    std::int64_t heartbeat_interval_s = 15;  // advisory cadence for the app
    std::int64_t stale_after_s = 45;         // > this without heartbeat: stale
    std::int64_t expire_after_s = 300;       // > this: expired
    TakeoverPolicy takeover = TakeoverPolicy::WhenStale;
    // When true, a write request on a read-only file is DeniedReadOnly
    // instead of silently downgrading to a read-only open.
    bool strict_read_only = false;
};

// Who asks / who holds. `pid` and `session_id` distinguish instances.
struct Identity {
    std::string owner;
    std::string host;
    std::uint32_t pid = 0;
    std::uint64_t session_id = 0;
    bool operator==(const Identity&) const = default;
};

// The persisted lock record (sidecar .lock file content, modelled).
struct LockRecord {
    std::string show_id;
    Identity holder;
    std::int64_t acquired_at = 0;
    std::int64_t heartbeat_at = 0;
    std::uint64_t heartbeat_count = 0;
    bool operator==(const LockRecord&) const = default;
};

struct Result {
    Status status = Status::Invalid;
    Access access = Access::None;
    std::optional<LockRecord> current;  // holder after the call, if any
    std::optional<Identity> previous;   // displaced holder on takeover
    [[nodiscard]] bool ok() const {
        return status == Status::Granted || status == Status::Reacquired ||
               status == Status::TookOver || status == Status::GrantedReadOnly;
    }
    [[nodiscard]] bool can_write() const { return access == Access::ReadWrite; }
};

enum class EventKind : std::uint8_t {
    Acquired = 0, Reacquired = 1, Released = 2, Takeover = 3,
    ReadOnlyOpened = 4, ReadOnlyClosed = 5, Denied = 6, Downgraded = 7,
    Upgraded = 8
};

struct Event {
    std::uint64_t sequence = 0;
    EventKind kind = EventKind::Acquired;
    Identity who;
    std::int64_t at = 0;
};

class ShowLock {
  public:
    explicit ShowLock(std::string show_id, Policy policy = {});

    [[nodiscard]] const std::string& show_id() const { return show_id_; }
    [[nodiscard]] const Policy& policy() const { return policy_; }
    [[nodiscard]] bool file_read_only() const { return file_read_only_; }
    void set_file_read_only(bool ro) { file_read_only_ = ro; }

    // --- state queries (all take caller-supplied `now`, seconds) -------
    [[nodiscard]] LockState state(std::int64_t now) const;
    [[nodiscard]] bool locked() const { return record_.has_value(); }
    [[nodiscard]] const std::optional<LockRecord>& record() const { return record_; }
    [[nodiscard]] bool is_stale(std::int64_t now) const;
    [[nodiscard]] bool is_expired(std::int64_t now) const;
    // Seconds since last heartbeat; -1 when unlocked, clamped at 0 if the
    // caller's clock is behind the last heartbeat.
    [[nodiscard]] std::int64_t heartbeat_age(std::int64_t now) const;
    // Seconds until the lock turns stale; -1 unlocked, 0 already stale.
    [[nodiscard]] std::int64_t seconds_until_stale(std::int64_t now) const;
    [[nodiscard]] bool is_holder(const Identity& who) const;
    // Write access right now: holder, file writable, lock not stale.
    [[nodiscard]] bool can_write(const Identity& who, std::int64_t now) const;
    [[nodiscard]] Access access_of(const Identity& who, std::int64_t now) const;

    // --- readers (read-only opens; never block the writer) -------------
    [[nodiscard]] const std::vector<Identity>& readers() const { return readers_; }
    [[nodiscard]] bool is_reader(const Identity& who) const;

    // --- operations -----------------------------------------------------
    // Request the write lock. Free -> Granted; own lock -> Reacquired;
    // stale/expired holder + policy allows -> TookOver; live holder ->
    // DeniedHeld; read-only file -> GrantedReadOnly (or DeniedReadOnly in
    // strict mode). A granted holder is removed from the readers list.
    Result acquire_write(const Identity& who, std::int64_t now);
    // Open read-only: always allowed for a valid identity (also while a
    // writer holds the lock, and on a read-only file). Idempotent.
    Result open_read_only(const Identity& who, std::int64_t now);
    // Forced takeover: only under TakeoverPolicy::Force and only with
    // confirmed=true (the UI warning was accepted). Otherwise DeniedHeld.
    Result force_takeover(const Identity& who, std::int64_t now, bool confirmed);
    // Holder gives up the write lock but stays open as a reader.
    bool downgrade(const Identity& who, std::int64_t now);
    // Reader asks for the write lock (same rules as acquire_write).
    Result try_upgrade(const Identity& who, std::int64_t now);
    // Release write lock (holder) and/or reader seat. False if neither.
    bool release(const Identity& who, std::int64_t now);
    // Holder heartbeat. Rejects non-holders and clock regression
    // (now < last heartbeat); a heartbeat after going stale revives the
    // lock as long as nobody took over in the meantime.
    HeartbeatStatus heartbeat(const Identity& who, std::int64_t now);

    // --- counters / event log ------------------------------------------
    [[nodiscard]] std::uint64_t denied_count() const { return denied_; }
    [[nodiscard]] std::uint64_t takeover_count() const { return takeovers_; }
    [[nodiscard]] const std::vector<Event>& events() const { return events_; }

    // Adopt a record decoded from disk (e.g. lock left by a crashed run).
    // Replaces current holder; readers are kept. False if invalid or the
    // record belongs to a different show.
    bool adopt(const LockRecord& rec);

  private:
    static bool valid(const Identity& who);
    Result grant(const Identity& who, std::int64_t now, Status status,
                 std::optional<Identity> previous);
    Result deny(Status status, const Identity& who, std::int64_t now);
    bool add_reader(const Identity& who);
    void remove_reader(const Identity& who);
    void log(EventKind kind, const Identity& who, std::int64_t now);

    std::string show_id_;
    Policy policy_;
    bool file_read_only_ = false;
    std::optional<LockRecord> record_;
    std::vector<Identity> readers_;
    std::vector<Event> events_;
    std::uint64_t sequence_ = 0;
    std::uint64_t denied_ = 0;
    std::uint64_t takeovers_ = 0;
};

// --- lock-record codec ---------------------------------------------------
// Deterministic binary record: magic "LSLK", version, length-prefixed
// show/owner/host, pid, session, timestamps, heartbeat count, FNV-1a
// checksum. Strict decode: bad magic/version/checksum, truncation,
// trailing bytes or invalid fields all fail.
[[nodiscard]] std::vector<std::uint8_t> encode_record(const LockRecord& rec);
[[nodiscard]] std::optional<LockRecord> decode_record(
    const std::vector<std::uint8_t>& bytes);

}  // namespace lumen::showlock
