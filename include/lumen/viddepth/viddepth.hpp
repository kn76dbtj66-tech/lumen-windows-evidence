#ifndef LUMEN_VIDDEPTH_HPP
#define LUMEN_VIDDEPTH_HPP
// S20.01 depth: video/media engine (mock -> real pipeline). Profile
// declares purpose/source/pipeline + pipeline policy; the probe builds
// a real videng node graph (pattern/color/clip-stub/capture-stub
// sources -> scale/blur/color/chroma/luma/mix/transform -> layer stack
// -> virtual outputs), renders probe frames on the deterministic CPU
// raster (64x36) and measures coverage/checksum/pacing drops, never
// invented. HONEST LIMITS: no decoder, no capture device, no GPU, no
// Spout/NDI, no display/DMX/network output; clip/capture are labelled
// stubs. Registry/model only, separate from ShowEngine: stage is a
// validated intent, never applied; TX OFF.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::viddepth {
struct Profile {
    std::string id, name, purpose{"concert"}, source{"pattern"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // source: pattern|color|clip-stub|capture-stub|mixed
    // pipeline: layers|keying|transform|mixed
    std::string pipeline{"layers"};
    std::string description;  // source architecture description
    int layers=4;  // 1..16 layer stack depth
    int quality_pct=80;  // 30..95 declared quality target
    int key_softness_pct=18;  // 5..60 chroma/luma softness
    int buffer_frames=4;  // 1..32 frame buffer
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int outputs=2;  // 0..8 virtual output surfaces
    int probe_frames=6;  // 1..32 rendered probe frames
    int frame_budget_ms=16;  // 10..2000 declared frame budget
    int node_budget=24;  // 0..64 node budget
    int blend_pct=55;  // 0..100 top-layer blend/opacity
    int retries=1;  // 0..3 pacing retries
    int cache_frames=32;  // 0..128 raster cache frames
    int confidence_pct=80;  // 0..100 declared confidence
    int drop_cap_pct=10;  // 0..100 dropped-frame cap %
    int cache_ttl_s=3600;  // 0..86400 cache TTL
    int scale_pct=100;  // 0..100 output scale %
    int min_headroom_pct=10;  // 0..100 min pacing headroom
    int drop_cap=4;  // 0..16 tolerated dropped frames in probe
    int vsync=1;  // 0/1 vsync pacing model
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_stub=1;  // 0/1 clip/capture stubs allowed (labelled)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int nodes=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real videng graph render/pacing probe metrics.
struct VideoMetrics {
    int coverage_pct=0, nodes=0;
    int eff_quality_pct=0, eff_outputs=0;
    int eff_key_softness_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int stub_nodes=0, dropped=0, layers_rendered=0;
    int late_frames=0, frames_run=0;
    bool within_budget=false, blacked_out=false;
    std::string violations;  // stable codes, comma-joined
    std::string blend_mode, source_kind, checksum;
};
VideoMetrics video_metrics(const Profile& x);
// Deterministic description -> pipeline profile. Confidence from
// matched signals; physical-output requests never become a pipeline.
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
    //     prefix-name|layers|quality|key-softness|buffer|confidence-floor|
    //     outputs|probe-frames|frame-budget|node-budget|blend|
    //     retries|cache|confidence|drop-cap-pct|cache-ttl|
    //     scale|min-headroom|drop-cap (delta clamped)|
    //     purpose|source|pipeline (arg)|vsync|confirm-required|
    //     allow-stub (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-VIDDEPTH-2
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
} // namespace lumen::viddepth
#endif
