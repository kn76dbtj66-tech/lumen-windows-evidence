#ifndef LUMEN_BINDDEPTH_HPP
#define LUMEN_BINDDEPTH_HPP
// S02.10 depth: UI-to-core binding layer registry (Qt models,
// live values). Profiles describe how a Photon page binds to the
// core (context property / Qt model / signal / polling, models,
// properties, delegates, refresh/debounce/batch, dirty cap,
// coalescing); derived state simulates 8 refresh ticks of live
// values (load/churn simulated, dirty coalescing, latency budget)
// and reuses lumen::convui diff cards as the staged-intent guard
// (frozen/awaiting-source diffs are rejected, never accepted).
// Registry/model only, separate from ShowEngine: stage is a
// validated intent, never applied here; no DMX/network output
// (TX OFF). The real bridges/panels stay the live binding layer;
// this registry audits their profiles, it does not replace them.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::binddepth {
struct Profile {
    std::string id, name, binding{"context"}, page{"live"}, note;
    // binding: context|model|signal|polling
    // page: live|programmer|patch|audio|effects|stage|console|settings
    int models=12;          // 1..256 Qt models / context objects
    int properties=240;     // 1..4096 bound properties (live values)
    int delegates=80;       // 0..2047 delegates (< properties)
    int refresh_ms=33;      // 16..1000 refresh period ms
    int debounce_ms=50;     // 0..5000 notify debounce ms
    int batch_ms=16;        // 0..1000 update batch window ms
    int dirty_cap_pct=80;   // 0..100 max dirty % per refresh
    int history_s=60;       // 1..3600 live-value history seconds
    int min_fresh_pct=40;   // 0..100 freshness floor %
    int load_pct=82;        // 0..100 simulated update load %
    int churn_pct=70;       // 0..100 simulated value churn %
    int frozen_flag=0;      // 0|1 operator froze live values
    int source_present=1;   // 0|1 core source present
    int coalesce_x10=10;    // 0..30 coalescing aggressiveness x0.1
    int output_enabled=0;      // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, coalesced=false, awaiting_source=false;
    bool frozen=false, guard_ok=false, budget_ok=false;
    std::string state, active, code;  // simulated binding outcome
    int properties_ready=0, coalesced_frames=0, warnings=0, score=0;
    int load_peak_pct=0, dirty_peak_pct=0, latency_us=0, frames=0;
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
    //     prefix-name|models|properties|delegates|refresh|debounce|batch|
    //     dirtycap|coalesce|history|minfresh|load|churn (delta)|
    //     binding|page (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-BIND-2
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
} // namespace lumen::binddepth
#endif
