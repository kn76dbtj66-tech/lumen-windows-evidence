#ifndef LUMEN_ARCDEPTH_HPP
#define LUMEN_ARCDEPTH_HPP
// S29.06 depth: setlist / show-arc planning across songs.
// Profile declares arc mode/strategy/scope; the probe runs the real
// lumen::audio6 sequenceSetlist (greedy + 2-opt, Camelot/tempo/energy
// transition scoring, mood) and lumen::director4 planSetlist +
// ShowArc (peak-budget allocation, dramaturgy checks, fatigue /
// novelty / ceiling tightening) on labelled SYNTHETIC tracks
// (deterministic LCG): arc adherence, transition quality, peak /
// encore placement, duration vs target, setlist JSON round-trip.
// Measured, never invented. HONEST LIMITS: synthetic track features
// only (no real music, no audio capture/analysis, no trained model),
// heuristic weights, registry separate from ShowEngine/Director live
// (plan never applied), no output. Stage is a validated intent only;
// TX OFF, RDM/laser BLOCKED.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::arcdepth {
struct Profile {
    std::string id, name, mode{"build-cooldown"}, strategy{"twoopt"}, note;
    // mode: build|peak-middle|build-cooldown|flat|rising|closing|festival|custom
    // strategy: greedy|twoopt|peak-budget|dramaturgy
    // scope: full|set|act|song
    std::string scope{"full"};
    std::string description;  // setlist/show-arc description
    int songs=24;  // 6..64 synthetic songs in probe setlist
    int adherence_target_pct=55;  // 30..100 arc-adherence target %
    int transition_tolerance_pct=40;  // 0..80 tolerated weak-transition %
    int acts=2;  // 1..6 show acts
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int peak_songs=4;  // 0..16 declared peak-song (anthem) cap
    int twoopt_passes=2;  // 0..8 declared 2-opt passes (0=greedy only)
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int ops_budget=4096;  // 0..8192 transition-evaluation budget
    int energy_weight_x1000=500;  // 10..1000 energy-adherence weight x1000
    int encore_songs=1;  // 0..4 encore songs placed at the end
    int duration_target_min=120;  // 0..600 show duration target min (0=none)
    int confidence_pct=80;  // 0..100 declared confidence
    int conflict_cap_pct=25;  // 0..100 dramaturgy-issue cap %
    int transition_gap_sec=20;  // 0..300 declared transition gap sec
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int untested_cap=16;  // 0..64 tolerated untested %
    int fatigue_guard=1;  // 0/1 ShowArc fatigue/ceiling guard in probe
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_resequence=1;  // 0/1 resequence allowed (0 = order kept)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, adherence_pct=0;
    int ops_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real audio6+director4 setlist probe metrics (synthetic tracks).
struct ArcMetrics {
    int adherence_pct=0, ops_generated=0;
    int eff_adherence_target_pct=0, eff_acts=0;
    int eff_transition_tolerance_pct=0, eff_headroom_pct=0;
    int eff_adherence_pct=0, violation_count=0;
    int good_transitions=0, untested_pct=0, songs_used=0;
    int songs_total=0, sequence_pct=0, fatigue_checks=0, conflicts=0;
    int encores_placed=0, eval_total=0;
    int eval_checks=0, sampled_songs=0, transitions_checked=0, changed=0;
    int roundtrip_error_x1000=0, weak_transitions=0, sequenced_songs=0, acts_seen=0;
    bool within_budget=false, arc_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string strategy_name, scope_kind, checksum;
};
ArcMetrics arc_metrics(const Profile& x);
// Deterministic description -> setlist-arc profile. Confidence from
// matched signals; output requests never enable output.
Profile generate(std::string_view description, std::string_view mode);
struct BatchResult { int changed=0, skipped_locked=0, missing=0; };
struct Proposal { Profile profile; double score=0; std::string mode, rationale; };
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
    //     prefix-name|songs|adherence-target|transition-tolerance|acts|confidence-floor|
    //     peak-songs|twoopt-passes|probe-budget|ops-budget|energy-weight|
    //     encore-songs|duration-target|confidence|conflict-cap-pct|transition-gap|
    //     sample|min-headroom|untested-cap (delta clamped)|
    //     mode|strategy|scope (arg)|fatigue-guard|confirm-required|
    //     allow-resequence (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-ARCDEPTH-2
    std::string snapshot() const;
    bool decode(std::string_view data, std::string* err=nullptr);
    bool import_strategy(std::string_view data, int strategy, std::string* err=nullptr,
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
    std::optional<Proposal> propose(std::string_view mode, std::string_view tags,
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
} // namespace lumen::arcdepth
#endif
