#ifndef LUMEN_HANDDEPTH_HPP
#define LUMEN_HANDDEPTH_HPP
// S41.03 depth: Director handoff from conversation (goals/constraints
// -> Director, preview, confirm, take-control).
// Profile declares event purpose, handoff policy
// (preview|confirmfirst|takecontrol|balanced|strict) and handoff scope
// (goals|constraints|preview|takecontrol); the probe runs the REAL
// lumen::converse2 extractExtended + lumen::converse proposeSetup +
// buildHandoff/validateHandoff/repairHandoff/serializeHandoff over a
// synthetic labelled conversation: confirmed handoff validates,
// unconfirmed/expired/stale/tampered are refused, repair clamps a
// mutated copy (never invents confirmation). Audit28 vs dlgdepth
// S41.01, sitdepth S41.02 and tierdepth S41.05: this slice is the
// handoff profile + converse2 handoff probe, not dialogue/situation.
// HONEST LIMITS: probe conversation is synthetic and in-memory only;
// no Director is started, no intent applied, no DMX/network output.
// Registry/model only: stage is a validated intent, never applied
// to ShowEngine/Director; TX OFF, output ON refused.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::handdepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"preview"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (handoff): preview|confirmfirst|takecontrol|balanced|strict
    // scope (handoff area): goals|constraints|preview|takecontrol
    std::string scope{"goals"};
    std::string description;  // handoff description (IT/EN)
    int goal_count=2;  // 1..8 declared goals
    int confidence_target_pct=85;  // 5..95 validation-coverage target %
    int safety_margin_pct=10;  // 0..20 declared safety margin %
    int spare_cues=4;  // 1..32 spare cues kept
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int constraint_count=4;  // 0..8 declared constraints (core probe exercises 5)
    int probe_turns=6;  // 1..32 synthetic probe turns
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int warning_budget=4;  // 0..64 warning budget
    int ttl_span=1280;  // declared confirm-TTL span s, standard set 640..3840
    int repair_passes=1;  // 0..3 repair passes
    int intent_cache=32;  // 0..128 declared intent-cache cap
    int confidence_pct=80;  // 0..100 declared confidence
    int warning_cap_pct=90;  // 0..100 warnings cap %
    int confirm_timeout_s=30;  // 0..120 confirm timeout seconds
    int handoff_pct=100;  // 5..150 declared handoff effort %
    int min_headroom_pct=10;  // 0..100 min CPU budget headroom
    int cue_cap=4096;  // 0..8192 tolerated warnings
    int strict_gate=1;  // 0/1 strict gate to stage
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_takecontrol=0;  // 0/1 take-control path allowed
    int reserve_intents=720;  // 240..2160 declared reserve intents (even)
    int autosave_s=30;  // 1..120 autosave interval seconds
    int group_cap=220;  // 0..400 declared group registry cap
    int takecontrol_required=0;  // 0/1 take-control path required
    int control_tier=0;  // control tier 0..3 (balanced/confirmfirst/takecontrol/strict)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int intents_ok=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::converse2 handoff probe metrics.
struct HandMetrics {
    int coverage_pct=0, intents_ok=0;
    int eff_confidence_target_pct=0, eff_constraint_count=0;
    int eff_safety_margin_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int validations_pass=0, warnings_open=0, goals_used=0;
    int intents_failed=0, mean_cue_x100=0;
    int stale_conflicts=0, intents_total=0;
    int probes=0, turns_probed=0, safety_events=0, probes_ok=0;
    int repair_events=0, missing_constraints=0, constraint_hits=0, constraints_seen=0;
    bool within_budget=false, hand_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string policy_name, scope_kind, checksum;
};
HandMetrics hand_metrics(const Profile& x);
// Deterministic description -> generative profile. Confidence from
// matched signals; generate/output requests are never inferred.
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
    //     prefix-name|goal-count|confidence-target|reactivity|spare-cues|confidence-floor|
    //     constraint-count|probe-turns|probe-budget|warning-budget|ttl-span (step in rate set)|
    //     repair-passes|intent-cache|confidence|warning-cap-pct|confirm-timeout|
    //     handoff-pct|min-headroom|cue-cap|reserve-intents|autosave|group-cap|takecontrol-required|
    //     control-tier (delta clamped)|
    //     purpose|policy|scope (arg)|strict-gate|confirm-required|
    //     allow-takecontrol (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-HANDDEPTH-2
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
} // namespace lumen::handdepth
#endif
