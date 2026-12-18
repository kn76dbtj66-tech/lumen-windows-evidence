#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::govdata {

enum class Status { Planned, Partial, Implemented, Verified, Blocked, Missing };
enum class HookKind { Read, Suggest, Preview, Apply, Teach, Explain };
enum class SortBy { Id, Title, Status, Weight, Scope };
enum class DepthFilter { Any, Complete, Incomplete };

std::string_view to_string(Status status) noexcept;
std::optional<Status> status_from_string(std::string_view text) noexcept;
std::string_view to_string(HookKind kind) noexcept;
std::optional<HookKind> hook_from_string(std::string_view text) noexcept;

struct Microfunctionality {
    std::string key;
    bool complete{};
};

struct AiHook {
    HookKind kind{HookKind::Read};
    bool implemented{};
};

struct Feature {
    std::string id;
    std::string title;
    Status status{Status::Planned};
    int weight{1};
    std::string scope;
    std::string evidence;
    std::string platform;
    std::uint32_t perf_budget_us{};
    std::string benchmark;
    std::vector<Microfunctionality> microfunctionalities;
    std::vector<AiHook> ai_hooks;
};

struct Preset {
    std::string id;
    std::string name;
    std::string description;
    Status default_status{Status::Planned};
    int default_weight{1};
    std::string default_scope;
    std::uint32_t perf_budget_us{};
    std::string benchmark;
    std::vector<Microfunctionality> microfunctionalities;
    std::vector<AiHook> ai_hooks;
};

class Registry {
public:
    bool add(Feature feature);
    bool upsert(Feature feature);
    bool erase(std::string_view id);
    const Feature* find(std::string_view id) const noexcept;
    const std::map<std::string, Feature>& entries() const noexcept;

private:
    std::map<std::string, Feature> entries_;
};

struct Profile {
    std::string name;
    Registry registry;
    std::map<std::string, Preset> templates;
};

struct Query {
    std::string text;
    std::optional<Status> status;
    std::string scope;
    int min_weight{1};
    int max_weight{10};
    DepthFilter depth{DepthFilter::Any};
    SortBy sort_by{SortBy::Id};
    bool descending{};
};

std::vector<std::string> standard_microfunctionality_keys();
std::vector<Microfunctionality> standard_microfunctionalities();
std::vector<AiHook> standard_ai_hooks();
std::vector<Preset> standard_templates();

Feature make_feature(std::string id, std::string title);
Profile make_profile(std::string name = "default");
bool add_template(Profile& profile, Preset preset);
void install_standard_templates(Profile& profile);
bool apply_template(const Profile& profile, std::string_view template_id,
                    Feature& feature);

bool depth_complete(const Feature& feature) noexcept;
std::vector<std::string> validate(const Feature& feature);
std::vector<std::string> validate(const Preset& preset);
std::vector<std::string> validate(const Profile& profile);

std::vector<const Feature*> search(const Profile& profile, const Query& query);

std::optional<std::string> encode_profile(const Profile& profile,
                                          std::string* error = nullptr);
std::optional<Profile> decode_profile(std::string_view encoded,
                                      std::string* error = nullptr);

}  // namespace lumen::govdata
