#ifndef LUMEN_BEAMDEPTH_HPP
#define LUMEN_BEAMDEPTH_HPP
// M8.03 depth: beam cones, color & intensity rendering. Deterministic
// IT/EN description parser builds a validated beam-look profile
// (scene/shape/view/beam count/inner-outer cone/zoom/focus/iris/
// intensity/pan/tilt/RGB/strobe/gobo); render quality is measured
// with the real beams CPU model (BeamScene geometry + additive
// software raster checksum/mean/max luminance, front/side). CPU
// approximation only: no GPU volumetric (S18.04), no photometric
// claim. Registry/model only, separate from ShowEngine and from the
// live BeamsPanel scene: stage is a validated intent, never applied
// here; no DMX/network output (TX OFF), strobe hard-capped at
// 3.0 Hz in validation (photosafety).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::beamdepth {
struct Profile {
    std::string id, name, scene{"concert"}, shape{"fan"}, note;
    // scene: concert|theatre|club|broadcast|corporate|worship|custom
    // shape: pencil|narrow|medium|wide|wash|fan|cross|aerial
    // view_mode: front|side|both (beams raster view)
    std::string view_mode{"front"};
    std::string description;  // source look description
    int beam_count=8;         // 0..32 (beams kMaxBeams)
    int inner_deg=8;          // 1..60 full inner (hotspot) cone
    int outer_deg=18;         // 2..80 full outer cone, > inner
    int zoom_pct=50;          // 0..100 (beams zoom01)
    int focus_pct=50;         // 0..100 edge softness
    int iris_pct=100;         // 0..100 aperture
    int intensity_pct=90;     // 0..100 dimmer
    int pan_deg=0;            // -270..270 centre pan
    int tilt_deg=25;          // -20..135 centre tilt
    int color_rgb=100100100;  // packed r*1000000+g*1000+b, each 0..100
    int strobe_hz_x10=0;      // 0..30 (3.0 Hz photosafety cap)
    int gobo_id=-1;           // -1 none, 0..63 mask hook id
    int quality_pct=50;       // 0..100 beams raster quality
    int output_enabled=0;     // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage=0, spread_pct=0;
    int color_pct=0, cone_ratio_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real beams CPU render for the profile's beam look.
struct RenderMetrics {
    std::string checksum;      // beams raster FNV-1a hex
    double mean_luminance=0, max_luminance=0;
    double base_radius_m=0, length_m=0, eff_outer_deg=0;
    int beams_rendered=0, beams_truncated=0;
    std::string surface;       // floor|wall|none (centre beam)
};
RenderMetrics render_metrics(const Profile& x);
// Deterministic description -> beam look. Quality from beams raster
// analysis of the generated look; id/name derived.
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
    //     prefix-name|beams|inner|outer|zoom|focus|iris|intensity|
    //     pan|tilt|strobe|gobo (delta, clamped+validated, strobe cap
    //     3.0Hz)|scene|shape|view-mode (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-BEAMDEPTH-2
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
} // namespace lumen::beamdepth
#endif
