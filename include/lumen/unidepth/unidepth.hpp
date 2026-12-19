#ifndef LUMEN_UNIDEPTH_HPP
#define LUMEN_UNIDEPTH_HPP
// M3.01 depth: universe/channel value engine (512ch) model.
// Profile declares mode/strategy/scope and limits (probe frames,
// parity target, changed tolerance, universes, confidence floor,
// frame interval, LTP share, probe/channels budget, dirty
// threshold, HTP share, grand master %, mismatch cap, redundant
// share, sample, headroom, skipped cap, dirty guard, confirm,
// blackout allow); the probe runs the real core3 FastMergeEngine
// against the real core DmxEngine on a SYNTHETIC deterministic
// write stream (HTP/LTP layers, priorities, 16-bit attributes,
// release, grand master, virtual blackout, dirty/incremental vs
// full merge): bit-exact parity %, mismatches, channels merged/
// changed, redundant writes, skipped universes. Measured, never
// invented.
// HONEST LIMITS: virtual frames only in memory (no adapter, no
// Art-Net/sACN/DMX transmit, no RDM/laser), registry separate
// from ShowEngine (profile never applied to the live engine).
// Frame interval is declared intent; the probe merges frames
// back-to-back. Stage is a validated intent only; TX OFF,
// RDM/laser BLOCKED.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::unidepth {
struct Profile {
    std::string id, name, mode{"merge"}, strategy{"mixed"}, note;
    // mode: merge|htp|ltp|priority|master|blackout|dirty|custom
    // strategy: htp|ltp|mixed|manual
    // scope: full|universes|layers|channels
    std::string scope{"full"};
    std::string description;
    int probe_frames=96;  // 16..512 synthetic frames
    int parity_target_pct=95;  // 10..100 parity target %
    int changed_tolerance_pct=60;  // 0..100 tolerated changed %
    int universes_count=8;  // 1..32 universes (512ch each)
    int confidence_floor_pct=35;
    int frame_interval_ms=25;  // 0..2000 declared frame interval ms
    int ltp_share_x10=10;  // 0..40 LTP share x10 %
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int channels_budget=8192;  // 0..8192 merged-channels/frame budget
    int dirty_threshold=128;  // 0..512 full-merge dirty threshold
    int htp_share_x10=10;  // 0..40 viewer share %
    int master_pct=100;  // 0..100 grand master % (0=dark)
    int confidence_pct=80;
    int mismatch_cap_pct=20;  // 0..100 denied cap %
    int redundant_share_x10=5;  // 0..100 redundant-write share x10 %
    int sample_pct=100;
    int min_headroom_pct=10;
    int skipped_cap=64;  // 0..64 skipped-universe % cap
    int dirty_guard=1;  // 0/1 presence expiry guard
    int confirm_required=1;
    int allow_blackout=1;  // 0/1 steal allowed
    int output_enabled=0;  // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, uni_ok=false, stageable=false;
    int warnings=0, score=0, parity_pct=0;
    int frames_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
struct UniMetrics {
    int parity_pct=0, frames_generated=0;
    int eff_parity_target_pct=0, eff_universes=0;
    int eff_changed_tolerance_pct=0, eff_headroom_pct=0;
    int eff_parity_pct=0, violation_count=0;
    int parity_count=0, skipped_pct=0, channels_used=0;
    int channels_total=0, parity_pct2=0, engine_checks=0, probe_errors=0;
    int output_granted=0, eval_total=0;
    int eval_checks=0, sampled_frames=0, frames_checked=0, full_merges=0;
    int changed_channels=0, mismatch_count=0, frames_checked2=0, universes_seen=0;
    int ltp_writes=0, redundant_writes=0, skipped_universes=0, frames_seen=0;
    int blackout_frames=0, incremental_merges=0;
    bool within_budget=false, uni_ok2=false;
    std::string violations;
    std::string strategy_name, scope_kind, checksum;
};
UniMetrics uni_metrics(const Profile& x);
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
    // prefix-name|probe-frames|parity-target|changed-tolerance|universes|
    // confidence-floor|frame-interval|ltp-share|probe-budget|channels-budget|
    // dirty-threshold|htp-share|master-pct|confidence|mismatch-cap-pct|redundant-share|
    // sample|min-headroom|skipped-cap (delta clamped)|
    // mode|strategy|scope (arg)|dirty-guard|confirm-required|
    // allow-blackout (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;
    std::string encode() const;  // LUMEN-UNIDEPTH-2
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
    bool stage_intent(std::string_view id, std::string* err=nullptr);
    std::string staged_intent() const { return staged_; }
    bool request_output(bool on, std::string* err=nullptr) const;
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
} // namespace lumen::unidepth
#endif
