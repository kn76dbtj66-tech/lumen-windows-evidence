#ifndef LUMEN_ARCHDEPTH_HPP
#define LUMEN_ARCHDEPTH_HPP
// M13.01 depth: Director architecture & safety envelope. A profile
// declares venue/situation/guard-mode plus the real director2
// EnvelopeConfig caps (strobe/flash budget/intensity ceiling/rise
// slew/min transition/confidence floor+cap/red denial/audience+stale
// caps/photosensitive) and director3 Safety19 context; a probe intent
// (intensity/strobe/movement/confidence/red) is run through the real
// SafetyEnvelope + guardIntent19 so granted values and violation
// codes are measured, never invented. Deterministic IT/EN keyword
// parser (no LM, no trained model claim); Emergency is never inferred
// from a description (operator-declared only, editor/registry).
// Registry/model only, separate from ShowEngine/Director live:
// stage is a validated intent, never applied here; no DMX/network
// output (TX OFF), strobe cap hard-limited to 3.0 Hz. Caps are
// conservative placeholders, NOT a medical/safety certification.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::archdepth {
struct Profile {
    std::string id, name, venue{"concert"}, situation{"chorus"}, note;
    // venue: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // situation: director3 Situation19 snake_case id (19 kinds)
    // guard_mode: envelope|safety19|both (which real gates the probe runs)
    std::string guard_mode{"both"};
    std::string description;  // source architecture description
    int zone_count=9;             // 0..9 canonical zones covered
    int max_intensity_pct=95;     // 0..100 envelope ceiling
    int audience_cap_pct=60;      // 0..100 audience/house zone cap
    int rise_pct=100;             // 5..100 -> rise/sec = pct/50 (<=2.0)
    int min_confidence_pct=35;    // 0..100 confidence floor
    int low_conf_cap_pct=30;      // 0..100 cap below floor
    int probe_intensity_pct=90;   // 0..100 requested probe intensity
    int min_transition_ms=50;     // 0..2000 no zero-time snaps
    int flash_budget_per_min=90;  // 0..180 sustained flash budget
    int red_dom_pct=80;           // 0..100 saturated-red dominance
    int strobe_cap_hz_x10=30;     // 0..30 (3.0 Hz hard cap)
    int movement_pct=50;          // 0..100 probe movement speed
    int confidence_pct=80;        // 0..100 probe confidence
    int stale_cap_pct=25;         // 0..100 cap while input stale
    int stale_after_ms=3000;      // 0..10000 stale watchdog
    int grand_master_pct=100;     // 0..100 operator grand master
    int probe_strobe_hz_x10=0;    // 0..50 requested (guard clamps)
    int probe_red_pct=0;          // 0..100 probe red ratio
    int photosensitive=0;         // 0/1 venue-declared: strobe off
    int audience_present=1;       // 0/1 absent tightens audience cap
    int allow_red_strobe=0;       // 0/1 saturated-red strobe allowed
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, granted_intensity_pct=0;
    int granted_strobe_hz_x10=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real director2 SafetyEnvelope + director3 guardIntent19 probe.
struct GuardMetrics {
    int granted_intensity_pct=0, granted_strobe_hz_x10=0;
    int eff_intensity_cap_pct=0, eff_strobe_cap_hz_x10=0;
    int eff_audience_cap_pct=0, eff_house_cap_pct=0;
    int eff_movement_cap_pct=0, violation_count=0;
    bool blacked_out=false;
    std::string violations;  // stable codes, comma-joined
};
GuardMetrics guard_metrics(const Profile& x);
// Deterministic description -> architecture profile. Confidence from
// matched signals; Emergency never inferred. id/name derived.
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
    //     prefix-name|zones|max-intensity|audience|rise|min-confidence|
    //     low-conf|probe-intensity|transition|flash-budget|red-dom|
    //     strobe-cap|movement|confidence|stale-cap|probe-strobe
    //     (delta, clamped+validated)|venue|situation|guard-mode (arg)|
    //     photosensitive|audience-present|allow-red (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-ARCHDEPTH-2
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
    void log(std::string s) { audit_.push_back(std::move(s)); }
};
} // namespace lumen::archdepth
#endif
