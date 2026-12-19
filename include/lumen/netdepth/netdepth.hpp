#ifndef LUMEN_NETDEPTH_HPP
#define LUMEN_NETDEPTH_HPP
// M12.03 depth: multi-operator networking session registry.
// Derived state is a deterministic session model over the declared
// profile: quorum by topology, presence coverage from heartbeat vs
// lock TTL, loss-adjusted effective operators, message/bandwidth/
// sync-latency estimates and safety gates (auth declared, transport
// present, admin present, link-quality floor, latency budget).
// Simulated only: no socket is opened, no operator really joins, no
// authentication/encryption is performed, no live show state is
// read; simulated loss/load/link-quality only; without a simulated
// transport: awaiting_transport. Registry/model only, separate from
// ShowEngine: stage is a validated intent, never applied here; no
// DMX/network output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::netdepth {
struct Profile {
    std::string id, name, topology{"star"}, conflict_policy{"reject"}, note;
    // topology: star|mesh|ring|chain
    // conflict_policy: reject|merge|queue|last-writer
    int operators=4;           // 1..64 declared operators in session
    int heartbeat_ms=1000;     // presence heartbeat (declared set)
    int lock_ttl_s=30;         // 5..300 lock time-to-live seconds
    int redundancy=2;          // 1..4 redundant links/paths
    int retry_max=3;           // 0..7 retransmit retries
    int backoff_max_s=8;       // 1..64 max backoff seconds (power of two)
    int sync_interval_s=5;     // 1..60 state sync interval seconds
    int admins=1;              // 0..8 admin operators (<= operators)
    int loss_pct=2;            // 0..80 simulated packet loss %
    int bandwidth_pct=35;      // 0..100 simulated link load %
    int link_quality_pct=85;   // 0..100 simulated link quality %
    int auth_flag=1;           // 0|1 authentication declared required
    int transport_present=1;   // 0|1 simulated transport present
    int encryption_flag=1;     // 0|1 encryption declared (needs auth)
    int output_enabled=0;      // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, degraded=false, awaiting_transport=false;
    bool unauth_blocked=false, session_ok=false, safety_ok=false;
    std::string state, active, code;  // session/presence outcome
    int quorum=0, msgs_per_s=0, warnings=0, score=0;
    int presence_pct=0, load_pct=0, sync_latency_us=0, bandwidth_kbps=0;
    int effective_operators=0, lock_capacity=0, state_kb=0;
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
    //     prefix-name|operators|lockttl|redundancy|retries|backoff|sync|
    //     admins|loss|bandwidth|linkquality (delta)|heartbeat (snap)|
    //     topology|policy (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-NETDEPTH-2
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
} // namespace lumen::netdepth
#endif
