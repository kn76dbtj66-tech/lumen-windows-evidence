#ifndef LUMEN_SURFDEPTH_HPP
#define LUMEN_SURFDEPTH_HPP
// S13.02 depth: control-surface mapping (faders/buttons/encoders).
// Profile declares purpose/mapping policy/scope; the probe builds
// labelled synthetic surface layouts and runs the real
// lumen::surfmap (valid/control_count/negotiate/encode-decode
// round-trip/registry search) + lumen::midisurf (MIDI byte parser,
// absolute/relative/pickup/learn bindings, banks/pages, feedback
// model), measured, never invented.
// HONEST LIMITS: no USB/HID/MIDI device, no motor/LED/scribble
// hardware send, layouts are original synthetic descriptors (not
// vendor data), bindings not applied to ShowEngine/executors, no
// DMX/network output. Registry only: stage is a validated intent,
// never applied; TX OFF.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::surfdepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"absolute"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (mapping): absolute|relative|pickup|learn
    // scope: full|faders|encoders|buttons
    std::string scope{"full"};
    std::string description;  // control-surface session description
    int surfaces=4;  // 1..16 requested surfaces (probe builds max 8)
    int mapped_target_pct=80;  // 30..95 in-scope mapped target %
    int unmapped_tolerance_pct=70;  // 5..80 tolerated out-of-scope unmapped %
    int pages=2;  // 1..8 pages/surface (probe caps 4, 6 controls/page)
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int banks=2;  // 0..8 declared banks replayed in probe (caps 4)
    int probe_steps=8;  // 1..32 event steps per surface in probe
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int binding_budget=128;  // 0..256 unique binding budget
    int deadband_x1000=50;  // 0..200 deadband x1000 value units
    int learn_steps=1;  // 0..3 MIDI-learn bindings per surface
    int control_window=512;  // 0..512 max controls/surface window
    int confidence_pct=80;  // 0..100 declared confidence
    int conflict_cap_pct=10;  // 0..100 binding-conflict cap %
    int feedback_ms=2000;  // 250..10000 declared feedback interval ms
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int uncovered_cap=16;  // 0..64 tolerated uncovered %
    int pickup=1;  // 0/1 soft-takeover pickup on absolute faders
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_feedback=1;  // 0/1 feedback model allowed in probe
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, mapped_pct=0;
    int bindings_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::surfmap + lumen::midisurf probe metrics.
struct SurfMetrics {
    int mapped_pct=0, bindings_generated=0;
    int eff_mapped_target_pct=0, eff_banks=0;
    int eff_unmapped_tolerance_pct=0, eff_headroom_pct=0;
    int eff_mapped_pct=0, violation_count=0;
    int mapped_controls=0, uncovered_pct=0, surfaces_used=0;
    int controls_total=0, feedback_pct=0, pickup_waits=0, conflicts=0;
    int learned_bindings=0, samples_total=0;
    int feedback_messages=0, matched_events=0, controls_max=0, changed=0;
    int roundtrip_error_x1000=0, unmapped_controls=0, feedback_surfaces=0, banks_seen=0;
    bool within_budget=false, surf_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string policy_name, scope_kind, checksum;
};
SurfMetrics surf_metrics(const Profile& x);
// Deterministic description -> control-surface profile. Confidence from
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
    //     prefix-name|surfaces|mapped-target|unmapped-tolerance|pages|confidence-floor|
    //     banks|probe-steps|probe-budget|binding-budget|deadband|
    //     learn-steps|control-window|confidence|conflict-cap-pct|feedback-ms|
    //     sample|min-headroom|uncovered-cap (delta clamped)|
    //     purpose|policy|scope (arg)|pickup|confirm-required|
    //     allow-feedback (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-SURFDEPTH-2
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
} // namespace lumen::surfdepth
#endif
