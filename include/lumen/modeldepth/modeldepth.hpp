#ifndef LUMEN_MODELDEPTH_HPP
#define LUMEN_MODELDEPTH_HPP
// S17.02 depth: fixture 3D model library (original low-poly).
// Profile declares purpose/LOD policy/scope; the probe runs the
// real lumen::fixmodel catalog (procedural families, high/low LOD,
// vertex-clustering decimation, mesh validation, alias resolution,
// JSON round-trip, model hash), measured, never invented.
// HONEST LIMITS: no GLB/vendor import, no GPU/QtQuick3D rendering
// claim, dimensions/masses nominal originals (not manufacturer
// data), models not bound to patched fixtures/ShowEngine, no
// DMX/network output. Registry only: stage is a validated intent,
// never applied; TX OFF.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::modeldepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"high-lod"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (LOD): high-lod|low-lod|decimated|manual
    // scope: full|geometry|parts|mixed
    std::string scope{"full"};
    std::string description;  // model-library session description
    int families=4;  // 1..16 requested families (catalog has 8)
    int valid_target_pct=80;  // 30..95 valid-model target %
    int face_loss_tolerance_pct=60;  // 5..60 tolerated decimation face loss %
    int history_depth=4;  // 1..32 catalog history depth
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int variants=2;  // 0..8 declared LOD/decimation variants (probe caps 4)
    int probe_steps=8;  // 1..32 probe steps (alias/decimation checks)
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int decimation_budget=128;  // 0..256 decimated-model budget
    int cell_mm=50;  // 0..200 decimation cell mm
    int alias_steps=1;  // 0..3 alias checks per family in probe
    int vertex_window=512;  // 0..512 max vertices/model window
    int confidence_pct=80;  // 0..100 declared confidence
    int invalid_cap_pct=10;  // 0..100 invalid-model cap %
    int reload_ms=2000;  // 250..10000 catalog reload ms
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int uncovered_cap=16;  // 0..64 tolerated uncovered %
    int auto_lod=1;  // 0/1 auto LOD selection
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_decimation=1;  // 0/1 decimation allowed in probe
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, valid_pct=0;
    int models_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::fixmodel catalog probe metrics.
struct ModelMetrics {
    int valid_pct=0, models_generated=0;
    int eff_valid_target_pct=0, eff_variants=0;
    int eff_face_loss_tolerance_pct=0, eff_headroom_pct=0;
    int eff_valid_pct=0, violation_count=0;
    int valid_models=0, uncovered_pct=0, families_used=0;
    int parts_total=0, face_retention_pct=0, lod_retention_pct=0;
    int alias_resolved=0, samples_total=0;
    int decimated_models=0, valid_samples=0, vertices_max=0, changed=0;
    int roundtrip_error_x1000=0, invalid_models=0, decimated_families=0, variants_seen=0;
    bool within_budget=false, model_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string policy_name, scope_kind, checksum;
};
ModelMetrics model_metrics(const Profile& x);
// Deterministic description -> model-library profile. Confidence from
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
    //     prefix-name|families|valid-target|face-loss-tolerance|history-depth|confidence-floor|
    //     variants|probe-steps|probe-budget|decimation-budget|cell|
    //     alias-steps|vertex-window|confidence|invalid-cap-pct|reload|
    //     sample|min-headroom|uncovered-cap (delta clamped)|
    //     purpose|policy|scope (arg)|auto-lod|confirm-required|
    //     allow-decimation (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-MODELDEPTH-2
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
} // namespace lumen::modeldepth
#endif
