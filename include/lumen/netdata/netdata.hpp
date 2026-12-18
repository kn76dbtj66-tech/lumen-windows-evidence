#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::netdata {

// Data only: this API has no sockets and provides no transmission operations.
struct Node {
    std::string id;
    std::string name;
    std::string protocol;
    std::string endpoint;
    std::uint16_t universe{0};
    std::vector<std::string> tags;
    std::map<std::string, std::string, std::less<>> attributes;

    bool operator==(const Node&) const = default;
};

struct NodeTemplate {
    std::string id;
    std::string name;
    std::string protocol;
    std::string endpoint;
    std::uint16_t universe{0};
    std::vector<std::string> tags;
    std::map<std::string, std::string, std::less<>> attributes;

    bool operator==(const NodeTemplate&) const = default;
};

struct Profile {
    std::string name{"default"};
    std::map<std::string, Node, std::less<>> nodes;
    std::map<std::string, NodeTemplate, std::less<>> templates;

    bool operator==(const Profile&) const = default;
};

struct Status {
    bool ok{true};
    std::string error;

    explicit operator bool() const noexcept { return ok; }
    static Status failure(std::string message) {
        return {false, std::move(message)};
    }
};

struct DecodeResult {
    std::optional<Profile> profile;
    std::string error;

    bool ok() const noexcept { return profile.has_value(); }
};

struct EncodeResult {
    std::string json;
    std::string error;

    bool ok() const noexcept { return error.empty(); }
};

enum class SortField { Id, Name, Protocol, Endpoint, Universe };

struct Filter {
    std::string text;
    std::string protocol;
    std::optional<std::uint16_t> universe;
    std::vector<std::string> required_tags;
    SortField sort{SortField::Id};
    bool descending{false};
};

std::vector<NodeTemplate> built_in_templates();
EncodeResult encode_profile(const Profile& profile);
DecodeResult decode_profile(std::string_view json);

class Registry {
public:
    Registry() = default;

    const Profile& profile() const noexcept { return profile_; }
    const Node* find_node(std::string_view id) const noexcept;

    Status replace(Profile profile);
    Status upsert_node(Node node);
    bool erase_node(std::string_view id);
    Status upsert_template(NodeTemplate node_template);
    Status install_builtin_templates();
    Status apply_template(std::string_view template_id,
                         std::string node_id,
                         std::string name = {},
                         std::string endpoint = {});

    std::vector<Node> search(const Filter& filter = {}) const;
    Status import_json(std::string_view json);
    EncodeResult export_json() const;

private:
    Profile profile_;
};

}  // namespace lumen::netdata
