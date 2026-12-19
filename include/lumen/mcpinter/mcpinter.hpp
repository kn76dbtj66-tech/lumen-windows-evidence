#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lumen::mcpinter {

enum class Kind { Tool, Resource };
enum class Capability : std::uint32_t {
    Read = 1u << 0,
    Suggest = 1u << 1,
    Preview = 1u << 2,
    Apply = 1u << 3,
    Teach = 1u << 4,
    Explain = 1u << 5,
    Transmit = 1u << 6,
    Laser = 1u << 7,
    File = 1u << 8,
    Network = 1u << 9
};

using CapabilityMask = std::uint32_t;

constexpr CapabilityMask bit(Capability capability) noexcept {
    return static_cast<CapabilityMask>(capability);
}

inline constexpr CapabilityMask known_capabilities =
    bit(Capability::Read) | bit(Capability::Suggest) |
    bit(Capability::Preview) | bit(Capability::Apply) |
    bit(Capability::Teach) | bit(Capability::Explain) |
    bit(Capability::Transmit) | bit(Capability::Laser) |
    bit(Capability::File) | bit(Capability::Network);

inline constexpr CapabilityMask denied_capabilities =
    bit(Capability::Transmit) | bit(Capability::Laser) |
    bit(Capability::File) | bit(Capability::Network);

inline constexpr CapabilityMask default_capabilities =
    bit(Capability::Read) | bit(Capability::Suggest) |
    bit(Capability::Preview) | bit(Capability::Explain);

class Policy {
public:
    Policy() = default;

    bool grant(Capability capability) noexcept;
    void revoke(Capability capability) noexcept;
    bool allows(CapabilityMask requested) const noexcept;
    CapabilityMask granted() const noexcept;

private:
    CapabilityMask granted_{default_capabilities};
};

struct Entry {
    std::string id;
    Kind kind{Kind::Tool};
    std::string title;
    std::string description;
    std::vector<std::string> tags;
    CapabilityMask required{bit(Capability::Read)};
    bool enabled{true};
};

struct Result {
    bool ok{false};
    std::string message;
};

enum class BatchOperation { Enable, Disable, Remove };

struct Filter {
    std::string query;
    std::optional<Kind> kind;
    bool enabled_only{false};
    bool available_only{false};
    CapabilityMask required_all{0};
};

class Registry {
public:
    Result add(Entry entry);
    const Entry* find(const std::string& id) const noexcept;
    std::vector<std::string> ids() const;
    std::vector<Entry> search(const Filter& filter, const Policy& policy) const;
    Result batch(const std::vector<std::string>& ids, BatchOperation operation);
    bool can_interact(const std::string& id, const Policy& policy) const noexcept;

private:
    std::map<std::string, Entry> entries_;
};

enum class InputSource { Keyboard, Mouse, Touch };
enum class InputAction { Select, Toggle, Clear, Next, Previous, Activate };

struct InputEvent {
    InputSource source{InputSource::Keyboard};
    InputAction action{InputAction::Select};
    std::string id;
};

struct InputResult {
    bool ok{false};
    bool changed{false};
    bool activated{false};
    std::string id;
    std::string announcement;
};

struct AccessibilityState {
    std::string role;
    std::string label;
    std::string description;
    std::string disabled_reason;
    bool selected{false};
    bool focused{false};
    bool enabled{false};
    bool available{false};
};

class InteractionModel {
public:
    InputResult handle(const InputEvent& event, const Registry& registry,
                       const Policy& policy);
    std::vector<std::string> selected_ids() const;
    const std::string& focused_id() const noexcept;
    Result apply_selected(Registry& registry, BatchOperation operation);
    AccessibilityState accessibility_state(const std::string& id,
                                             const Registry& registry,
                                             const Policy& policy) const;

private:
    std::set<std::string> selected_;
    std::string focused_;
};

struct Profile {
    CapabilityMask granted{default_capabilities};
    std::vector<std::string> selected_ids;
    std::string focused_id;
};

std::optional<std::string> encode_profile(const Profile& profile);
std::optional<Profile> decode_profile(const std::string& encoded);

}  // namespace lumen::mcpinter
