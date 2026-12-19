#ifndef LUMEN_SHAREDEPTH_HPP
#define LUMEN_SHAREDEPTH_HPP
// S20.03 depth: video sharing in/out (open-protocol-style model).
// Profile declares venue context, transport policy
// (loopback|shared-memory|srt-model|rtsp-model|webrtc-model) and
// direction scope (bidirectional|in|out|monitor); the probe runs the
// REAL lumen::vidshare model: format negotiation against receiver
// caps, MTU packetize, deterministic channel sim (loss/reorder/
// latency), CRC reassembly with NACK retransmit where the policy
// models it, and a jitter buffer. Metrics come from that probe
// (bounded 320px-wide synthetic frames; negotiation at full format).
// HONEST LIMITS: in-memory model only -- no socket, no shared-memory
// transport, no SRT/RTSP/WebRTC stack, no proprietary SDK; policy
// names are declared channel models, not wire implementations.
// Registry/model only: stage is a validated intent, never applied
// to ShowEngine; TX OFF, output interlock refuses ON.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::sharedepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"loopback"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (transport model): loopback|shared-memory|srt-model|rtsp-model|webrtc-model
    // scope: bidirectional|in|out|monitor
    std::string scope{"bidirectional"};
    std::string description;  // sharing description (IT/EN)
    int endpoints=4;  // 1..8 announced endpoints in probe
    int quality_target_pct=80;  // 30..95 delivered-packet target %
    int loss_tolerance_pct=5;  // 1..20 modelled loss permille scale
    int jitter_frames=4;  // 1..32 jitter buffer capacity frames
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int receivers=4;  // 0..8 declared receivers
    int sim_frames=6;  // 1..32 probe frames per stream
    int sim_budget_ms=16;  // 10..2000 declared probe share budget
    int drop_budget=4;  // 0..64 sync-error budget
    int width_px=1920;  // offered width, standard set 640..3840
    int reorder_steps=1;  // 0..3 reorder window steps (x4 packets)
    int packet_cache=32;  // 0..128 declared packet-cache cap
    int confidence_pct=80;  // 0..100 declared confidence
    int loss_cap_pct=10;  // 0..100 error cap %
    int ttl_seconds=30;  // 0..120 discovery lease seconds
    int bitrate_pct=80;  // 5..100 receiver bandwidth budget % (80=exact)
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int error_cap=512;  // 0..4096 tolerated dropped+corrupt+late packets
    int strict_quality=1;  // 0/1 strict quality gate to stage
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_reorder=1;  // 0/1 channel reorder allowed in probe
    int height_px=1080;  // 240..2160 offered height (even)
    int fps=50;  // 1..120 offered fps (receiver caps clamp at 60)
    int mtu_bytes=1400;  // 256..9000 packet MTU payload
    int alpha_required=0;  // 0/1 negotiation must carry alpha
    int pixel_format=1;  // vidshare PixelFormat index 0..4
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int frames_ok=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::vidshare probe metrics (negotiate/packetize/channel/reassemble/jitter).
struct ShareMetrics {
    int coverage_pct=0, frames_ok=0;
    int eff_quality_target_pct=0, eff_receivers=0;
    int eff_loss_tolerance_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int packets_ok=0, error_packets=0, endpoints_used=0;
    int frames_lost=0, est_mbps_x100=0;
    int packets_dropped=0, packets_total=0;
    int negotiations=0, frames_received=0, events=0, negotiations_ok=0;
    int reordered_packets=0, missing_receivers=0, reorder_receivers=0, receivers_seen=0;
    bool within_budget=false, share_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string transport_name, scope_kind, checksum;
};
ShareMetrics share_metrics(const Profile& x);
// Deterministic description -> sharing profile. Confidence from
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
    //     prefix-name|endpoints|quality-target|loss-tolerance|jitter-frames|confidence-floor|
    //     receivers|sim-frames|sim-budget|drop-budget|width-px (step in rate set)|
    //     reorder-steps|packet-cache|confidence|loss-cap-pct|ttl-seconds|
    //     bitrate|min-headroom|error-cap|height|fps|mtu|alpha-required|
    //     pixel-format (delta clamped)|
    //     purpose|policy|scope (arg)|strict-quality|confirm-required|
    //     allow-reorder (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-SHAREDEPTH-2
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
} // namespace lumen::sharedepth
#endif
