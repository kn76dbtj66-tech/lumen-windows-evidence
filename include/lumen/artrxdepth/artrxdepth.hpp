#ifndef LUMEN_ARTRXDEPTH_HPP
#define LUMEN_ARTRXDEPTH_HPP
// S24.01 depth: Art-Net receive depth (listen-only). Profile declares
// context/merge policy/scope; the probe builds deterministic synthetic
// ArtDmx/ArtPollReply datagrams (labelled, loopback IPs, no socket
// opened, nothing transmitted) and runs the real lumen::net2
// parseArtNet/ReceiveEngine ingest: applied/shadowed, duplicate and
// out-of-order sequence drops, malformed rejection, discovery nodes,
// monitor checksum and source-loss tick are measured, never invented.
// HONEST LIMITS: no real NIC/socket/Art-Net node is touched in the
// probe (net2 UDP listener evidence stands separately), received
// values land only in the in-memory monitor. Registry/model only:
// stage is a validated intent, never applied; TX OFF.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::artrxdepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"htp"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (merge): latest|htp|strict|monitor
    // scope: full|dmx|discovery|mixed
    std::string scope{"full"};
    std::string description;  // receive-session description
    int universes=4;  // 1..16 Art-Net universes (15-bit port-address low) in probe
    int accept_target_pct=80;  // 30..95 applied-frame target %
    int loss_tolerance_pct=18;  // 5..60 tolerated duplicate/OOO %
    int event_history=4;  // 1..32 event history depth
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int sources=2;  // 0..8 probe sources per universe
    int probe_frames=6;  // 1..32 probe frames per source
    int ingest_budget_ms=16;  // 10..2000 declared probe ingest budget
    int malformed_budget=24;  // 0..64 malformed-datagram budget
    int primary_share_pct=55;  // 0..100 primary-source share % (declared)
    int tick_steps=1;  // 0..3 source-loss tick steps
    int monitor_cache=32;  // 0..128 monitor universes cache cap
    int confidence_pct=80;  // 0..100 declared confidence
    int drop_cap_pct=10;  // 0..100 dropped cap %
    int discovery_ttl_s=3600;  // 0..86400 discovery TTL s
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int drop_cap=4;  // 0..16 tolerated dropped (dup+OOO+malformed)
    int strict_sequence=1;  // 0/1 strict sequence accounting
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_discovery=1;  // 0/1 ArtPollReply discovery allowed
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int monitors=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real net2 Art-Net receive probe metrics.
struct RxMetrics {
    int coverage_pct=0, monitors=0;
    int eff_accept_target_pct=0, eff_sources=0;
    int eff_loss_tolerance_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int discovery_nodes=0, dropped=0, universes_used=0;
    int malformed=0, datagrams_total=0;
    int duplicates=0, applied=0, events=0, changed=0;
    int out_of_order=0, shadowed=0, stale_sources=0, sources_seen=0;
    bool within_budget=false, monitor_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string merge_name, scope_kind, checksum;
};
RxMetrics rx_metrics(const Profile& x);
// Deterministic description -> receive profile. Confidence from
// matched signals; transmit requests never become a receiver.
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
    //     prefix-name|universes|accept-target|loss-tolerance|event-history|confidence-floor|
    //     sources|probe-frames|ingest-budget|malformed-budget|primary-share|
    //     tick-steps|monitor-cache|confidence|drop-cap-pct|discovery-ttl|
    //     sample|min-headroom|drop-cap (delta clamped)|
    //     purpose|policy|scope (arg)|strict-sequence|confirm-required|
    //     allow-discovery (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-ARTRXDEPTH-2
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
    std::vector<std::string> diagnostics_uncached() const;
    void log(std::string s) { audit_.push_back(std::move(s)); }
};
} // namespace lumen::artrxdepth
#endif
