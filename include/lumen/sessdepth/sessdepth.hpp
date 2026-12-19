#ifndef LUMEN_SESSDEPTH_HPP
#define LUMEN_SESSDEPTH_HPP
// S27.02 depth: multi-operator session protocol registry.
// Derived state reuses lumen::multiop (Session join/roles/
// permissions, heartbeat presence + expiry, programmer/executor
// locks, version-vector apply). Model only: no socket opened, no
// peer contacted, network never enabled here; a profile with
// net OFF is awaitingJoin (operator action). Registry/model only,
// separate from ShowEngine: stage is a validated intent, never
// applied here; no DMX/network output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::sessdepth {
struct Profile {
    std::string id, name, mode{"leader"}, sync{"version-vector"}, note;
    // mode: leader|peer|observer|manual
    // sync: version-vector|lock-step
    int channel=1;           // 1..256 logical session channel
    int operators=3;           // 1..16 operators in session
    int admins=2;            // 0..15 admin-role operators (< operators)
    int heartbeat_ms=500;          // 100..60000 heartbeat period
    int timeout_ms=5000;      // 500..120000 presence expiry timeout
    int lease_ms=10000;    // 0..300000 lock lease
    int max_locks=4;       // 1..64 locks per operator budget
    int window_s=60;          // 1..3600 conflict window seconds
    int min_presence=40;        // 0..100 presence floor %
    int lead_presence=95;       // 0..100 simulated leader presence %
    int peer_presence=90;       // 0..100 simulated peer presence %
    int lead_conn=1;          // 0|1 simulated leader present
    int peer_conn=1;          // 0|1 simulated peers present
    int net_enabled=0;        // 0|1 informational only, never flipped
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, redundant=false, awaiting_join=false;
    bool leaderless=false, takeover=false, version_ok=false;
    std::string state, active, code;  // multiop simulation outcome
    int eligible=0, switches=0, warnings=0, score=0;  // switches=locks held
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
    //     prefix-name|channel|operators|admins|heartbeat|timeout|lease|
    //     locks|window|minpresence|leadpresence|peerpresence (delta)|
    //     mode|sync (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-SESS-2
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
} // namespace lumen::sessdepth
#endif
