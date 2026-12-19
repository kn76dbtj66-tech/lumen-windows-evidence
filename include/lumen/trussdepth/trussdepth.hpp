#ifndef LUMEN_TRUSSDEPTH_HPP
#define LUMEN_TRUSSDEPTH_HPP
// S16.01 depth: parametric truss builder (box/goalpost/circle).
// Registry/model only, separate from ShowEngine (Luna): stage is a
// validated intent, never applied here; no DMX/network output (TX OFF).
// Geometry/BOM/motor picks reuse stage5::buildTrussLayout.
// *** PLANNING / VISUALIZATION ONLY — NOT STRUCTURAL ENGINEERING. ***
// Masses are nominal user-entered figures; warnings are authoring
// hints, never a rigging approval. "circle" is the stage5 arc with
// sagitta = width/2 (semicircle approximation, declared), not a
// closed ring.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::trussdepth {
struct Profile {
    std::string id, name, kind{"box"}, note;
    // box|goalpost|circle|straight|u|t|arc|ladder
    int width_mm=12000;       // 1000..60000
    int depth_mm=8000;        // 0..40000 (arc/circle: sagitta)
    int trim_mm=7000;         // 1000..20000 centreline height
    int section_mm=300;       // 100..1000
    int mass_per_m_x10=65;    // 10..500 (1.0..50.0 kg/m nominal)
    int payload_kg=400;       // 0..10000 nominal fixtures/cable
    int motors=0;             // 0=auto from span hint, else 1..32
    int max_span_mm=12000;    // 1000..30000 planning hint
    int arc_segments=12;      // 3..36
    int rung_mm=2000;         // 500..5000 ladder rung spacing
    int ceiling_mm=0;        // 0=unknown, else 2000..30000
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    double length_m=0, truss_kg=0, hardware_kg=0, total_kg=0;
    double per_motor_kg=0, footprint_m2=0, max_remainder_m=0;
    int runs=0, pieces=0, corners=0, motors=0, warnings=0;
    int score=0;                    // 0..100 deterministic grade
    bool ceiling_over=false, custom_piece=false, heavy_motor=false;
    std::string grade;              // A..F
    std::string bom;                // "3.00m x8, corner x4, motor x4"
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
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
    //     prefix-name|width|depth|trim|payload|motors (num delta) |
    //     kind (arg=box|goalpost|circle|straight|u|t|arc|ladder)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-TRUSS-2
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
} // namespace lumen::trussdepth
#endif
