#ifndef LUMEN_FAILDEPTH_HPP
#define LUMEN_FAILDEPTH_HPP
// S39.21 depth: multi-adapter sync & redundant output (A/B failover)
// registry. Derived state reuses lumen::hal4 (FailoverGroup /
// FailoverPolicy / CandidateObservation simulation, validatePolicy,
// validateCandidates). Advisory only: no device opened, no frame
// sent, output never enabled here; a carrier with output OFF is
// awaitingEnable (operator action). Registry/model only, separate
// from ShowEngine: stage is a validated intent, never applied
// here; no DMX/network output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::faildepth {
struct Profile {
    std::string id, name, mode{"revertive"}, sync{"make-before-break"}, note;
    // mode: revertive|nonrevertive|pinned|manual
    // sync: make-before-break|break-before-make
    int universe=1;           // 1..256 logical universe
    int adapters=2;           // 1..8 candidates in group
    int backups=1;            // 0..7 backup-role candidates (< adapters)
    int fail_ms=500;          // 0..60000 debounce before switch
    int recover_ms=5000;      // 0..120000 stable-before-revert hold
    int cooldown_ms=10000;    // 0..300000 elective switch gap
    int max_switches=4;       // 1..64 flap budget per window
    int window_s=60;          // 1..3600 flap window seconds
    int min_health=40;        // 0..100 eligibility floor
    int prim_health=95;       // 0..100 simulated primary health
    int back_health=90;       // 0..100 simulated backup health
    int prim_conn=1;          // 0|1 simulated primary connected
    int back_conn=1;          // 0|1 simulated backup connected
    int out_enabled=0;        // 0|1 informational only, never flipped
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, redundant=false, awaiting_enable=false;
    bool all_down=false, emergency_switch=false, damped=false;
    std::string state, active, code;  // hal4 decision at simulation tick
    int eligible=0, switches=0, warnings=0, score=0;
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
    //     prefix-name|universe|adapters|backups|fail|recover|cooldown|
    //     switches|window|minhealth|primhealth|backhealth (num delta)|
    //     mode|sync (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-FAIL-2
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
} // namespace lumen::faildepth
#endif
