#ifndef LUMEN_NETREDDEPTH_HPP
#define LUMEN_NETREDDEPTH_HPP
// S24.06 depth: network redundancy & failover depth (dual-path
// A/B model). Profile declares context/route policy/scope; the probe
// runs the real lumen::netred NetRed simulation (seeded, in-memory):
// same sequence-tagged frame on both paths, first-arrival wins,
// duplicates suppressed, health/hysteresis/holdoff preference, SIM
// link-down failover + recover, loop quarantine accounting are
// measured, never invented. Distinct from S39.21 adapter failover.
// HONEST LIMITS: no socket/NIC/switch/Art-Net/sACN transmit is
// touched; paths are labelled SIM, failover timing is frame-step
// model time, not hardware. Registry/model only: stage is a
// validated intent, never applied; TX OFF.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::netreddepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"redundant"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (route): redundant|only-a|only-b|manual
    // scope: full|failover|dedupe|mixed
    std::string scope{"full"};
    std::string description;  // redundancy-session description
    int universes=4;  // 1..16 routed universes in probe
    int accept_target_pct=80;  // 30..95 accepted-frame target %
    int loss_tolerance_pct=18;  // 5..60 tolerated lost/gap %
    int event_history=4;  // 1..32 event history depth
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int paths=2;  // 0..2 declared network paths (A/B)
    int probe_ticks=8;  // 1..32 probe ticks (25ms each, 40Hz model)
    int sim_budget_ms=16;  // 10..2000 declared probe sim budget
    int duplicate_budget=128;  // 0..256 suppressed-duplicate budget
    int hysteresis_x10=100;  // 0..200 health hysteresis x10 (10.0pt)
    int fault_steps=1;  // 0..3 SIM fault steps (A link-down/recover)
    int dedupe_window=128;  // 0..512 declared dedupe window (frames)
    int confidence_pct=80;  // 0..100 declared confidence
    int drop_cap_pct=10;  // 0..100 lost cap %
    int holdoff_ms=2000;  // 250..10000 anti-flap holdoff ms
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int drop_cap=16;  // 0..64 tolerated lost frames
    int auto_preference=1;  // 0/1 auto path preference
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_failover=1;  // 0/1 SIM failover allowed in probe
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int routed_universes=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::netred dual-path redundancy probe metrics (SIM).
struct RedMetrics {
    int coverage_pct=0, routed_universes=0;
    int eff_accept_target_pct=0, eff_paths=0;
    int eff_loss_tolerance_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int healthy_paths=0, dropped=0, universes_used=0;
    int switches=0, health_a_pct=0, health_b_pct=0;
    int loop_detected=0, frames_total=0;
    int duplicates=0, accepted=0, events=0, changed=0;
    int gaps=0, degraded_paths=0, failovers=0, paths_seen=0;
    bool within_budget=false, redundancy_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string route_name, scope_kind, checksum;
};
RedMetrics red_metrics(const Profile& x);
// Deterministic description -> redundancy profile. Confidence from
// matched signals; transmit requests never enable output (SIM).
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
    //     paths|probe-ticks|sim-budget|duplicate-budget|hysteresis|
    //     fault-steps|dedupe-window|confidence|drop-cap-pct|holdoff|
    //     sample|min-headroom|drop-cap (delta clamped)|
    //     purpose|policy|scope (arg)|auto-preference|confirm-required|
    //     allow-failover (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-NETREDDEPTH-2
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
} // namespace lumen::netreddepth
#endif
