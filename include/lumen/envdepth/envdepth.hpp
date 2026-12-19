#ifndef LUMEN_ENVDEPTH_HPP
#define LUMEN_ENVDEPTH_HPP
// S29.04 depth: safety envelope depth (strobe/intensity/movement).
// Profile declares envelope mode/strategy/scope and caps (strobe
// <=3.0 Hz hard ceiling in this registry, flash budget/min,
// intensity cap, rise slew, confidence floor, stale guard,
// cooldown, zones, photosensitive guard); the probe runs the real
// lumen::director2 SafetyEnvelope (clamp + violation codes, red
// strobe denial, flash budget, stale fail-safe, low-confidence
// cap, audience cap, slew, blackout/emergency precedence),
// lumen::safety2 StrobeLimiter + flash detection/analysis and
// lumen::envelope TightenOnlyAdapter + Director zone caps on a
// labelled SYNTHETIC intent stream (deterministic LCG, adversarial
// share included): granted-clean %, clamped/denied counts, cap
// breach (must stay 0), guard sub-checks. Measured, never invented.
// HONEST LIMITS: synthetic intents only (no real rig/audio, no
// medical/photosensitivity certification - defaults are conservative
// placeholders, venue warnings + qualified personnel remain
// required), registry separate from ShowEngine/Director live
// (envelope profile never applied), no output. Stage is a validated
// intent only; TX OFF, RDM/laser BLOCKED.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::envdepth {
struct Profile {
    std::string id, name, mode{"standard"}, strategy{"clamp"}, note;
    // mode: strict|standard|photosensitive|children|broadcast|club|theatre|custom
    // strategy: clamp|deny|tighten|budget
    // scope: full|strobe|intensity|movement
    std::string scope{"full"};
    std::string description;  // safety-envelope description
    int probe_intents=24;  // 6..64 synthetic intents in probe stream
    int safety_target_pct=30;  // 10..100 granted-clean target %
    int clamp_tolerance_pct=80;  // 0..100 tolerated clamped %
    int zones=4;  // 1..9 declared zones (ceiling has 8)
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int flash_budget_min=60;  // 0..180 flashes/minute budget
    int rise_per_sec_x10=20;  // 0..40 intensity rise slew x10 /s
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int ops_budget=4096;  // 0..8192 probe ops budget
    int intensity_cap_x1000=950;  // 10..1000 intensity cap x1000
    int strobe_cap_x10=30;  // 0..30 strobe cap x10 Hz (<=3.0 hard)
    int stale_after_sec=3;  // 0..60 stale-input guard sec (0=missing)
    int confidence_pct=80;  // 0..100 declared confidence
    int violation_cap_pct=40;  // 0..100 denied-strobe cap %
    int cooldown_sec=5;  // 0..300 limiter cooldown sec
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int untested_cap=16;  // 0..64 tolerated untested %
    int photosensitive_guard=0;  // 0/1 photosensitive mode in probe
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_strobe=1;  // 0/1 strobe allowed at all (0 = strobe off)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, safety_pct=0;
    int ops_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real director2+safety2+envelope probe metrics (synthetic intents).
struct EnvMetrics {
    int safety_pct=0, ops_generated=0;
    int eff_safety_target_pct=0, eff_zones=0;
    int eff_clamp_tolerance_pct=0, eff_headroom_pct=0;
    int eff_safety_pct=0, violation_count=0;
    int granted_clean=0, untested_pct=0, intents_used=0;
    int intents_total=0, granted_pct=0, guard_checks=0, probe_errors=0;
    int strobe_granted=0, eval_total=0;
    int eval_checks=0, sampled_intents=0, intents_checked=0, clamped_count=0;
    int cap_breach_x1000=0, denied_count=0, envelope_checked=0, zones_seen=0;
    bool within_budget=false, envelope_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string strategy_name, scope_kind, checksum;
};
EnvMetrics env_metrics(const Profile& x);
// Deterministic description -> safety-envelope profile. Confidence
// from matched signals; output requests never enable output and
// never loosen caps (strobe cap stays <=3.0 Hz).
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
    //     prefix-name|probe-intents|safety-target|clamp-tolerance|zones|confidence-floor|
    //     flash-budget|rise-per-sec|probe-budget|ops-budget|intensity-cap|
    //     strobe-cap|stale-after|confidence|violation-cap-pct|cooldown|
    //     sample|min-headroom|untested-cap (delta clamped)|
    //     mode|strategy|scope (arg)|photosensitive-guard|confirm-required|
    //     allow-strobe (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-ENVDEPTH-2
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
} // namespace lumen::envdepth
#endif
