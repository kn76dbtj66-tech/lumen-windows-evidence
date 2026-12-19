#ifndef LUMEN_ADAPTDEPTH_HPP
#define LUMEN_ADAPTDEPTH_HPP
// S39.01 depth: adapter registry (discover, name, persist any
// DMX adapter). Profile declares purpose / adapter kind /
// transport and limits (probe devices, match target, ambiguous
// cap, ports, confidence floor, refresh Hz, slots, latency cap,
// unknown share, universes, unmatched cap, break us); the probe
// runs the REAL lumen::hal identifyDevice, lumen::hal2
// builtinProfiles/validateProfile/estimatedFrameMs/
// maxSustainableHz/checkCompatibility and lumen::hal3
// usbAdapterCatalog/matchUsbProfiles/usbMatchIsAmbiguous/
// diffUsbEnumerations on deterministic SYNTHETIC mock devices
// (known catalog truth): matched %, ambiguous, unmatched,
// mean match score, frame ms, compatibility errors.
// HONEST LIMITS: mock enumeration only (no USB/network
// enumeration, no port/socket opened, no driver bound, no
// RDM/Art-Net/sACN transmit), registry separate from
// hal::AdapterRegistry/ShowEngine (profile never applied,
// never enables output, export is intent only). TX OFF,
// TX/RDM/laser BLOCKED.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::adaptdepth {
struct Profile {
    std::string id, name, purpose{"theatre"}, kind{"enttec-pro"}, note;
    // purpose: theatre|concert|club|touring|install|broadcast|studio|custom
    // kind: virtual|enttec-open|enttec-pro|enttec-pro-mk2|udmx|
    //       generic-serial|ftdi|artnet|sacn
    // transport: virtual|ftdi-vcp|cdc-acm|vendor-control|
    //            vendor-bulk|network|unknown
    std::string transport{"ftdi-vcp"};
    std::string description;  // adapter setup description
    int probe_devices=24;  // 6..64 synthetic mock devices in probe
    int match_target_pct=80;  // 10..100 matched-devices target %
    int ambiguous_cap_pct=50;  // 0..100 tolerated ambiguous %
    int ports=1;  // 1..8 physical ports declared
    int confidence_floor_pct=35;  // 0..100 match-score floor
    int refresh_hz=40;  // 1..44 target refresh Hz
    int slots=512;  // 1..512 DMX slots per frame
    int probe_budget_ms=16;  // 10..2000 declared probe budget
    int ops_budget=4096;  // 0..8192 probe ops budget
    int latency_cap_ms_x10=250;  // 10..1000 frame latency cap x10 ms
    int unknown_cap_x10=0;  // 0..30 unknown-device share % injected
    int universes=1;  // 0..64 universes offered (0=none declared)
    int confidence_pct=80;  // 0..100 declared confidence
    int unmatched_cap_pct=20;  // 0..100 unmatched cap %
    int break_us=120;  // 0..300 DMX break us (serial kinds)
    int sample_pct=100;  // 0..100 probe sample %
    int min_headroom_pct=10;  // 0..100 min budget headroom
    int untested_cap=16;  // 0..64 tolerated untested %
    int manual_confirm=1;  // 0/1 manual confirm required
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_export=1;  // 0/1 export intent allowed (0 = forbidden)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, adapt_ok=false, stageable=false;
    int warnings=0, score=0, matched_pct=0;
    int ops_generated=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real hal/hal2/hal3 adapter-registry probe metrics (mock devices).
struct AdaptMetrics {
    int matched_pct=0, ops_generated=0;
    int eff_match_target_pct=0, eff_ports=0;
    int eff_ambiguous_cap_pct=0, eff_headroom_pct=0;
    int eff_matched_pct=0, violation_count=0;
    int matched_clean=0, untested_pct=0, devices_used=0;
    int devices_total=0, granted_pct=0, adapt_checks=0, probe_errors=0;
    int false_matched=0, eval_total=0;
    int mean_score_pct=0, frame_ms_x10=0, mean_confidence_pct=0;
    int catalog_matched=0, catalog_total=0, mean_ambiguous_pct=0;
    int eval_checks=0, sampled_devices=0, devices_checked=0, ambiguous_count=0;
    int frame_breach_us=0, unmatched_count=0, kinds_seen=0;
    int builtin_count=0, usb_catalog_count=0, compat_errors=0;
    int compat_warnings=0, identify_confidence_pct=0, sustainable_hz_x10=0;
    int hotplug_added=0, hotplug_removed=0, hotplug_changed=0;
    bool within_budget=false, adapt_ok=false;
    std::string violations;  // stable codes, comma-joined
    std::string kind_name, transport_kind, checksum;
};
AdaptMetrics adapt_metrics(const Profile& x);
// Deterministic description -> adapter profile. Confidence from
// matched signals; output requests never enable output and only
// ever tighten (export off, manual confirm required).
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
    //     prefix-name|probe-devices|match-target|ambiguous-cap|ports|
    //     confidence-floor|refresh|slots|probe-budget|ops-budget|
    //     latency-cap|unknown-cap|universes|confidence|unmatched-cap|
    //     break-us|sample|min-headroom|untested-cap (delta clamped)|
    //     purpose|kind|transport (arg)|manual-confirm|confirm-required|
    //     allow-export (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-ADAPTDEPTH-2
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
} // namespace lumen::adaptdepth
#endif
