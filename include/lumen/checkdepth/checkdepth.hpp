#ifndef LUMEN_CHECKDEPTH_HPP
#define LUMEN_CHECKDEPTH_HPP
// S30.03 depth: show checker rule depth (patch/power/safety).
// Profile declares venue purpose, check policy
// (advisory|patchfirst|powerfirst|balanced|strict) and check scope
// (universe|group|rig|show); the probe runs the REAL
// lumen::rigcheck diagnoseRig/patchIssues/PreShowChecklist over a synthetic rig
// (labelled synthetic fixtures): clean rig diagnostics + fault rig:
// patch overlap, low supply voltage, unpatched fixture,
// checklist sign-off/waiver and text/Markdown/CSV reports. Audit28 vs
// copdata (copilot data registry), nldepth S30.01 and lookdepth M14.03:
// this slice is the show-checker profile + rigcheck probe.
// HONEST LIMITS: probe rig is synthetic and in-memory only;
// no show is read, no fixture probed/applied, no DMX/network output.
// Registry/model only: stage is a validated intent, never applied
// to ShowEngine or to the live patch; TX OFF, output ON refused.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::checkdepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"advisory"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (check): advisory|patchfirst|powerfirst|balanced|strict
    // scope (check area): universe|group|rig|show
    std::string scope{"universe"};
    std::string description;  // checker description (IT/EN)
    int universe_count=2;  // 1..8 declared universes in the check
    int pass_target_pct=85;  // 5..95 checklist pass-coverage target %
    int voltage_margin_pct=10;  // 0..20 declared supply margin below 230V %
    int spare_checks=4;  // 1..32 spare checks kept
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int category_count=4;  // 0..8 declared check categories (core probe exercises 5)
    int probe_fixtures=6;  // 1..32 synthetic probe fixtures
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int blocker_budget=4;  // 0..64 failed-fixture budget
    int rule_span=1280;  // declared rule span, standard set 640..3840
    int recheck_passes=1;  // 0..3 recheck passes
    int issue_cache=32;  // 0..128 declared issue-cache cap
    int confidence_pct=80;  // 0..100 declared confidence
    int warning_cap_pct=90;  // 0..100 open-checks cap %
    int signoff_timeout_s=30;  // 0..120 sign-off timeout seconds
    int check_pct=100;  // 5..150 declared check effort %
    int min_headroom_pct=10;  // 0..100 min CPU budget headroom
    int issue_cap=4096;  // 0..8192 tolerated open checks
    int strict_gate=1;  // 0/1 strict gate to stage
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_waiver=0;  // 0/1 waiver of blockers allowed (reason required)
    int reserve_checks=720;  // 240..2160 declared reserve checks (even)
    int autosave_s=30;  // 1..120 autosave interval seconds
    int fixture_cap=220;  // 0..400 declared fixture registry cap
    int waiver_required=0;  // 0/1 waiver path required
    int severity_tier=0;  // severity tier 0..3 (balanced/patchfirst/powerfirst/strict)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int fixtures_ok=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::rigcheck diagnostics/checklist probe metrics.
struct CheckMetrics {
    int coverage_pct=0, fixtures_ok=0;
    int eff_pass_target_pct=0, eff_category_count=0;
    int eff_voltage_margin_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int checks_pass=0, checks_open=0, universes_used=0;
    int fixtures_failed=0, mean_footprint_x100=0;
    int checks_conflict=0, checks_total=0;
    int probes=0, fixtures_probed=0, voltage_events=0, probes_ok=0;
    int recheck_events=0, missing_categories=0, category_hits=0, categories_seen=0;
    bool within_budget=false, check_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string policy_name, scope_kind, checksum;
};
CheckMetrics check_metrics(const Profile& x);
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
    //     prefix-name|universe_count|pass-target|reactivity|spare-checks|confidence-floor|
    //     category-count|probe-fixtures|probe-budget|blocker-budget|rule-span (step in rate set)|
    //     recheck-passes|issue-cache|confidence|warning-cap-pct|signoff-timeout|
    //     check-pct|min-headroom|issue-cap|reserve-checks|autosave|fixture-cap|waiver-required|
    //     severity-tier (delta clamped)|
    //     purpose|policy|scope (arg)|strict-gate|confirm-required|
    //     allow-waiver (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-CHECKDEPTH-2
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
} // namespace lumen::checkdepth
#endif
