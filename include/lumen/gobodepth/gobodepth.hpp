#ifndef LUMEN_GOBODEPTH_HPP
#define LUMEN_GOBODEPTH_HPP
// S18.02 depth: gobo projection rendering registry. Derived
// footprint/transmission reuse lumen::gobo (projectFootprint,
// meanTransmission, procedural patterns). Registry/model only,
// separate from ShowEngine: stage is a validated intent, never
// applied here; relative intensity only, no photometric claim,
// no GPU shader claim, no DMX/network output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::gobodepth {
struct Profile {
    std::string id, name, pattern{"breakup"}, plane{"floor"}, note;
    // pattern: open|breakup|dots|bars|radial|leaf|geometric
    // plane: floor (tilt from nadir) | wall (tilt from horizontal)
    int height_mm=6000;       // 500..30000 fixture height / wall distance
    int tilt_x10=200;         // 0..800 (0..80.0 deg)
    int beam_half_x10=150;    // 10..790 (1..79 deg half-angle)
    int focus_pct=85;         // 0..100
    int intensity_x100=100;   // 0..1000 relative units x100
    int rotation_deg=0;       // 0..359 indexed
    int spin_x10=0;           // -7200..7200 deg/s x10
    int shake_amp_x10=0;      // 0..450
    int shake_hz_x10=20;      // 1..200
    int tint_r=100, tint_g=100, tint_b=100;  // 0..100 %
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, grazing=false, soft_focus=false, dim=false;
    double throw_m=0, semi_major_m=0, semi_minor_m=0, keystone=1;
    double incidence_deg=0, blur_m=0, peak=0, transmission=0;
    double eff_peak=0, area_m2=0, center_offset_m=0;
    int score=0; std::string grade;  // A..F deterministic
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
    //     prefix-name|height|tilt|beam|focus|intensity|spin (num delta)|
    //     pattern|plane (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-GOBO-2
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
} // namespace lumen::gobodepth
#endif
