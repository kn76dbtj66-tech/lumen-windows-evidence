#ifndef LUMEN_LEDWALLDEPTH_HPP
#define LUMEN_LEDWALLDEPTH_HPP
// S19.01 depth (CP424): LED wall model & processor mapping registry.
// Pure plan/preview data: no sender/processor is contacted, no
// HDMI/DMX/network output exists (TX OFF, output interlock).
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::ledwalldepth {

struct Wall {
    std::string id, name, processor{"proc-1"}, note;
    int cols{8}, rows{4}, panel_w{192}, panel_h{192};
    int pitch_x100{260};          // 2.60 mm
    int ports{4}, port_cap_px{2600000};
    int brightness{80}, refresh{60}, bit_depth{10};
    bool serpentine{true}, locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Wall&) const = default;
};
struct Stats {
    long long panels=0, pixels=0, width_px=0, height_px=0;
    double width_m=0, height_m=0, aspect=0, bandwidth_gbps=0, est_kw=0;
    int ports_needed=0, panels_per_port=0; bool over_cap=false;
};
Stats stats(const Wall& w);
// Serpentine/raster panel order -> port index per panel (contiguous
// balanced chains), plus per-port pixel load.
std::vector<int> panel_order(const Wall& w);       // panel indices in chain order
std::vector<int> port_of_panel(const Wall& w);     // size cols*rows
std::vector<long long> port_loads(const Wall& w);  // size ports
bool validate(const Wall& w, std::string* err=nullptr);

struct BatchResult { int changed=0, skipped_locked=0, missing=0; };
struct Proposal { Wall wall; double score=0; std::string purpose, rationale; };

class Registry {
public:
    Registry();
    const std::vector<Wall>& walls() const { return walls_; }
    const std::vector<Wall>& templates() const { return templates_; }
    const Wall* find(std::string_view id) const;
    bool upsert(Wall w, std::string* err=nullptr);
    bool remove(std::string_view id, std::string* err=nullptr);
    bool duplicate(std::string_view id, std::string new_id, std::string* err=nullptr);
    bool rename(std::string_view id, std::string name, std::string* err=nullptr);
    bool move(std::string_view id, int delta, std::string* err=nullptr);
    bool set_locked(std::string_view id, bool v, std::string* err=nullptr);
    bool set_favorite(std::string_view id, bool v, std::string* err=nullptr);
    bool set_note(std::string_view id, std::string note, std::string* err=nullptr);
    // op: delete|favorite|unfavorite|lock|unlock|add-tag|remove-tag|
    //     prefix-name|brightness|cols|rows (num = delta for last three)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Wall> search(std::string_view text, int sort_idx, bool desc,
                             std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-LEDWALL-2 (+snapshot hdr variant)
    std::string snapshot() const;
    bool decode(std::string_view data, std::string* err=nullptr);  // /2, /1, snapshot
    // policy 0 reject 1 skip 2 replace-unlocked 3 rename-incoming
    bool import_policy(std::string_view data, int policy, std::string* err=nullptr,
                       BatchResult* counts=nullptr);
    bool add_template_from(std::string_view wall_id, std::string tid,
                           std::string name, std::string* err=nullptr);
    bool rename_template(std::string_view tid, std::string name, std::string* err=nullptr);
    bool remove_template(std::string_view tid, std::string* err=nullptr);
    bool instantiate_template(std::string_view tid, std::string id,
                              std::string name, std::string* err=nullptr);
    bool save_search(std::string name, std::string query, std::string* err=nullptr);
    std::optional<std::string> saved_search(std::string_view name) const;
    bool delete_saved_search(std::string_view name);
    std::vector<std::string> saved_search_names() const;
    // AI hooks 6/6
    std::string ai_read() const;
    std::optional<Proposal> propose(std::string_view purpose, std::string_view tags,
                                    bool fav_only, int energy, std::string* err=nullptr) const;
    std::string preview(const Proposal& p) const;
    bool apply_proposal(const Proposal& p, std::string* err=nullptr);
    bool teach(std::string_view verdict, const Proposal& p, std::string* err=nullptr);
    std::string explain(const Proposal& p) const;
    // Intent-only live apply: validates+stages, never applies/outputs.
    bool stage_intent(std::string_view id, std::string* err=nullptr);
    std::string staged_intent() const { return staged_; }
    bool request_output(bool on, std::string* err=nullptr) const;  // ON refused
    std::string state_json(std::string_view text, int sort_idx, bool desc,
                           std::string_view tag, bool fav, bool locked) const;
private:
    std::vector<Wall> walls_, templates_;
    std::vector<std::pair<std::string,std::string>> saved_;
    std::vector<std::string> teach_excluded_, audit_;
    std::string staged_;
    Wall* find_mut(std::string_view id);
    void log(std::string s) { audit_.push_back(std::move(s)); }
};
} // namespace lumen::ledwalldepth
#endif
