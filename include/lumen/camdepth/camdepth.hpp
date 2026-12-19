#ifndef LUMEN_CAMDEPTH_HPP
#define LUMEN_CAMDEPTH_HPP
// M8.01 depth: Quick3D scene & camera rig. Deterministic IT/EN
// description parser builds a validated camera-rig profile
// (scene/rig/look-mode/FOV/azimuth/smoothing/keyframes/duration/
// radius/keep-out/angular-rate cap); path quality is measured with
// the real viz2 camera-path analysis (presetFigureEight /
// presetDollyZoom / presetFlythrough + analyzePath). Registry/model
// only, separate from ShowEngine and from the Stage3D scene: stage
// is a validated intent, never applied here; no DMX/network output
// (TX OFF), angular rate hard-capped at 90.0 deg/s in validation.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::camdepth {
struct Profile {
    std::string id, name, scene{"concert"}, rig{"orbit"}, note;
    // scene: concert|theatre|club|broadcast|corporate|worship|custom
    // rig: orbit|dolly|crane|static|flythrough|figure-eight|dolly-zoom|top
    // look_mode: keyframed|fixed|track|ahead
    std::string look_mode{"keyframed"};
    std::string description;  // source shot description
    int fov_deg=50;           // 10..120 vertical FOV
    int azimuth_deg=0;        // 0..359 start azimuth
    int smoothing_pct=50;     // 0..100 critically-damped smoothing
    int keyframe_count=8;     // 0..64 path keyframes
    int speed_pct=30;         // 0..100 path speed
    int duration_ms=16000;    // 0..120000 path duration
    int loop_delay_ms=0;      // 0..30000 loop delay
    int radius_m_x10=180;     // 0..500 orbit radius x0.1m
    int fixture_count=24;     // 0..512 fixtures framed in scene
    int max_angular_x10=450;  // 0..900 (90.0 deg/s safety cap)
    int keepout_count=2;      // 0..32 keep-out boxes declared
    int quality_pct=50;       // 0..100 viz2 analysis quality
    int output_enabled=0;     // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage=0, motion_pct=0;
    int framing_pct=0, total_time_ms=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real viz2 path analysis for the profile's rig preset.
struct PathMetrics {
    double length_m=0, max_speed_mps=0, max_angular_deg_s=0;
    double min_height_m=0, max_height_m=0;
    int warnings=0;
};
PathMetrics path_metrics(const Profile& x);
// Deterministic description -> camera rig. Quality from viz2
// analyzePath on the generated preset path; id/name derived.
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
    //     prefix-name|fov|azimuth|smoothing|keyframes|speed|duration|
    //     loop-delay|radius|fixtures|angular|keepout (delta, clamped+
    //     validated)|scene|rig|look-mode (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-CAMDEPTH-2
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
    void log(std::string s) { audit_.push_back(std::move(s)); }
};
} // namespace lumen::camdepth
#endif
