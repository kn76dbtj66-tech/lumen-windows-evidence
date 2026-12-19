#ifndef LUMEN_GENDEPTH_HPP
#define LUMEN_GENDEPTH_HPP
// S20.05 depth: generative visuals engine (audio-reactive).
// Profile declares venue purpose, scene policy
// (particles|ribbon|spectrum|tunnel|plasma) and drive scope
// (reactive|ambient|beat|monitor); the probe runs the REAL
// lumen::genvis CPU raster: simulated bands (labelled SIM, no audio
// input), derive() mapping, renderScene/blendFrames at bounded
// 128px width, lit-pixel coverage / mean luma / frame-delta flash
// metrics from the rendered frames.
// HONEST LIMITS: CPU procedural raster only -- no real audio input,
// no GPU shader, no decoder, no DMX/network/Spout/NDI output.
// Registry/model only: stage is a validated intent, never applied
// to ShowEngine; TX OFF, output interlock refuses ON.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::gendepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"spectrum"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (genvis scene): particles|ribbon|spectrum|tunnel|plasma
    // scope (drive): reactive|ambient|beat|monitor
    std::string scope{"reactive"};
    std::string description;  // generative description (IT/EN)
    int layers=2;  // 1..8 blended scene layers in probe
    int energy_target_pct=25;  // 5..95 lit-pixel coverage target %
    int reactivity_pct=10;  // 0..20 reactivity x10 (genvis 0..2)
    int trail_frames=4;  // 1..32 trail/crossfade frames
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int bands=4;  // 0..8 declared SIM bands (4 = bass/mid/high/level)
    int sim_frames=6;  // 1..32 probe frames per stream
    int sim_budget_ms=16;  // 10..2000 declared probe CPU budget
    int dark_budget=4;  // 0..64 dark-frame budget
    int width_px=1280;  // declared width, standard set 640..3840 (probe <=128)
    int blend_steps=1;  // 0..3 crossfade blend steps between layers
    int frame_cache=32;  // 0..128 declared frame-cache cap
    int confidence_pct=80;  // 0..100 declared confidence
    int dark_cap_pct=90;  // 0..100 dark-pixel cap %
    int hold_seconds=30;  // 0..120 scene hold seconds
    int brightness_pct=100;  // 5..150 brightness % (genvis 0..1.5)
    int min_headroom_pct=10;  // 0..100 min CPU budget headroom
    int pixel_cap=200000;  // 0..400000 tolerated dark pixels in probe
    int strict_quality=1;  // 0/1 strict quality gate to stage
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_flash=0;  // 0/1 high frame-delta flash allowed (safety)
    int height_px=720;  // 240..2160 declared height (even)
    int fps=30;  // 1..120 declared fps
    int particle_count=220;  // 0..400 particles (genvis budget cap)
    int beat_required=0;  // 0/1 beat pulse required in probe
    int palette=0;  // genvis palette index 0..3
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int frames_ok=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::genvis probe metrics (SIM bands/derive/render/blend).
struct GenMetrics {
    int coverage_pct=0, frames_ok=0;
    int eff_energy_target_pct=0, eff_bands=0;
    int eff_reactivity_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int pixels_lit=0, dark_pixels=0, layers_used=0;
    int frames_dark=0, mean_luma_x100=0;
    int pixels_dark=0, pixels_total=0;
    int renders=0, frames_rendered=0, events=0, renders_ok=0;
    int blended_frames=0, missing_bands=0, blend_bands=0, bands_seen=0;
    bool within_budget=false, gen_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string scene_name, scope_kind, checksum;
};
GenMetrics gen_metrics(const Profile& x);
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
    //     prefix-name|layers|energy-target|reactivity|trail-frames|confidence-floor|
    //     bands|sim-frames|sim-budget|dark-budget|width-px (step in rate set)|
    //     blend-steps|frame-cache|confidence|dark-cap-pct|hold-seconds|
    //     brightness|min-headroom|pixel-cap|height|fps|particles|beat-required|
    //     palette (delta clamped)|
    //     purpose|policy|scope (arg)|strict-quality|confirm-required|
    //     allow-flash (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-GENDEPTH-2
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
} // namespace lumen::gendepth
#endif
