#ifndef LUMEN_LTCDEPTH_HPP
#define LUMEN_LTCDEPTH_HPP
// S23.01 depth: LTC (SMPTE 12M linear timecode) decode. Profile
// declares context/frame-rate policy/scope; the probe builds
// deterministic synthetic mono PCM (labelled, in-memory only, no
// audio device opened, nothing played/transmitted) with the real
// lumen::timecode encoder and runs the real Decoder on it:
// normal/polarity-inverted/DC-offset/int16/reverse/chunked/noise/
// color+user-bits variants, exact TC/user-bits/direction matches,
// measured fps, sync errors/glitches, lock and freewheel after
// injected silence are measured, never invented.
// HONEST LIMITS: no real LTC source/audio input is touched in the
// probe (caller-fed PCM only, as in lumen::timecode); generator PCM
// is a test signal, never an output. Registry/model only: stage is
// a validated intent, never applied to ShowEngine; TX OFF.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::ltcdepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"fps25"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (frame rate): fps24|fps25|fps2997df|fps30
    // scope: full|chunked|reverse|mixed
    std::string scope{"full"};
    std::string description;  // decode-session description
    int streams=4;  // 1..8 probe decoder streams
    int lock_target_pct=80;  // 30..95 exact-frame target %
    int jitter_tolerance_pct=5;  // 1..20 tolerated measured-fps deviation %
    int event_history=4;  // 1..32 event history depth
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int variants=4;  // 0..8 signal variants cycled over streams
    int probe_frames=6;  // 1..32 probe frames per stream
    int decode_budget_ms=16;  // 10..2000 declared probe decode budget
    int sync_budget=4;  // 0..64 sync-error budget
    int sample_rate=48000;  // PCM rate, one of 8k..192k standard set
    int freewheel_steps=1;  // 0..3 injected-silence steps (4 frames each)
    int history_cache=32;  // 0..128 declared stream-history cap
    int confidence_pct=80;  // 0..100 declared confidence
    int error_cap_pct=10;  // 0..100 error cap %
    int freewheel_frames=30;  // 0..120 decoder freewheel frames
    int amplitude_pct=80;  // 5..100 probe PCM amplitude %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int error_cap=4;  // 0..16 tolerated errors (missing+sync+glitches)
    int strict_lock=1;  // 0/1 strict lock (exact TC required to stage)
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_freewheel=1;  // 0/1 freewheel extrapolation allowed
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int locked_streams=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::timecode LTC decode probe metrics.
struct LtcMetrics {
    int coverage_pct=0, locked_streams=0;
    int eff_lock_target_pct=0, eff_variants=0;
    int eff_jitter_tolerance_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int exact_frames=0, dropped=0, streams_used=0;
    int missing_frames=0, measured_fps_x100=0;
    int sync_errors=0, frames_total=0;
    int direction_matches=0, decoded_frames=0, events=0, userbit_matches=0;
    int glitches=0, unlocked_streams=0, freewheel_streams=0, variants_seen=0;
    bool within_budget=false, lock_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string rate_name, scope_kind, checksum;
};
LtcMetrics ltc_metrics(const Profile& x);
// Deterministic description -> decode profile. Confidence from
// matched signals; generate/output requests are never inferred.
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
    //     prefix-name|streams|lock-target|jitter-tolerance|event-history|confidence-floor|
    //     variants|probe-frames|decode-budget|sync-budget|sample-rate (step in rate set)|
    //     freewheel-steps|history-cache|confidence|error-cap-pct|freewheel-frames|
    //     amplitude|min-headroom|error-cap (delta clamped)|
    //     purpose|policy|scope (arg)|strict-lock|confirm-required|
    //     allow-freewheel (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-LTCDEPTH-2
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
} // namespace lumen::ltcdepth
#endif
