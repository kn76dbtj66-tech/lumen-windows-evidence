#ifndef LUMEN_AUTODEPTH_HPP
#define LUMEN_AUTODEPTH_HPP
// S29.01 depth: automatic mode end-to-end registry.
// Derived state reuses lumen::autoe2e (audio features -> section/
// energy -> intent -> safety envelope clamp -> virtual frame +
// decision log + stage latency). Model only: no microphone opened,
// no live audio captured, virtual frame only; a profile without
// simulated audio is awaiting_audio. Registry/model only,
// separate from ShowEngine: stage is a validated intent, never
// applied here; no DMX/network output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::autodepth {
struct Profile {
    std::string id, name, mode{"auto"}, source{"live"}, note;
    // mode: auto|assist|shadow|manual
    // source: live|file|synthetic|silent
    int universes=4;           // 1..64 virtual universes
    int fixtures=48;           // 1..512 fixtures driven (virtual)
    int strobe_fixtures=8;     // 0..511 strobe-capable fixtures (< fixtures)
    int frame_ms=25;           // 10..1000 pipeline frame period ms
    int dwell_ms=2000;         // 0..60000 section dwell ms
    int fade_ms=800;           // 0..30000 intent fade ms
    int cap_pct=80;            // 0..100 safety intensity cap %
    int window_s=60;          // 1..3600 energy window seconds
    int min_energy=40;        // 0..100 energy floor % (below: breakdown)
    int rms_pct=95;       // 0..100 simulated RMS %
    int onset_pct=90;       // 0..100 simulated onset %
    int beat_flag=1;          // 0|1 simulated beat present
    int audio_present=1;          // 0|1 simulated audio present
    int strobe_x10=10;         // 0..30 safety strobe cap (x0.1 Hz, <=3 Hz)
    int output_enabled=0;      // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_clamped=false, awaiting_audio=false;
    bool manual_takeover=false, takeover=false, safety_ok=false;
    std::string state, active, code;  // autoe2e simulation outcome
    int fixtures_ready=0, clamped_frames=0, warnings=0, score=0;
    int energy_pct=0, intensity_pct=0, latency_us=0, frames=0;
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
    //     prefix-name|universes|fixtures|strobe-fixtures|frame|dwell|fade|
    //     cap|strobe|window|minenergy|rms|onset (delta)|
    //     mode|source (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-AUTO-2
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
} // namespace lumen::autodepth
#endif
