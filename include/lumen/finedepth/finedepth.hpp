#ifndef LUMEN_FINEDEPTH_HPP
#define LUMEN_FINEDEPTH_HPP
// S28.06 depth: on-device fine-tuning from Teach feedback.
// Profile declares mode/strategy/scope; the probe runs the real
// lumen::teach2 OnlineLearner + ContextualAdapters + feedback
// quality audit/sanitize on labelled SYNTHETIC preference examples
// (virtual-operator taste, deterministic): prequential SGD updates,
// per-section shrinkage adapters, held-out accuracy before/after,
// drift guard, frozen/invalid refusal, snapshot restore, contextual
// serialize + params round-trip, explainScore. Measured, never
// invented. HONEST LIMITS: synthetic feedback only (no real operator
// data, no consented dataset), linear adapter only (no neural
// fine-tune, no LM), registry separate from ShowEngine/Director
// live (trained weights never applied), no output. Stage is a
// validated intent only; TX OFF, RDM/laser BLOCKED.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::finedepth {
struct Profile {
    std::string id, name, mode{"online"}, strategy{"sgd"}, note;
    // mode: online|contextual|batch|hybrid|frozen|audit|readonly|custom
    // strategy: sgd|shrinkage|sanitize|drift
    // scope: full|global|section|profile
    std::string scope{"full"};
    std::string description;  // fine-tuning description
    int examples=240;  // 16..480 synthetic examples (probe trains <=240)
    int accuracy_target_pct=70;  // 30..100 held-out accuracy target %
    int contradiction_tolerance_pct=40;  // 0..80 tolerated contradiction %
    int sections=4;  // 1..8 show sections (contextual adapters)
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int adapters=4;  // 0..16 declared section-adapter cap
    int epochs=3;  // 1..8 passes over the feedback set
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int ops_budget=4096;  // 0..8192 SGD-update budget
    int lr_x1000=350;  // 10..1000 initial learning rate x1000
    int snapshot_cycles=1;  // 0..8 snapshot/restore cycles in probe
    int audit_window=512;  // 0..4096 max audited-examples window
    int confidence_pct=80;  // 0..100 declared confidence
    int conflict_cap_pct=10;  // 0..100 unexpected-outcome cap %
    int cooldown_ms=40;  // 10..1000 declared drift cooldown ms
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int untested_cap=16;  // 0..64 tolerated untested %
    int drift_guard=1;  // 0/1 Page-Hinkley drift guard in probe
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_training=1;  // 0/1 training allowed (0 = frozen probe)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, accuracy_pct=0;
    int ops_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::teach2 fine-tuning probe metrics (synthetic feedback).
struct FineMetrics {
    int accuracy_pct=0, ops_generated=0;
    int eff_accuracy_target_pct=0, eff_sections=0;
    int eff_contradiction_tolerance_pct=0, eff_headroom_pct=0;
    int eff_accuracy_pct=0, violation_count=0;
    int correct_calls=0, untested_pct=0, examples_used=0;
    int examples_total=0, train_pct=0, drift_checks=0, conflicts=0;
    int snapshots_restored=0, eval_total=0;
    int eval_checks=0, sampled_examples=0, audit_checked=0, changed=0;
    int roundtrip_error_x1000=0, wrong_calls=0, trained_examples=0, sections_seen=0;
    bool within_budget=false, fine_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string strategy_name, scope_kind, checksum;
};
FineMetrics fine_metrics(const Profile& x);
// Deterministic description -> fine-tune profile. Confidence from
// matched signals; output requests never enable output.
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
    //     prefix-name|examples|accuracy-target|contradiction-tolerance|sections|confidence-floor|
    //     adapters|epochs|probe-budget|ops-budget|lr|
    //     snapshot-cycles|audit-window|confidence|conflict-cap-pct|cooldown-ms|
    //     sample|min-headroom|untested-cap (delta clamped)|
    //     mode|strategy|scope (arg)|drift-guard|confirm-required|
    //     allow-training (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-FINEDEPTH-2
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
} // namespace lumen::finedepth
#endif
