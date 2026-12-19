#ifndef LUMEN_LOOKDEPTH_HPP
#define LUMEN_LOOKDEPTH_HPP
// M14.03 depth: look/cue generation from description. Deterministic
// IT/EN keyword parser (mood/palette/movement/numbers) generates a
// validated look recipe (intensity/hue/saturation/beams/speed/fade/
// cue/strobe-capped/haze) with confidence from matched signals.
// Registry/model only, separate from ShowEngine: stage is a validated
// intent, never applied here; no DMX/network output (TX OFF),
// strobe hard-capped at 3.0 Hz in validation.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::lookdepth {
struct Profile {
    std::string id, name, mood{"concert"}, palette{"warm"}, note;
    // mood: concert|theatre|club|broadcast|corporate|worship|custom
    // palette: warm|cool|amber|blue|magenta|cyan|white|rainbow|mono
    // movement: static|sweep|circle|fan|chase|wave
    std::string movement{"static"};
    std::string description;  // source description the look came from
    int intensity_pct=70;     // 0..100
    int hue_deg=40;           // 0..359
    int saturation_pct=60;    // 0..100
    int beam_count=8;         // 0..64
    int speed_pct=30;         // 0..100 movement speed
    int fade_ms=2000;         // 0..60000 cue fade
    int delay_ms=0;           // 0..30000 cue delay
    int cue_x10=10;           // 0..99990 cue number x0.1
    int fixtures_count=12;    // 0..512 fixtures in the look
    int strobe_hz_x10=0;      // 0..30 (3.0 Hz safety cap)
    int haze_pct=30;          // 0..100
    int confidence_pct=50;    // 0..100 parser confidence
    int output_enabled=0;     // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage=0, energy_pct=0;
    int contrast_pct=0, total_time_ms=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Deterministic description -> recipe. Returns profile with
// confidence from matched keyword/number signals; id/name derived.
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
    //     prefix-name|intensity|hue|saturation|beams|speed|fade|delay|
    //     cue|fixtures|strobe|haze (delta, clamped+validated)|
    //     mood|palette|movement (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-LOOKDEPTH-2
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
} // namespace lumen::lookdepth
#endif
