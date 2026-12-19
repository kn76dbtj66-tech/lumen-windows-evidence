#ifndef LUMEN_SCHEDDEPTH_HPP
#define LUMEN_SCHEDDEPTH_HPP
// S25.01 depth: output frame scheduler depth (rate, jitter).
// Registry/model only, separate from ShowEngine (Luna): stage is a
// validated intent, never applied here; no DMX/network output (TX OFF).
// Simulation reuses engine2::FrameScheduler on synthetic timestamps
// (deterministic, virtual frames only, nothing transmits).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::scheddepth {
struct Profile {
    std::string id, name, policy{"skip"}, note;  // skip|burst|clamp
    int rate_millihz=40000;   // 1000..240000 (1..240 Hz)
    int universes=8;          // 1..64
    int phase_us=0;           // 0..100000
    int budget_pct=80;        // frame cost budget = period * pct/100
    int max_burst=3;          // 1..32 (burst policy cap)
    int jitter_budget_us=1000;// 0..50000
    int cost_us=800;          // estimated frame compute, 0..100000
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    double rate_hz=0, period_us=0, budget_us=0, headroom_us=0;
    double load_pct=0;              // cost / budget * 100
    double slots_per_sec=0;         // universes*512*rate (plan proxy)
    int score=0;                    // 0..100 deterministic grade
    bool over_budget=false, rate_over_dmx=false, jitter_tight=false;
    std::string grade;              // A..F
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
struct SimResult {
    long long issued=0, skipped=0, late=0;
    double max_lateness_us=0, jitter_stddev_us=0, mean_lateness_us=0;
    std::string quality;            // full|reduced|minimal
};
// Deterministic synthetic run: frames at period + patterned jitter
// (0, +j/2, +j/4, +j, stall every 97th) through engine2 scheduler.
SimResult simulate(const Profile& x, int frames=480);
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
    //     prefix-name|rate|universes|budget|cost|jitter (num delta) |
    //     policy (arg=skip|burst|clamp)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-SCHED-2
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
} // namespace lumen::scheddepth
#endif
