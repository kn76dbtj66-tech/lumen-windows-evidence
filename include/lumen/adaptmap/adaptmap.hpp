#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::adaptmap {

enum class Kind {
    enttec_open, enttec_pro, ftdi, udmx, serial, artnet, sacn, virtual_demo
};
enum class MergeMode { htp, ltp };
enum class SortKey { id, kind, connected, output_enabled };

struct Diagnostics {
    std::uint64_t frames_processed = 0;
    std::uint64_t frames_dropped = 0;
    std::uint64_t disconnects = 0;
    std::uint64_t errors = 0;
};

struct Adapter {
    std::string id;
    Kind kind = Kind::virtual_demo;
    std::vector<std::string> ports;
    std::vector<std::uint16_t> universes_supported;
    bool output_enabled = false;
    bool connected = false;
    Diagnostics diagnostics;
    std::map<std::string, std::string, std::less<>> tags;
};

struct Mapping {
    std::uint16_t show_universe = 0;
    std::string adapter_id;
    std::string adapter_port;
    int priority = 0;
    MergeMode merge_mode = MergeMode::htp;
    bool operator==(const Mapping&) const = default;
};

struct SafetyContext {
    double grand_master = 1.0;
    bool blackout = false;
    bool watchdog_ok = true;
};

struct SafetyDecision {
    bool allowed = false;
    bool fail_safe_blackout = false;
    std::string reason;
};

struct SearchOptions {
    std::string text;
    std::optional<Kind> kind;
    std::optional<bool> connected;
    std::optional<bool> output_enabled;
    bool include_tags = true;
    SortKey sort_key = SortKey::id;
    bool descending = false;
};

struct Preset {
    std::string id;
    std::string label;
    std::vector<Mapping> mappings;
};

struct AdapterTemplate {
    std::string id;
    std::optional<Kind> kind;
    std::map<std::string, std::string, std::less<>> required_tags;
};

struct TemplateValidation {
    bool passed = false;
    std::vector<std::string> missing;
    std::vector<std::string> failed;
};

struct MergeInput {
    std::string mapping_id;
    int priority = 0;
    MergeMode mode = MergeMode::htp;
    std::uint64_t sequence = 0;
    std::vector<std::uint8_t> values;
};

class Registry {
public:
    bool add_adapter(Adapter adapter);
    bool remove_adapter(std::string_view id);
    bool set_connected(std::string_view id, bool connected);
    bool set_output_enabled(std::string_view id, bool enabled);
    bool record_frame(std::string_view id, bool accepted);

    bool add_mapping(Mapping mapping);
    bool add_preset(Preset preset);
    bool apply_preset(std::string_view id);
    bool add_template(AdapterTemplate value);
    TemplateValidation check_template(
        std::string_view template_id, std::string_view adapter_id) const;

    std::vector<Adapter> search(SearchOptions options = {}) const;
    SafetyDecision evaluate(
        std::string_view adapter_id, SafetyContext context = {}) const;

    bool fail_safe_blackout() const noexcept { return fail_safe_blackout_; }
    void set_fail_safe_blackout(bool active) noexcept {
        fail_safe_blackout_ = active;
    }
    void clear_fail_safe_blackout() noexcept { fail_safe_blackout_ = false; }

    const std::map<std::string, Adapter, std::less<>>& adapters() const noexcept {
        return adapters_;
    }
    const std::vector<Mapping>& mappings() const noexcept { return mappings_; }
    const std::map<std::string, Preset, std::less<>>& presets() const noexcept {
        return presets_;
    }
    const std::map<std::string, AdapterTemplate, std::less<>>& templates()
        const noexcept {
        return templates_;
    }

    std::string encode() const;
    bool import_text(std::string_view text, std::string* error = nullptr);

private:
    bool mapping_valid(const Mapping& mapping) const;

    std::map<std::string, Adapter, std::less<>> adapters_;
    std::vector<Mapping> mappings_;
    std::map<std::string, Preset, std::less<>> presets_;
    std::map<std::string, AdapterTemplate, std::less<>> templates_;
    bool fail_safe_blackout_ = false;
};

std::optional<Registry> decode(std::string_view text, std::string* error = nullptr);
std::vector<std::uint8_t> merge_frames(const std::vector<MergeInput>& inputs);

}  // namespace lumen::adaptmap
