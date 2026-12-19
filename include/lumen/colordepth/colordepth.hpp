#ifndef LUMEN_COLORDEPTH_HPP
#define LUMEN_COLORDEPTH_HPP
// S09.02 depth (CP429): color mixing models depth (CMY/RGBWA+UV, CTC).
// Registry/model only, separate from ShowEngine (Luna): stage is a
// validated intent, never applied here; no DMX/network output (TX OFF).
// Conversions are analytic approximations (declared), not colorimetry.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::colordepth {
struct Mix {
    std::string id, name, model{"RGBWAUV"}, note;
    int r=0,g=0,b=0,w=0,a=0,uv=0,c=0,m=0,y=0;  // drives 0..255
    int kelvin=0;          // CTC target (1800..12000), 0 = unset
    int intensity=100;     // percent 0..100
    int fade_ms=1000;
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Mix&) const = default;
};
struct Stats {
    int out_r=0,out_g=0,out_b=0;      // preview RGB 0..255 (approx)
    int channels=0, drive_sum=0;
    double luminance=0, saturation=0, mired=0, power_proxy=0;
    bool black=false, clipped=false, uv_only=false;
    std::string hex;                  // #RRGGBB preview
};
Stats stats(const Mix& x);
bool validate(const Mix& x, std::string* err=nullptr);
bool convert_model(Mix& x, std::string_view target, std::string* err=nullptr);
int kelvin_to_mired(int kelvin);
int mired_to_kelvin(double mired);
struct BatchResult { int changed=0, skipped_locked=0, missing=0; };
struct Proposal { Mix mix; double score=0; std::string purpose, rationale; };
class Registry {
public:
    Registry();
    const std::vector<Mix>& mixes() const { return mixes_; }
    const std::vector<Mix>& templates() const { return templates_; }
    const Mix* find(std::string_view id) const;
    bool upsert(Mix x, std::string* err=nullptr);
    bool remove(std::string_view id, std::string* err=nullptr);
    bool duplicate(std::string_view id, std::string new_id, std::string* err=nullptr);
    bool rename(std::string_view id, std::string name, std::string* err=nullptr);
    bool move(std::string_view id, int delta, std::string* err=nullptr);
    bool set_locked(std::string_view id, bool v, std::string* err=nullptr);
    bool set_favorite(std::string_view id, bool v, std::string* err=nullptr);
    bool set_note(std::string_view id, std::string note, std::string* err=nullptr);
    // op: delete|favorite|unfavorite|lock|unlock|add-tag|remove-tag|
    //     prefix-name|intensity|kelvin|fade (num delta) | convert (arg=model)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Mix> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-COLOR-2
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
    std::vector<Mix> mixes_, templates_;
    std::vector<std::pair<std::string,std::string>> saved_;
    std::vector<std::string> teach_excluded_, audit_;
    std::string staged_;
    Mix* find_mut(std::string_view id);
    void log(std::string s) { audit_.push_back(std::move(s)); }
};
} // namespace lumen::colordepth
#endif
