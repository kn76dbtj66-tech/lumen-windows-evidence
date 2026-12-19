#ifndef LUMEN_BMPDEPTH_HPP
#define LUMEN_BMPDEPTH_HPP
// S14.05 depth: bitmap / pixel-matrix effects registry. Each
// profile is really rendered in-core by fx3::Bitmap generators
// and fx5 (BitmapClip materialize, analyze, dither, sampleArea,
// textBitmap): coverage/mean-luminance/contrast/unique colours,
// fixture-grid lit count + mean dimmer under the mapping mode,
// frame-to-frame luminance delta (photosafety flash gate) and an
// FNV raster hash are measured from the raster. Registry/model
// only: no image file is read, nothing is applied to ShowEngine
// or any fixture, safety caps never loosened, TX OFF, stage is
// intent only.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::bmpdepth {
struct Profile {
    std::string id, name, mode{"plasma"}, policy{"rgb"}, note;
    std::string text_content;  // text generator content
    // mode (generator): gradient|checker|bars|radial|plasma|noise|text|rings|chase|starfield|countdown|frame|cross
    // policy (mapping): rgb|rgbw|luminance|palette|alpha|hue
    int grid_cols=32; int grid_rows=16; int width_px=64; int height_px=32;
    int frames=16; int palette_colors=16; int fps=12; int cells=8;
    int threshold_pct=10; int opacity_pct=100; int contrast_pct=100;
    int bilinear_flag=1; int tile_flag=0; int animate_flag=1; int seed=7;
    int brightness_pct=100; int gamma_pct=100; int zoom_pct=100;
    int rotation_deg=0; int scroll_pct=0; int hue_deg=210;
    int wrap_mode=1; int dither_flag=0;
    int output_enabled=0;
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, degraded=false, awaiting_frames=false;
    bool text_blocked=false, mode_ok=false, safety_ok=false;
    bool incomplete=false, dither_applied=false;
    std::string state, active, code;  // outcome; active=policy
    std::string palette_state, render_state, raster_hash;
    int pixels=0, lit_pixels=0, warnings=0, score=0;
    int budget_pct=0, load_pct=0, est_render_us=0, text_bytes=0;
    int color_count=0, frames_rendered=0, unique_colors=0;
    int lit_fixtures=0, grid_fixtures=0, clipped_pixels=0;
    int coverage_pct=0, mean_lum_x1000=0, contrast_x100=0;
    int mean_dimmer_x1000=0, coverage_x1000=0;
    int render_errors=0, flash_conflicts=0; bool flash_alarm=false, caps_ok=false;
    std::string grade;  // A..F deterministic
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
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
    //     prefix-name|gridcols|width|height|frames|palette|fps|cells|
    //     threshold|opacity|contrast|brightness|gamma|zoom|rotation|
    //     scroll|hue|wrap|dither|seed (delta)|gridrows (snap)|
    //     mode|policy (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-BMPDEPTH-2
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
    std::optional<Proposal> generate(std::string_view description,
                                     std::string* err=nullptr) const;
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
} // namespace lumen::bmpdepth
#endif
