#ifndef LUMEN_GATEDEPTH_HPP
#define LUMEN_GATEDEPTH_HPP
// S32.03 depth: external-AI intent validation gateway.
// Profile declares purpose/validation policy/scope; the probe runs
// the real lumen::mcp3 Dispatcher/Authenticator/DraftStore on a
// labelled synthetic show model (hashed-token principals, scope/mode
// authorize matrix, draft create/preview/confirm/teach/rollback,
// forbidden output tools/collections refused, rate-limit + lockout,
// hash-chained audit verify, JSON round-trip), measured, never
// invented. Synthetic probe tokens exist only inside the probe and
// are never stored in profiles, reports or the codec.
// HONEST LIMITS: no transport/socket/server, no external AI client,
// no real credential, virtual show model only, gateway policy not
// applied to ShowEngine/executors, no DMX/Art-Net/sACN output.
// Registry only: stage is a validated intent, never applied; TX OFF.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::gatedepth {
struct Profile {
    std::string id, name, purpose{"copilot"}, policy{"strict"}, note;
    // purpose: copilot|external|technician|automation|director|audit|readonly|custom
    // policy (validation): strict|draft|separation|readonly
    // scope (granted scopes): full|read|draft|confirm
    std::string scope{"full"};
    std::string description;  // gateway policy description
    int principals=60;  // 4..240 synthetic principals (probe bounded)
    int allowed_target_pct=85;  // 30..100 authorized-principal target %
    int denied_tolerance_pct=40;  // 0..80 tolerated denied-principal %
    int toolGroups=3;  // 1..7 tool groups cycled in probe calls
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int scope_sets=2;  // 0..16 declared scope-set cap
    int probe_steps=8;  // 1..32 dispatcher calls per tool group
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int ops_budget=1024;  // 0..8192 draft-ops budget
    int ttl_x1000=1000;  // 200..3000 draft TTL factor x1000
    int rollback_steps=1;  // 0..8 confirm+rollback cycles in probe
    int audit_window=512;  // 0..4096 max checked-principals window
    int confidence_pct=80;  // 0..100 declared confidence
    int conflict_cap_pct=10;  // 0..100 unexpected-outcome cap %
    int retry_ms=40;  // 10..1000 declared rate-limit retry ms
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int untested_cap=16;  // 0..64 tolerated untested %
    int separation=1;  // 0/1 separation of duties (confirmer != author)
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_drafts=1;  // 0/1 pending-draft creation allowed
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, allowed_pct=0;
    int ops_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::mcp3 gateway probe metrics.
struct GateMetrics {
    int allowed_pct=0, ops_generated=0;
    int eff_allowed_target_pct=0, eff_scope_sets=0;
    int eff_denied_tolerance_pct=0, eff_headroom_pct=0;
    int eff_allowed_pct=0, violation_count=0;
    int allowed_calls=0, untested_pct=0, principals_used=0;
    int calls_total=0, draft_pct=0, separation_checks=0, conflicts=0;
    int rollbacks_done=0, calls_checked=0;
    int draft_previews=0, sampled_principals=0, calls_max=0, changed=0;
    int roundtrip_error_x1000=0, denied_calls=0, drafts_created=0, scope_sets_seen=0;
    bool within_budget=false, gate_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string policy_name, scope_kind, checksum;
};
GateMetrics gate_metrics(const Profile& x);
// Deterministic description -> gateway profile. Confidence from
// matched signals; output requests never enable output.
Profile generate(std::string_view description, std::string_view purpose);
struct BatchResult { int changed=0, skipped_locked=0, missing=0; };
struct Proposal { Profile profile; double score=0; std::string purpose, rationale; };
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
    //     prefix-name|principals|allowed-target|denied-tolerance|toolGroups|confidence-floor|
    //     scope-sets|probe-steps|probe-budget|ops-budget|ttl|
    //     rollback-steps|audit-window|confidence|conflict-cap-pct|retry-ms|
    //     sample|min-headroom|untested-cap (delta clamped)|
    //     purpose|policy|scope (arg)|separation|confirm-required|
    //     allow-drafts (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-GATEDEPTH-2
    std::string snapshot() const;
    bool decode(std::string_view data, std::string* err=nullptr);
    bool import_policy(std::string_view data, int policy, std::string* err=nullptr,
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
    std::optional<Proposal> propose(std::string_view purpose, std::string_view tags,
                                    bool fav_only, int energy, std::string* err=nullptr) const;
    std::string preview(const Proposal& p) const;
    bool apply_proposal(const Proposal& p, std::string* err=nullptr);
    bool teach(std::string_view verdict, const Proposal& p, std::string* err=nullptr);
    std::string explain(const Proposal& p) const;
    bool stage_intent(std::string_view id, std::string* err=nullptr);  // intent only
    std::string staged_intent() const { return staged_; }
    bool request_output(bool on, std::string* err=nullptr) const;  // ON refused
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
} // namespace lumen::gatedepth
#endif
