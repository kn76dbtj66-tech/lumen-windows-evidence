// S27.03 session presence, locking & conflict UI model.
// DEMO / IN-MEMORY SIMULATION ONLY: operators are local simulated
// entries (labelled SIM where applicable). There is NO network
// transport, NO multi-machine session, NO authentication/security
// claim and NO DMX output in this module. It is the local model a
// future transport (S27.02/M12.03, still PLANNED) would carry.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::session {

enum class Role { Admin, Operator, Viewer };
enum class LockKind { Page, Cue, Fixture };  // canonical order (deadlock avoidance)
enum class Policy { LastWriter, Merge, Reject };
enum class Resolution { KeepExisting, AcceptIncoming, MergeValues };

struct Config {
    double heartbeatTimeoutMs = 15000.0;  // presence expiry
    double lockTtlMs = 30000.0;           // lock timeout
    Policy policy = Policy::Reject;
};

struct Operator {
    std::string id, name, color;          // color identity "#rrggbb"
    Role role = Role::Operator;
    bool simulated = false;               // SIM second operator etc.
    bool online = false;
    std::string workspace, selection;     // presence: who is where
    double joinedMs = 0, lastHeartbeatMs = -1;
};

struct Lock {
    std::string resource;                 // e.g. "fixture:F12"
    LockKind kind = LockKind::Fixture;
    std::string owner;
    double acquiredMs = 0, expiresMs = 0;
};

struct FieldValue {
    std::string value, author;
    long version = 0;
    double updatedMs = 0;
};

struct Conflict {
    long id = 0;
    std::string target, field;
    std::string existingValue, existingAuthor;
    std::string incomingValue, incomingAuthor;
    long baseVersion = 0, currentVersion = 0;
    double createdMs = 0;
    bool resolved = false;
    std::string resolution;               // "", keep/accept/merge/last-writer
};

struct OpLogEntry {
    long seq = 0;
    double tMs = 0;
    std::string author, kind, target, detail;
};

struct UndoEntry {
    std::string target, field, prevValue, newValue;
    bool prevExists = false;
};

class Session {
  public:
    Session() = default;
    static Session demo();  // tu(admin)+Sara SIM(operator)+Luca SIM(viewer)

    const Config& config() const { return cfg_; }
    const std::vector<Operator>& operators() const { return ops_; }
    const std::vector<Lock>& locks() const { return locks_; }
    const std::vector<Conflict>& conflicts() const { return conflicts_; }
    const std::vector<OpLogEntry>& log() const { return log_; }
    const std::map<std::string, std::map<std::string, FieldValue>>& values() const {
        return values_;
    }
    const std::string& lastError() const { return error_; }
    double nowMs() const { return nowMs_; }
    const Operator* find(const std::string& id) const;
    const Lock* lockFor(const std::string& resource) const;
    const FieldValue* value(const std::string& target,
                            const std::string& field) const;
    long pendingConflicts() const;
    std::size_t undoDepth(const std::string& op) const;

    bool join(const std::string& id, const std::string& name, Role role,
              const std::string& color, bool simulated,
              const std::string& workspace, const std::string& selection);
    bool leave(const std::string& id);          // releases its locks
    bool heartbeat(const std::string& id);
    bool setPresence(const std::string& id, const std::string& workspace,
                     const std::string& selection);
    void tick(double dtMs);  // presence expiry (releases locks) + lock timeout

    // Locking. Viewer never locks. Re-acquire by owner renews.
    bool acquire(const std::string& op, const std::string& resource,
                 LockKind kind);
    // All-or-nothing multi-acquire in canonical (kind,resource) order:
    // deadlock avoidance by global ordering + atomicity.
    bool acquireMany(const std::string& op,
                     std::vector<std::pair<std::string, LockKind>> want);
    bool release(const std::string& op, const std::string& resource);
    // Steal policy: admin anytime; operator only after lock timeout;
    // viewer never.
    bool steal(const std::string& op, const std::string& resource);

    void setPolicy(Policy p) { cfg_.policy = p; }
    // Edit a field. Conflict when baseVersion < current version and the
    // current author differs; resolved per cfg_.policy (Reject queues).
    // Returns true when applied or queued; false on role/unknown error.
    bool edit(const std::string& op, const std::string& target,
              const std::string& field, const std::string& value,
              long baseVersion);
    bool resolveConflict(long id, Resolution how, const std::string& byOp);
    bool undo(const std::string& op);  // scoped: only own edits

    std::string stateJson() const;
    std::string save() const;                 // persistence JSON
    bool load(const std::string& json);       // atomic, fully validated

  private:
    Config cfg_;
    double nowMs_ = 0;
    std::vector<Operator> ops_;
    std::vector<Lock> locks_;
    std::vector<Conflict> conflicts_;
    std::vector<OpLogEntry> log_;
    std::map<std::string, std::map<std::string, FieldValue>> values_;
    std::map<std::string, std::vector<UndoEntry>> undo_;
    long nextConflictId_ = 1, nextSeq_ = 1;
    std::string error_, stateCache_, saveCache_;
    bool fail(const std::string& e) { error_ = e; return false; }
    void addLog(const std::string& author, const std::string& kind,
                const std::string& target, const std::string& detail);
    void applyEdit(const std::string& op, const std::string& target,
                   const std::string& field, const std::string& value,
                   bool recordUndo);
    void expireLocks();
    friend struct SessionIo;
};

const char* roleName(Role r);
const char* kindName(LockKind k);
const char* policyName(Policy p);
std::string mergeValues(const std::string& a, const std::string& b);

}  // namespace lumen::session

extern "C" {
void* lumen_session_create_demo();
void lumen_session_destroy(void* h);
const char* lumen_session_state_json(void* h);
const char* lumen_session_last_error(void* h);
const char* lumen_session_save(void* h);
int lumen_session_load(void* h, const char* json);
int lumen_session_tick(void* h, double dtMs);
int lumen_session_join(void* h, const char* id, const char* name, int role,
                       const char* color, int simulated,
                       const char* workspace, const char* selection);
int lumen_session_leave(void* h, const char* id);
int lumen_session_heartbeat(void* h, const char* id);
int lumen_session_set_presence(void* h, const char* id,
                               const char* workspace, const char* selection);
int lumen_session_acquire(void* h, const char* op, const char* resource,
                          int kind);
int lumen_session_release(void* h, const char* op, const char* resource);
int lumen_session_steal(void* h, const char* op, const char* resource);
int lumen_session_set_policy(void* h, int policy);
int lumen_session_edit(void* h, const char* op, const char* target,
                       const char* field, const char* value,
                       long baseVersion);
int lumen_session_resolve(void* h, long id, int how, const char* byOp);
int lumen_session_undo(void* h, const char* op);
}
