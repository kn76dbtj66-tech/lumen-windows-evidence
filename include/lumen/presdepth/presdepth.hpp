#ifndef LUMEN_PRESDEPTH_HPP
#define LUMEN_PRESDEPTH_HPP
// S27.03 depth: session presence, locking & conflict UI model.
// Profile declares mode/strategy/scope and limits (probe ops,
// resolved target, pending tolerance, operators, confidence floor,
// heartbeat interval, conflict share, probe/ops budget, declared
// lock TTL, viewer share, steal-after, confidence, denied cap,
// stale share, sample, headroom, untested cap, presence guard,
// confirm, steal allow); the probe runs the real lumen::session
// Session (join/heartbeat/presence, acquire/acquireMany canonical
// order, steal policy, edit conflict policies reject/merge/
// last-writer/manual-resolve, scoped undo, presence/lock expiry,
// save/load round-trip + corrupt-atomic) on a SYNTHETIC operator
// stream (admin/operator/viewer SIM entries): resolved %,
// locks/conflicts/pending/denied/expired, audit log entries.
// Measured, never invented.
// HONEST LIMITS: in-memory SIM session only (no network transport,
// no multi-machine session, no authentication/security claim;
// S27.02 protocol is separate), registry separate from ShowEngine
// (profile never applied), no DMX/network output. Declared lock
// TTL/steal-after are intent: core defaults (heartbeat 15s, lock
// 30s) are what the probe measures. Stage is a validated intent
// only; TX OFF, RDM/laser BLOCKED.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::presdepth {
struct Profile {
    std::string id, name, mode{"presence"}, strategy{"reject"}, note;
    // mode: presence|locking|conflict|heartbeat|steal|merge|audit|custom
    // strategy: reject|merge|last-writer|manual
    // scope: full|operators|locks|conflicts
    std::string scope{"full"};
    std::string description;
    int probe_ops=96;  // 16..512 synthetic ops
    int resolved_target_pct=40;  // 10..100 resolved target %
    int pending_tolerance_pct=60;  // 0..100 tolerated pending %
    int operators_count=8;  // 1..32 declared operators (probe clamps 2..16)
    int confidence_floor_pct=35;
    int heartbeat_ms=250;  // 0..2000 heartbeat interval ms
    int conflict_x10=10;  // 0..40 conflict share %
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int ops_budget=4096;  // 0..8192
    int lock_ttl_ms=10000;  // 100..30000 declared lock TTL ms
    int viewer_share_x10=10;  // 0..40 viewer share %
    int steal_after_sec=5;  // 0..60 steal-after sec (0=missing)
    int confidence_pct=80;
    int denied_cap_pct=20;  // 0..100 denied cap %
    int stale_x10=5;  // 0..100 stale-edit share x10 %
    int sample_pct=100;
    int min_headroom_pct=10;
    int untested_cap=16;  // 0..64
    int presence_guard=1;  // 0/1 presence expiry guard
    int confirm_required=1;
    int allow_steal=1;  // 0/1 steal allowed
    int output_enabled=0;  // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, pres_ok=false, stageable=false;
    int warnings=0, score=0, resolved_pct=0;
    int ops_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
struct PresMetrics {
    int resolved_pct=0, ops_generated=0;
    int eff_resolved_target_pct=0, eff_operators=0;
    int eff_pending_tolerance_pct=0, eff_headroom_pct=0;
    int eff_resolved_pct=0, violation_count=0;
    int resolved_count=0, untested_pct=0, ops_used=0;
    int ops_total=0, resolved_pct2=0, session_checks=0, probe_errors=0;
    int output_granted=0, eval_total=0;
    int eval_checks=0, sampled_ops=0, ops_checked=0, locks_count=0;
    int log_entries=0, pending_count=0, ops_checked2=0, operators_seen=0;
    int conflict_count=0, denied_count=0, expired_count=0, ops_seen=0;
    int steals_count=0, expiry_count=0;
    bool within_budget=false, pres_ok2=false;
    std::string violations;
    std::string strategy_name, scope_kind, checksum;
};
PresMetrics pres_metrics(const Profile& x);
Profile generate(std::string_view description, std::string_view mode);
struct BatchResult { int changed=0, skipped_locked=0, missing=0; };
struct Proposal { Profile profile; double score=0; std::string mode, rationale; };
class Registry {
public:
    Registry();
    const std::vector<Profile>& profiles() const { return profiles_; }
    const std::vector<Profile>& templates() const { return templates_; }
    const Profile* find(std::string_view id) const;
    bool upsert(Profile x, std::string* err=nullptr);
    bool remove(std::string_view id, std::string* err=nullptr);
    bool duplicate(std::string_view id, std::string new_id, std::string* err=nullptr);
    bool rename(std::string_view id, std::string name, std::string* err=nullptr);
    bool move(std::string_view id, int delta, std::string* err=nullptr);
    bool set_locked(std::string_view id, bool v, std::string* err=nullptr);
    bool set_favorite(std::string_view id, bool v, std::string* err=nullptr);
    bool set_note(std::string_view id, std::string note, std::string* err=nullptr);
    // op: delete|favorite|unfavorite|lock|unlock|add-tag|remove-tag|
    // prefix-name|probe-ops|resolved-target|pending-tolerance|operators|
    // confidence-floor|heartbeat|conflict|probe-budget|ops-budget|
    // lock-ttl|viewer-share|steal-after|confidence|denied-cap-pct|stale|
    // sample|min-headroom|untested-cap (delta clamped)|
    // mode|strategy|scope (arg)|presence-guard|confirm-required|
    // allow-steal (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;
    std::string encode() const;  // LUMEN-PRESDEPTH-2
    std::string snapshot() const;
    bool decode(std::string_view data, std::string* err=nullptr);
    bool import_strategy(std::string_view data, int strategy, std::string* err=nullptr,
                       BatchResult* counts=nullptr);
    bool add_template_from(std::string_view pid, std::string tid,
                           std::string name, std::string* err=nullptr);
    bool rename_template(std::string_view tid, std::string name, std::string* err=nullptr);
    bool remove_template(std::string_view tid, std::string* err=nullptr);
    bool instantiate_template(std::string_view tid, std::string id,
                              std::string name, std::string* err=nullptr);
    bool save_search(std::string name, std::string query, std::string* err=nullptr);
    std::optional<std::string> saved_search(std::string_view name) const;
    bool delete_saved_search(std::string_view name);
    std::vector<std::string> saved_search_names() const;
    std::string ai_read() const;
    std::optional<Proposal> propose(std::string_view mode, std::string_view tags,
                                    bool fav_only, int energy, std::string* err=nullptr) const;
    std::string preview(const Proposal& p) const;
    bool apply_proposal(const Proposal& p, std::string* err=nullptr);
    bool teach(std::string_view verdict, const Proposal& p, std::string* err=nullptr);
    std::string explain(const Proposal& p) const;
    bool stage_intent(std::string_view id, std::string* err=nullptr);
    std::string staged_intent() const { return staged_; }
    bool request_output(bool on, std::string* err=nullptr) const;
    std::string state_json(std::string_view text, int sort_idx, bool desc,
                           std::string_view tag, bool fav, bool locked) const;
private:
    std::vector<Profile> profiles_, templates_;
    std::vector<std::pair<std::string,std::string>> saved_;
    std::vector<std::string> teach_excluded_, audit_;
    std::string staged_;
    Profile* find_mut(std::string_view id);
    std::vector<std::string> diagnostics_uncached() const;
    void log(std::string s) { audit_.push_back(std::move(s)); }
};
} // namespace lumen::presdepth
#endif
