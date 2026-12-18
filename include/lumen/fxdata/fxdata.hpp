#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fxdata {

using Values = std::map<std::string, double, std::less<>>;

struct ParameterSpec {
    std::string key;
    double minimum{};
    double maximum{};
    double default_value{};
    bool integer{};
};

struct EffectDefinition {
    std::string id;
    std::string name;
    std::string category;
    std::vector<ParameterSpec> parameters;
};

struct Effect {
    std::string id;
    std::string name;
    Values parameters;
};

struct EffectTemplate {
    std::string id;
    std::string name;
    std::string effect_id;
    Values values;
};

struct Profile {
    std::string name;
    std::vector<Effect> effects;
};

class Registry {
public:
    bool add(EffectDefinition definition, std::string* error = nullptr);
    const EffectDefinition* find(std::string_view id) const;
    std::vector<EffectDefinition> all() const;
    std::vector<EffectDefinition> search(
        std::string_view query = {},
        std::string_view category = {}) const;

private:
    std::map<std::string, EffectDefinition, std::less<>> definitions_;
};

class TemplateLibrary {
public:
    bool add(EffectTemplate item, std::string* error = nullptr);
    const EffectTemplate* find(std::string_view id) const;
    std::vector<EffectTemplate> all() const;
    std::vector<EffectTemplate> search(
        std::string_view query = {},
        std::string_view effect_id = {}) const;

private:
    std::map<std::string, EffectTemplate, std::less<>> templates_;
};

enum class EffectSort { Id, Name, Category };
enum class TemplateSort { Id, Name, EffectId };

std::vector<EffectDefinition> sort_effects(
    std::vector<EffectDefinition> items,
    EffectSort field = EffectSort::Id,
    bool ascending = true);

std::vector<EffectTemplate> sort_templates(
    std::vector<EffectTemplate> items,
    TemplateSort field = TemplateSort::Id,
    bool ascending = true);

Registry make_builtin_registry();
TemplateLibrary make_builtin_templates();

std::optional<Effect> make_effect(
    const Registry& registry,
    std::string_view effect_id,
    std::string name = {},
    std::string* error = nullptr);

bool validate_effect(
    const Effect& effect,
    const Registry& registry,
    std::string* error = nullptr);

bool set_parameter(
    Effect& effect,
    const Registry& registry,
    std::string_view key,
    double value,
    std::string* error = nullptr);

bool apply_template(
    Effect& effect,
    const EffectTemplate& item,
    const Registry& registry,
    std::string* error = nullptr);

std::optional<std::string> encode_profile(
    const Profile& profile,
    const Registry& registry,
    std::string* error = nullptr);

std::optional<Profile> decode_profile(
    std::string_view encoded,
    const Registry& registry,
    std::string* error = nullptr);

std::optional<std::string> export_profile(
    const Profile& profile,
    const Registry& registry,
    std::string* error = nullptr);

std::optional<Profile> import_profile(
    std::string_view encoded,
    const Registry& registry,
    std::string* error = nullptr);

}  // namespace lumen::fxdata
