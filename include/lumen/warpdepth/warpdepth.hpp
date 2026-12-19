#ifndef LUMEN_WARPDEPTH_HPP
#define LUMEN_WARPDEPTH_HPP
// S20.04 depth: projection mapping & warping depth. Profile
// declares purpose/mapping policy/scope; the probe builds virtual
// surfaces and runs the real lumen::warp geometry (corner-pin
// homography solve + residuals, mesh forward/inverse round-trip,
// edge-blend feather sum, polygon mask alpha, destToSource sample
// coverage/overlap, CPU raster checksum), measured, never invented.
// HONEST LIMITS: no projector/display/LED sender/GPU/DMX/network
// output is touched; surfaces/projectors are virtual model only,
// raster is the small CPU reference. Registry only: stage is a
// validated intent, never applied; TX OFF.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::warpdepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"corner-pin"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (mapping): corner-pin|mesh|blend|manual
    // scope: full|geometry|blend|mixed
    std::string scope{"full"};
    std::string description;  // mapping-session description
    int surfaces=4;  // 1..16 virtual surfaces in probe
    int coverage_target_pct=80;  // 30..95 covered-sample target %
    int distortion_tolerance_pct=18;  // 5..60 tolerated area distortion %
    int history_depth=4;  // 1..32 calibration history depth
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int projectors=2;  // 0..8 declared virtual projectors
    int probe_steps=8;  // 1..32 probe grid steps per axis
    int render_budget_ms=16;  // 10..2000 declared probe render budget
    int overlap_budget=128;  // 0..256 overlap-sample budget
    int feather_x10=100;  // 0..200 blend feather x10 (10.0%)
    int mask_steps=1;  // 0..3 mask inset steps in probe
    int mesh_window=128;  // 0..512 declared mesh-point window
    int confidence_pct=80;  // 0..100 declared confidence
    int mask_cap_pct=10;  // 0..100 masked-sample cap %
    int settle_ms=2000;  // 250..10000 calibration settle ms
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int uncovered_cap=16;  // 0..64 tolerated uncovered %
    int auto_blend=1;  // 0/1 auto edge blend
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_mesh=1;  // 0/1 mesh warp allowed in probe
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int mapped_surfaces=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::warp geometry probe metrics (virtual surfaces).
struct WarpMetrics {
    int coverage_pct=0, mapped_surfaces=0;
    int eff_coverage_target_pct=0, eff_projectors=0;
    int eff_distortion_tolerance_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int valid_surfaces=0, uncovered_pct=0, surfaces_used=0;
    int blend_edges=0, area_pct=0, blend_sum_pct=0;
    int mask_count=0, samples_total=0;
    int overlap_samples=0, covered_samples=0, mesh_points=0, changed=0;
    int residual_x1000=0, invalid_surfaces=0, mesh_surfaces=0, projectors_seen=0;
    bool within_budget=false, warp_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string mapping_name, scope_kind, checksum;
};
WarpMetrics warp_metrics(const Profile& x);
// Deterministic description -> warping profile. Confidence from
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
    //     prefix-name|surfaces|coverage-target|distortion-tolerance|history-depth|confidence-floor|
    //     projectors|probe-steps|render-budget|overlap-budget|feather|
    //     mask-steps|mesh-window|confidence|mask-cap-pct|settle|
    //     sample|min-headroom|uncovered-cap (delta clamped)|
    //     purpose|policy|scope (arg)|auto-blend|confirm-required|
    //     allow-mesh (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-WARPDEPTH-2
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
} // namespace lumen::warpdepth
#endif
