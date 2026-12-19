#ifndef LUMEN_RECDEPTH_HPP
#define LUMEN_RECDEPTH_HPP
// S17.07 depth: metric reconstruction from annotated points
// (triangulation, confidence + residuals). Profile declares
// venue mode / camera layout / metric reference kind and limits
// (cameras, baseline, distance, annotation noise px, outlier
// share, RMS error cap mm, references, confidence floor); the
// probe runs the REAL lumen::stagecapture projectToShot /
// rayForAnnotation / triangulate / estimateScale / reconstruct
// pipeline on deterministic SYNTHETIC annotated points (known
// truth, so RMS error vs truth is measured, never invented):
// resolved %, unresolved, high-residual, false-resolved
// (error over cap), scale error, session resolved entities.
// HONEST LIMITS: synthetic annotations only (no camera, no
// image decoding, no CV/ML detection, no photogrammetry on
// real photos), estimates never rigging/structural data,
// registry separate from Stage Designer/ShowEngine (profile
// never applied, export is intent only). TX OFF, RDM/laser
// BLOCKED.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::recdepth {
struct Profile {
    std::string id, name, mode{"theatre"}, layout{"arc"}, note;
    // mode: theatre|concert|club|arena|studio|outdoor|broadcast|custom
    // layout: arc|line|grid|orbit
    // reference: segment|height|single|multi
    std::string reference{"segment"};
    std::string description;  // reconstruction setup description
    int probe_points=24;  // 6..64 synthetic annotated points in probe
    int resolved_target_pct=80;  // 10..100 resolved-points target %
    int residual_tolerance_pct=50;  // 0..100 tolerated high-residual %
    int cameras=4;  // 1..9 cameras (triangulation needs >=2 views)
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int baseline_x10=80;  // 0..180 camera baseline x10 m (0..18 m)
    int noise_px_x10=10;  // 0..40 annotation noise x10 px (0..4 px)
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int ops_budget=4096;  // 0..8192 probe ops budget
    int error_cap_mm=150;  // 10..1000 RMS error cap mm vs truth
    int outlier_cap_x10=0;  // 0..30 outlier annotation share % injected
    int references=3;  // 0..60 metric references (0=no scale anchor)
    int confidence_pct=80;  // 0..100 declared confidence
    int unresolved_cap_pct=20;  // 0..100 unresolved cap %
    int distance_x10=140;  // 0..300 camera distance x10 m (0..30 m)
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int untested_cap=16;  // 0..64 tolerated untested %
    int scale_required=1;  // 0/1 metric scale anchor required
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_export=1;  // 0/1 export intent allowed (0 = forbidden)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, recon_ok=false, stageable=false;
    int warnings=0, score=0, resolved_pct=0;
    int ops_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real stagecapture triangulation probe metrics (synthetic points).
struct RecMetrics {
    int resolved_pct=0, ops_generated=0;
    int eff_resolved_target_pct=0, eff_cameras=0;
    int eff_residual_tolerance_pct=0, eff_headroom_pct=0;
    int eff_resolved_pct=0, violation_count=0;
    int resolved_clean=0, untested_pct=0, points_used=0;
    int points_total=0, granted_pct=0, rec_checks=0, probe_errors=0;
    int false_resolved=0, eval_total=0;
    int rms_error_mm=0, scale_error_pct_x10=0, mean_confidence_pct=0;
    int session_resolved=0, session_total=0, mean_residual_mm=0;
    int eval_checks=0, sampled_points=0, annotations_checked=0, high_residual_count=0;
    int error_breach_mm=0, unresolved_count=0, points_checked=0, cameras_seen=0;
    bool within_budget=false, recon_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string layout_name, reference_kind, checksum;
};
RecMetrics rec_metrics(const Profile& x);
// Deterministic description -> reconstruction profile. Confidence
// from matched signals; output requests never enable output and
// only ever tighten (export off, scale anchor required).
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
    //     prefix-name|probe-points|resolved-target|residual-tolerance|cameras|confidence-floor|
    //     baseline|noise|probe-budget|ops-budget|error-cap|
    //     outlier-cap|references|confidence|unresolved-cap-pct|distance|
    //     sample|min-headroom|untested-cap (delta clamped)|
    //     mode|layout|reference (arg)|scale-required|confirm-required|
    //     allow-export (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-RECDEPTH-2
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
} // namespace lumen::recdepth
#endif
