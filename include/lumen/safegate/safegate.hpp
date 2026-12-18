#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::safegate {

enum class Mode { demo, physical };
enum class SortField { id, adapter, grand_master, output_enabled };

struct SafetyRecord {
    std::string id;
    std::string adapter;
    bool output_enabled{false};
    double grand_master{0.0}; // Normalized range: 0.0 through 1.0.
    bool blackout{true};
    bool watchdog{false};
    bool fail_safe_on_disconnect{false};
    bool laser_interlock{false};
    std::vector<std::string> tags;
    std::map<std::string, std::string, std::less<>> evidence;
};

using AdapterSafetyRecord = SafetyRecord;

struct Evaluation {
    bool allowed{false};
    std::vector<std::string> failures;
};

struct SearchOptions {
    std::string text; // Searches id, adapter, and tags, case-insensitively.
    std::optional<std::string> adapter_filter;
    std::optional<bool> output_enabled;
    std::optional<bool> blackout;
    SortField sort_by{SortField::id};
    bool descending{false};
};

class SafetyGate {
public:
    explicit SafetyGate(Mode mode = Mode::demo);

    Mode mode() const noexcept;
    void set_mode(Mode mode) noexcept;

    bool register_adapter(const SafetyRecord& record);
    bool upsert_adapter(const SafetyRecord& record);
    // Merge replaces scalar settings, unions tags, and lets non-empty incoming
    // evidence replace matching evidence. Every merge disables output.
    bool merge_adapter(const SafetyRecord& record);
    bool erase_adapter(std::string_view id);
    const SafetyRecord* find(std::string_view id) const noexcept;
    std::vector<SafetyRecord> list() const;

    // Enabling is an explicit, session-only user action and works only in
    // physical mode. Imports, registrations, updates, and mode changes cannot
    // enable output.
    bool enable_output(std::string_view id, bool enabled = true);
    bool set_evidence(std::string_view id, std::string_view criterion,
                      std::string_view evidence);

    Evaluation evaluate(std::string_view id) const;

    static std::vector<std::string> preset_names();
    bool apply_preset(std::string_view id, std::string_view name);
    bool apply_template(std::string_view id, std::string_view name);

    static std::string encode(const SafetyRecord& record);
    static std::optional<SafetyRecord> decode(std::string_view encoded,
                                               std::string* error = nullptr);
    std::string export_all() const;
    // Valid lines are merged even if another line is invalid. Returns false
    // when any line fails; optional errors receive line-numbered messages.
    bool import_all(std::string_view encoded,
                    std::vector<std::string>* errors = nullptr);

    std::vector<SafetyRecord> search(const SearchOptions& options = {}) const;

private:
    Mode mode_;
    std::map<std::string, SafetyRecord, std::less<>> records_;
    std::set<std::string, std::less<>> explicitly_enabled_;
};

} // namespace lumen::safegate
