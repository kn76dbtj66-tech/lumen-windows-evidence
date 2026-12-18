#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::macrodata {

struct Trigger {
    std::string id;
    std::string type;
    std::string value;
    bool enabled{true};

    friend bool operator==(const Trigger&, const Trigger&) = default;
};

struct Macro {
    std::string id;
    std::string name;
    std::string description;
    std::vector<std::string> tags;
    bool enabled{true};
    std::vector<Trigger> triggers;

    friend bool operator==(const Macro&, const Macro&) = default;
};

struct Profile {
    std::string id;
    std::string name;
    std::vector<Macro> macros;

    friend bool operator==(const Profile&, const Profile&) = default;
};

struct MacroTemplate {
    std::string id;
    std::string name;
    Macro macro;

    friend bool operator==(const MacroTemplate&, const MacroTemplate&) = default;
};

struct Preset {
    std::string id;
    std::string name;
    Profile profile;

    friend bool operator==(const Preset&, const Preset&) = default;
};

struct Result {
    bool ok{};
    std::string message;

    explicit operator bool() const noexcept { return ok; }
};

enum class SortField {
    id,
    name,
    trigger_count
};

struct Query {
    std::string text;
    std::string tag;
    std::optional<bool> enabled;
    SortField sort_by{SortField::id};
    bool ascending{true};
};

// Canonical, tab-separated profile codec. Fields escape control bytes and '%'
// as uppercase %HH sequences.
Result encode_profile(const Profile& profile, std::string& encoded);
Result decode_profile(std::string_view encoded, Profile& profile);

class Registry {
public:
    bool add(Macro macro, std::string* error = nullptr);
    bool erase(std::string_view id);
    const Macro* find(std::string_view id) const;
    Macro* find(std::string_view id);
    std::size_t size() const noexcept;

    std::vector<Macro> all() const;
    std::vector<Macro> search(std::string_view text) const;
    std::vector<Macro> filter(const Query& criteria) const;
    std::vector<Macro> query(const Query& criteria) const;
    static void sort(std::vector<Macro>& macros,
                     SortField field,
                     bool ascending = true);

    bool add_template(MacroTemplate macro_template,
                      std::string* error = nullptr);
    bool instantiate_template(std::string_view template_id,
                              std::string macro_id,
                              Macro* created = nullptr,
                              std::string* error = nullptr);
    std::vector<MacroTemplate> templates() const;

    bool add_preset(Preset preset, std::string* error = nullptr);
    bool apply_preset(std::string_view preset_id,
                      bool replace,
                      std::string* error = nullptr);
    std::vector<Preset> presets() const;

    Profile export_profile(std::string id, std::string name) const;
    bool import_profile(const Profile& profile,
                        bool replace,
                        std::string* error = nullptr);

private:
    std::map<std::string, Macro, std::less<>> macros_;
    std::map<std::string, MacroTemplate, std::less<>> templates_;
    std::map<std::string, Preset, std::less<>> presets_;
};

} // namespace lumen::macrodata
