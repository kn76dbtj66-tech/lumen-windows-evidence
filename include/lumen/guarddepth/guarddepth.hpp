#ifndef LUMEN_GUARDDEPTH_HPP
#define LUMEN_GUARDDEPTH_HPP
// S41.08 depth: conversational action safety policy (validated
// intents, preview diff, confidence, audit, demo guard).
// Profile declares policy mode/strategy/scope and limits
// (confirmation, AI rate/min, burst, risk cap, dangerous cap
// declared but hard-forbidden actions are NEVER granted, audit
// window, confidence floor, lockout, demo guard); the probe runs
// the real lumen::convsafety Guard/classify/tighten_policy/
// encode+decode_policy on a labelled SYNTHETIC request stream
// (read/suggest/preview/apply + adversarial physical_tx/laser/
// blackout, bypass-safety text, unconfirmed caution, rate burst,
// non-monotonic time): allowed %, confirmation-required, denied
// forbidden/rate/invalid-time, audit entries, dangerous granted
// (must stay 0). Measured, never invented.
// HONEST LIMITS: synthetic requests only (no LM/chat runtime, no
// real operator/show), registry separate from ShowEngine/converse
// live (policy profile never applied, intent never executed),
// no output. Stage is a validated intent only; TX OFF,
// RDM/laser BLOCKED.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::guarddepth {
struct Profile {
    std::string id, name, mode{"standard"}, strategy{"confirm"}, note;
    // mode: strict|standard|confirm|readonly|supervised|audit|demo|custom
    // strategy: confirm|deny|tighten|ratelimit
    // scope: full|read|preview|apply
    std::string scope{"full"};
    std::string description;  // action-safety policy description
    int probe_requests=24;  // 6..64 synthetic requests in probe stream
    int allowed_target_pct=30;  // 10..100 allowed-clean target %
    int confirm_tolerance_pct=80;  // 0..100 tolerated confirmation-required %
    int principals=4;  // 1..9 declared principals (ceiling has 8)
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int rate_limit_min=60;  // 0..180 max AI actions/minute (convsafety rate)
    int burst_x10=20;  // 0..40 burst share x10 in probe stream
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int ops_budget=4096;  // 0..8192 probe ops budget
    int risk_cap_x1000=950;  // 10..1000 declared risk cap x1000
    int dangerous_cap_x10=0;  // 0..30 declared dangerous cap x10 (hard-forbidden never granted)
    int audit_window_sec=3;  // 0..60 audit window sec (0=missing)
    int confidence_pct=80;  // 0..100 declared confidence
    int denied_cap_pct=50;  // 0..100 denied cap %
    int lockout_sec=5;  // 0..300 limiter lockout sec
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int untested_cap=16;  // 0..64 tolerated untested %
    int demo_guard=0;  // 0/1 demo guard (apply forbidden in probe)
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_apply=1;  // 0/1 apply allowed at all (0 = apply forbidden)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, guard_ok=false, stageable=false;
    int warnings=0, score=0, allowed_pct=0;
    int ops_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real convsafety Guard probe metrics (synthetic requests).
struct GuardMetrics {
    int allowed_pct=0, ops_generated=0;
    int eff_allowed_target_pct=0, eff_principals=0;
    int eff_confirm_tolerance_pct=0, eff_headroom_pct=0;
    int eff_allowed_pct=0, violation_count=0;
    int allowed_clean=0, untested_pct=0, requests_used=0;
    int requests_total=0, granted_pct=0, guard_checks=0, probe_errors=0;
    int dangerous_granted=0, eval_total=0;
    int eval_checks=0, sampled_requests=0, requests_checked=0, confirm_count=0;
    int cap_breach_x1000=0, denied_count=0, guard_checked=0, principals_seen=0;
    bool within_budget=false, policy_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string strategy_name, scope_kind, checksum;
};
GuardMetrics guard_metrics(const Profile& x);
// Deterministic description -> action-safety profile. Confidence
// from matched signals; output requests never enable output and
// only ever tighten (dangerous cap forced 0, demo guard on).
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
    //     prefix-name|probe-requests|allowed-target|confirm-tolerance|principals|confidence-floor|
    //     rate-limit|burst|probe-budget|ops-budget|risk-cap|
    //     dangerous-cap|audit-window|confidence|denied-cap-pct|lockout|
    //     sample|min-headroom|untested-cap (delta clamped)|
    //     mode|strategy|scope (arg)|demo-guard|confirm-required|
    //     allow-apply (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-GUARDDEPTH-2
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
} // namespace lumen::guarddepth
#endif
