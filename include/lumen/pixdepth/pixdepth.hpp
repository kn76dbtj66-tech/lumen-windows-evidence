#ifndef LUMEN_PIXDEPTH_HPP
#define LUMEN_PIXDEPTH_HPP
// S19.02 depth: pixel-mapping editor (fixtures as pixels).
// Profile declares purpose/sampling policy/scope; the probe builds a
// labelled synthetic grid and runs the real lumen::led2
// PixelMapEditor (assign/swap/undo-redo/resize/auto-assign, content
// generators, sample + sampleSource nearest/bilinear into virtual
// universe buffers, JSON round-trip) + pixel_patch planner/validator,
// measured, never invented.
// HONEST LIMITS: no LED fixture/processor/video input, source raster
// is synthetic, virtual universe buffers are in-memory only and never
// transmitted, mapping not applied to ShowEngine/executors, no
// DMX/Art-Net/sACN output. Registry only: stage is a validated
// intent, never applied; TX OFF.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::pixdepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"nearest"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (sampling): nearest|bilinear|serpentine|source
    // scope: full|grid|content|patch
    std::string scope{"full"};
    std::string description;  // pixel-mapping session description
    int fixtures=60;  // 4..240 fixtures-as-pixels (probe grid bounded)
    int assigned_target_pct=85;  // 30..100 assigned-fixture target %
    int empty_tolerance_pct=40;  // 0..80 tolerated empty-cell %
    int genCount=3;  // 1..7 content generators cycled in probe
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int universes=2;  // 0..16 declared virtual-universe cap
    int probe_steps=8;  // 1..32 sampled frames per generator
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int channel_budget=1024;  // 0..8192 assigned-channel budget
    int gamma_x1000=1000;  // 200..3000 gamma x1000
    int swap_steps=1;  // 0..8 editor swap+undo/redo steps in probe
    int cell_window=512;  // 0..4096 max grid cells window
    int confidence_pct=80;  // 0..100 declared confidence
    int overlap_cap_pct=10;  // 0..100 patch-overlap cap %
    int frame_ms=40;  // 10..1000 declared frame interval ms
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int uncovered_cap=16;  // 0..64 tolerated uncovered %
    int serpentine=1;  // 0/1 serpentine wiring order
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_source=1;  // 0/1 synthetic source-raster sampling allowed
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, assigned_pct=0;
    int channels_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::led2 pixel_map + pixel_patch probe metrics.
struct PixMetrics {
    int assigned_pct=0, channels_generated=0;
    int eff_assigned_target_pct=0, eff_universes=0;
    int eff_empty_tolerance_pct=0, eff_headroom_pct=0;
    int eff_assigned_pct=0, violation_count=0;
    int assigned_cells=0, uncovered_pct=0, fixtures_used=0;
    int cells_total=0, source_pct=0, serpentine_rows=0, overlaps=0;
    int swaps_done=0, frames_total=0;
    int source_frames=0, sampled_fixtures=0, cells_max=0, changed=0;
    int roundtrip_error_x1000=0, empty_cells=0, source_maps=0, universes_seen=0;
    bool within_budget=false, pix_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string policy_name, scope_kind, checksum;
};
PixMetrics pix_metrics(const Profile& x);
// Deterministic description -> pixel-mapping profile. Confidence from
// matched signals; output requests never enable output.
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
    //     prefix-name|fixtures|assigned-target|empty-tolerance|genCount|confidence-floor|
    //     universes|probe-steps|probe-budget|channel-budget|gamma|
    //     swap-steps|cell-window|confidence|overlap-cap-pct|frame-ms|
    //     sample|min-headroom|uncovered-cap (delta clamped)|
    //     purpose|policy|scope (arg)|serpentine|confirm-required|
    //     allow-source (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-PIXDEPTH-2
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
} // namespace lumen::pixdepth
#endif
