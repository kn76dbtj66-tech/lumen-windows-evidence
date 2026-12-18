#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::netinter {

// Passive registry and profile model only. This API performs no network I/O
// and has no transmit or hardware-output operations.
enum class Protocol : std::uint8_t {
    ArtNet = 1,
    Sacn = 2,
    Rdm = 3
};

std::string_view protocolName(Protocol protocol) noexcept;
std::optional<Protocol> parseProtocol(std::string_view name) noexcept;

struct Universe {
    std::uint32_t id{};
    std::string name;

    friend bool operator==(const Universe&, const Universe&) = default;
};

struct Node {
    std::string id;
    std::string label;
    std::string endpoint;
    Protocol protocol{Protocol::ArtNet};
    std::uint32_t universe_id{};
    bool favorite{};
    bool selected{};

    friend bool operator==(const Node&, const Node&) = default;
};

struct Filter {
    std::string text;
    std::optional<Protocol> protocol;
    std::optional<std::uint32_t> universe_id;
    bool favorites_only{};
};

struct BatchSummary {
    std::size_t matched{};
    std::size_t changed{};
};

struct AccessibleNode {
    std::string role;
    std::string name;
    std::string description;
    std::size_t position{};
    std::size_t total{};
};

struct Profile {
    std::string name;
    std::vector<Universe> universes;
    std::vector<Node> nodes;
};

class Registry {
public:
    bool addUniverse(Universe universe);
    bool upsertNode(Node node);
    bool removeNode(std::string_view id);
    bool renameNode(std::string_view id, std::string label);
    bool setFavorite(std::string_view id, bool favorite);

    bool select(std::string_view id, bool selected);
    bool selectMany(const std::vector<std::string>& ids);
    void clearSelection();

    BatchSummary batchAssignUniverse(std::uint32_t universe_id);
    BatchSummary batchSetFavorite(bool favorite);
    BatchSummary batchRemoveSelected();

    std::vector<Node> findNodes(const Filter& filter = {}) const;
    std::vector<AccessibleNode> accessibleNodes(
        const Filter& filter = {}) const;
    std::vector<std::string> accessibleActions() const;

    std::size_t selectedCount() const noexcept;
    std::uint64_t revision() const noexcept;
    const std::vector<Universe>& universes() const noexcept;
    const std::vector<Node>& nodes() const noexcept;

    Profile profile(std::string name) const;
    bool loadProfile(const Profile& profile);

private:
    std::vector<Universe> universes_;
    std::vector<Node> nodes_;
    std::uint64_t revision_{};

    void bumpRevision() noexcept;
};

std::optional<std::string> encodeProfile(const Profile& profile);
std::optional<Profile> decodeProfile(std::string_view encoded);

} // namespace lumen::netinter
