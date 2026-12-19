#ifndef LUMEN_PLISTDEPTH_HPP
#define LUMEN_PLISTDEPTH_HPP
// S20.02 depth: media library, playback & playlists registry.
// Derived state builds a real lumen::media2 ContentLibrary +
// Playlist from the declared clips (name:kind:durSec:WxH:codec:
// rating[:missing] separated by ';') and runs media3 SearchIndex,
// health/duplicate/stats, playOrder (seeded shuffle) and
// totalDuration minus declared crossfades. Metadata only: no
// file is opened/decoded, no playback/output (TX OFF), registry
// separate from ShowEngine: stage is intent only.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::plistdepth {
struct Profile {
    std::string id, name, mode{"loop"}, proxy_policy{"proxy-ready"}, note;
    std::string clips{"intro:video:30:1920x1080:hap:5;logo:image:5:1024x1024:png:4;loop:video:60:1920x1080:hap:5"};
    // mode: sequential|loop|shuffle|audit
    // proxy_policy: proxy-ready|original-only|preview-only|locked-down
    int clip_cap=16;              // 1..64 max clips in playlist
    int duration_budget_s=600;    // declared set (s)
    int crossfade_ms=500;         // 0..5000 crossfade between clips
    int preload_clips=2;          // 1..4 clips preloaded ahead
    int missing_cap=3;            // 0..7 tolerated missing/unhealthy
    int layer_cap=8;              // 1..64 output layers (power of two, intent only)
    int title_cap=24;             // 1..60 max clip title length
    int codec_count=3;            // 0..8 declared supported codecs
    int cpu_load_pct=2;           // 0..80 simulated decode load %
    int complexity_pct=35;        // 0..100 declared complexity %
    int confidence_pct=85;        // 0..100 declared confidence %
    int rights_flag=1;            // 0|1 rights declared
    int decoder_present=1;        // 0|1 decoder backend declared present
    int gapless_flag=1;           // 0|1 gapless declared (needs rights)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, degraded=false, awaiting_decoder=false;
    bool rights_blocked=false, playlist_ok=false, safety_ok=false;
    std::string state, active, code;  // outcome; active=proxy policy
    int clip_count=0, total_duration_s=0, warnings=0, score=0;
    int budget_pct=0, load_pct=0, seek_latency_us=0, clips_bytes=0;
    int healthy_count=0, search_hits=0, unique_codecs=0;
    int missing_count=0, effective_duration_s=0, duplicate_count=0;
    int rating_mean_x10=0;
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
    //     prefix-name|clipcap|crossfade|preload|missingcap|layercap|titlecap|
    //     codecs|cpuload|complexity|confidence (delta)|durationbudget (snap)|
    //     mode|proxy (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-PLISTDEPTH-2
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
} // namespace lumen::plistdepth
#endif
