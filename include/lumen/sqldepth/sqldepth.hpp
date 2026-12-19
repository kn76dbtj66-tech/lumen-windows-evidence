#ifndef LUMEN_SQLDEPTH_HPP
#define LUMEN_SQLDEPTH_HPP
// S03.01 depth: SQLite project DB backend (dynamic load, WAL).
// Profile declares venue purpose, backend policy
// (sqlite|wal|appendlog|auto|strict) and DB scope
// (project|asset|recent|backup); the probe runs the REAL
// lumen::persist primitives: dynamic SQLite availability/version,
// schema v2 constants, SHA-256/CRC-32 over a bounded synthetic
// project payload (labelled synthetic, no show file opened),
// index/table accounting vs the real v2 schema (projects/assets/
// recent/backups + 3 lookup indexes).
// HONEST LIMITS: probe opens NO database file and writes nothing;
// full WAL/integrity/transaction evidence lives in tests/persist.
// Registry/model only: stage is a validated intent, never applied
// to ShowEngine or to a real project DB; TX OFF, output ON refused.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::sqldepth {
struct Profile {
    std::string id, name, purpose{"concert"}, policy{"sqlite"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // policy (persist backend): sqlite|wal|appendlog|auto|strict
    // scope (DB area): project|asset|recent|backup
    std::string scope{"project"};
    std::string description;  // DB description (IT/EN)
    int table_groups=2;  // 1..8 declared table groups (schema has 4)
    int integrity_target_pct=85;  // 5..95 verified-coverage target %
    int checkpoint_pct=10;  // 0..20 WAL checkpoint aggressiveness
    int backup_keep=4;  // 1..32 backups kept in rotation
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int index_count=4;  // 0..8 declared indexes (schema v2 has 3)
    int probe_rows=6;  // 1..32 synthetic probe rows
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int error_budget=4;  // 0..64 failed-row budget
    int payload_kb=1280;  // declared payload KB, standard set 640..3840
    int vacuum_steps=1;  // 0..3 vacuum/compact steps
    int page_cache=32;  // 0..128 declared page-cache cap
    int confidence_pct=80;  // 0..100 declared confidence
    int wal_cap_pct=90;  // 0..100 unverified-bytes cap %
    int lock_timeout_s=30;  // 0..120 DB lock timeout seconds
    int sync_pct=100;  // 5..150 declared sync/verify effort %
    int min_headroom_pct=10;  // 0..100 min CPU budget headroom
    int byte_cap=200000;  // 0..400000 tolerated unverified bytes
    int strict_quality=1;  // 0/1 strict quality gate to stage
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_fallback=0;  // 0/1 append-log fallback allowed
    int journal_kb=720;  // 240..2160 declared journal KB (even)
    int autosave_s=30;  // 1..120 autosave interval seconds
    int asset_cap=220;  // 0..400 declared asset registry cap
    int wal_required=0;  // 0/1 WAL journal required
    int backend_tier=0;  // backend tier 0..3 (auto/sqlite/log/strict)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, coverage_pct=0;
    int rows_ok=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real lumen::persist probe metrics (sha256/crc/sqlite/schema).
struct DbMetrics {
    int coverage_pct=0, rows_ok=0;
    int eff_integrity_target_pct=0, eff_index_count=0;
    int eff_checkpoint_pct=0, eff_headroom_pct=0;
    int eff_coverage_pct=0, violation_count=0;
    int bytes_verified=0, bytes_unverified=0, tables_used=0;
    int rows_failed=0, mean_row_bytes_x100=0;
    int bytes_unverified2=0, bytes_total=0;
    int probes=0, rows_probed=0, checkpoint_events=0, probes_ok=0;
    int vacuum_passes=0, missing_indexes=0, index_hits=0, indexes_seen=0;
    bool within_budget=false, db_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string backend_name, scope_kind, checksum;
};
DbMetrics db_metrics(const Profile& x);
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
    //     prefix-name|table_groups|integrity-target|reactivity|backup-keep|confidence-floor|
    //     index-count|probe-rows|probe-budget|error-budget|payload-kb (step in rate set)|
    //     vacuum-steps|page-cache|confidence|wal-cap-pct|lock-timeout|
    //     sync-pct|min-headroom|byte-cap|journal|autosave|asset-cap|wal-required|
    //     backend-tier (delta clamped)|
    //     purpose|policy|scope (arg)|strict-quality|confirm-required|
    //     allow-fallback (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-SQLDEPTH-2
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
} // namespace lumen::sqldepth
#endif
