#ifndef LUMEN_GRIDDEPTH_HPP
#define LUMEN_GRIDDEPTH_HPP
// S07.01 depth: patch grid/spreadsheet editor wired to core.
// Profile declares venue purpose, fill policy
// (sequential|aligned|bestfit|balanced|strict) and grid scope
// (universe|group|rig|sheet); the probe runs the REAL
// lumen::patch2 PatchSpreadsheet over a synthetic PatchManager
// (labelled synthetic fixtures): patch placement, occupancy,
// conflicts, validateCell refusal, fillAddresses/fillNames,
// CSV export/import round-trip, attributeAddress. Audit28 vs
// patchdata S07.91 (data registry) and swapdepth S07.04 (swap):
// this slice is the grid editor profile + spreadsheet probe.
// HONEST LIMITS: probe patch is synthetic and in-memory only;
// no show patch is read or applied, no DMX/network output.
// Registry/model only: stage is a validated intent, never applied
// to ShowEngine or to the live patch; TX OFF, output ON refused.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::griddepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"sequential"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (fill): sequential|aligned|bestfit|balanced|strict
    // scope (grid area): universe|group|rig|sheet
    std::string scope{"universe"};
    std::string description;  // grid description (IT/EN)
    int universe_count=2;  // 1..8 declared universes in the grid
    int fill_target_pct=85;  // 5..95 placed-coverage target %
    int gap_slots=10;  // 0..20 free slots gap between fixtures
    int spare_rows=4;  // 1..32 spare rows kept in the sheet
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int column_count=4;  // 0..8 declared grid columns (sheet has 5)
    int probe_fixtures=6;  // 1..32 synthetic probe fixtures
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int error_budget=4;  // 0..64 failed-row budget
    int span_slots=1280;  // declared address span slots, standard set 640..3840
    int fill_passes=1;  // 0..3 fill/repair passes
    int row_cache=32;  // 0..128 declared row-cache cap
    int confidence_pct=80;  // 0..100 declared confidence
    int free_cap_pct=90;  // 0..100 unplaced-slots cap %
    int lock_timeout_s=30;  // 0..120 grid lock timeout seconds
    int fill_pct=100;  // 5..150 declared fill effort %
    int min_headroom_pct=10;  // 0..100 min CPU budget headroom
    int slot_cap=4096;  // 0..8192 tolerated unplaced slots
    int strict_quality=1;  // 0/1 strict quality gate to stage
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_wrap=0;  // 0/1 wrap to next universe allowed
    int reserve_slots=720;  // 240..2160 declared reserve slots (even)
    int autosave_s=30;  // 1..120 autosave interval seconds
    int fixture_cap=220;  // 0..400 declared fixture registry cap
    int wrap_required=0;  // 0/1 universe wrap required
    int fill_tier=0;  // fill tier 0..3 (balanced/aligned/bestfit/strict)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int fixtures_ok=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::patch2 spreadsheet probe metrics.
struct GridMetrics {
    int coverage_pct=0, fixtures_ok=0;
    int eff_fill_target_pct=0, eff_column_count=0;
    int eff_gap_slots=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int slots_placed=0, slots_unplaced=0, universes_used=0;
    int fixtures_failed=0, mean_footprint_x100=0;
    int slots_conflict=0, slots_total=0;
    int probes=0, fixtures_probed=0, gap_events=0, probes_ok=0;
    int repair_passes=0, missing_columns=0, column_hits=0, columns_seen=0;
    bool within_budget=false, grid_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string policy_name, scope_kind, checksum;
};
GridMetrics grid_metrics(const Profile& x);
// Deterministic description -> generative profile. Confidence from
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
    //     prefix-name|universe_count|fill-target|reactivity|spare-rows|confidence-floor|
    //     column-count|probe-fixtures|probe-budget|error-budget|span-slots (step in rate set)|
    //     fill-passes|row-cache|confidence|free-cap-pct|lock-timeout|
    //     fill-pct|min-headroom|slot-cap|reserve-slots|autosave|fixture-cap|wrap-required|
    //     fill-tier (delta clamped)|
    //     purpose|policy|scope (arg)|strict-quality|confirm-required|
    //     allow-wrap (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-GRIDDEPTH-2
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
} // namespace lumen::griddepth
#endif
