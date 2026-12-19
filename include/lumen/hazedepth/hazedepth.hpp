#ifndef LUMEN_HAZEDEPTH_HPP
#define LUMEN_HAZEDEPTH_HPP
// S18.04 depth: volumetric haze. Profile declares venue context,
// fluid policy (water-glycol|oil|co2|dry-ice) and distribution scope
// (even|layered|jets|mixed); the probe runs a real deterministic CPU
// density-field simulation (emitter injection, diffusion, decay,
// airflow advection on a 2D grid) and measures uniformity coverage,
// void/hotspot cells, gradient spikes and Beer-Lambert beam-ray
// transmittance/visibility. Nothing is invented: metrics come from
// the simulated field.
// HONEST LIMITS: CPU field model only, NOT a GPU volumetric renderer
// and no real haze machine/fan/sensor is touched; fluid coefficients
// are declared model constants, not lab measurements. Registry/model
// only: stage is a validated intent, never applied to ShowEngine;
// TX OFF, output interlock refuses ON.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::hazedepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"water-glycol"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (fluid): oil|water-glycol|co2|dry-ice
    // scope: even|layered|jets|mixed
    std::string scope{"even"};
    std::string description;  // haze-scene description
    int emitters=4;  // 1..8 probe hazer emitters
    int uniformity_target_pct=80;  // 30..95 exact-frame target %
    int gradient_tolerance_pct=5;  // 1..20 tolerated gradient tolerance %
    int fan_history=4;  // 1..32 event history depth
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int zones=4;  // 0..8 signal zones cycled over emitters
    int sim_steps=6;  // 1..32 probe frames per stream
    int sim_budget_ms=16;  // 10..2000 declared probe haze budget
    int hotspot_budget=4;  // 0..64 sync-error budget
    int grid_cells=4096;  // field cells, one of 256..16384 standard set
    int settle_steps=1;  // 0..3 injected-silence steps (4 frames each)
    int field_cache=32;  // 0..128 declared stream-history cap
    int confidence_pct=80;  // 0..100 declared confidence
    int void_cap_pct=10;  // 0..100 error cap %
    int decay_seconds=30;  // 0..120 hazer decay seconds
    int density_pct=80;  // 5..100 probe PCM amplitude %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int hotspot_cap=512;  // 0..16 tolerated errors (missing+sync+gradient_spikes)
    int strict_uniformity=1;  // 0/1 strict lock (exact TC required to stage)
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_airflow=1;  // 0/1 airflow advection allowed
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int covered_cells=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real CPU density-field simulation metrics.
struct HazeMetrics {
    int coverage_pct=0, covered_cells=0;
    int eff_uniformity_target_pct=0, eff_zones=0;
    int eff_gradient_tolerance_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int uniform_cells=0, bad_cells=0, emitters_used=0;
    int void_cells=0, mean_density_x100=0;
    int hotspot_cells=0, cells_total=0;
    int ray_matches=0, lit_cells=0, events=0, beam_visible_rays=0;
    int gradient_spikes=0, dark_zones=0, airflow_zones=0, zones_seen=0;
    bool within_budget=false, field_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string fluid_name, scope_kind, checksum;
};
HazeMetrics haze_metrics(const Profile& x);
// Deterministic description -> haze profile. Confidence from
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
    //     prefix-name|emitters|uniformity-target|gradient-tolerance|fan-history|confidence-floor|
    //     zones|sim-steps|sim-budget|hotspot-budget|grid-cells (step in rate set)|
    //     settle-steps|field-cache|confidence|void-cap-pct|decay-seconds|
    //     amplitude|min-headroom|error-cap (delta clamped)|
    //     purpose|policy|scope (arg)|strict-uniformity|confirm-required|
    //     allow-airflow (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-HAZEDEPTH-2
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
} // namespace lumen::hazedepth
#endif
