#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fixinter {

struct FixtureProfile {
    std::string id;
    std::string manufacturer;
    std::string model;
    std::string mode;
    std::vector<std::string> channels;

    bool operator==(const FixtureProfile&) const = default;
};

struct Fixture {
    std::string id;
    std::string name;
    FixtureProfile profile;
    std::uint32_t universe{1};
    std::uint16_t address{1};
    bool enabled{true};
};

struct BrowserFilter {
    std::string query;
    std::string manufacturer;
    std::string mode;
    std::optional<bool> enabled;
    std::optional<std::uint32_t> universe;
};

enum class SortKey {
    Id,
    Name,
    Manufacturer,
    Model,
    Mode
};

enum class AccessibilityAction {
    FocusNext,
    FocusPrevious,
    SelectFocused,
    ToggleFocused,
    ClearSelection,
    SelectAllVisible
};

struct AccessibilityItem {
    std::string fixture_id;
    std::string label;
    std::string description;
    bool selected{false};
    bool focused{false};
    bool enabled{false};
};

struct AccessibilityResult {
    bool handled{false};
    std::string focused_id;
    std::string announcement;
};

struct BatchResult {
    bool ok{false};
    std::size_t changed{0};
    std::string error;

    explicit operator bool() const noexcept {
        return ok;
    }
};

std::string encode_profile(const FixtureProfile& profile);
std::optional<FixtureProfile> decode_profile(std::string_view encoded);

class Registry {
public:
    static constexpr std::uint32_t kMinUniverse = 1;
    static constexpr std::uint32_t kMaxUniverse = 63999;
    static constexpr std::uint16_t kMinAddress = 1;
    static constexpr std::uint16_t kMaxAddress = 512;
    static constexpr std::size_t kMaxProfileChannels = 512;

    bool add(Fixture fixture);
    bool remove(std::string_view id);
    const Fixture* find(std::string_view id) const;

    std::vector<Fixture> browse(
        const BrowserFilter& filter = {},
        SortKey sort = SortKey::Name,
        bool descending = false) const;

    bool select(std::string_view id, bool selected);
    bool toggle_selection(std::string_view id);
    bool is_selected(std::string_view id) const;
    void clear_selection();
    std::size_t select_all_visible(const BrowserFilter& filter = {});
    std::vector<std::string> selected_ids() const;

    std::vector<AccessibilityItem> accessibility_items(
        const BrowserFilter& filter = {}) const;
    AccessibilityResult accessibility_action(
        AccessibilityAction action,
        const BrowserFilter& filter = {});
    const std::string& focused_id() const noexcept;

    BatchResult set_selected_enabled(bool enabled);
    BatchResult move_selected_to_universe(std::uint32_t universe);
    BatchResult assign_selected_addresses(
        std::uint16_t first_address,
        std::uint16_t stride);
    BatchResult rename_selected(
        std::string prefix,
        std::string suffix);
    BatchResult remove_selected();

private:
    std::map<std::string, Fixture, std::less<>> fixtures_;
    std::set<std::string, std::less<>> selected_;
    std::string focused_id_;
};

} // namespace lumen::fixinter
