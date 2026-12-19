#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::netdata {

// Data only: this API has no sockets, no discovery and no
// transmission operations. Listen-only by construction: an
// endpoint is registry text, never resolved or contacted.
// Depth (S24.91): locked nodes/templates refuse edit/remove/
// move/rename/batch (except explicit unlock)/apply-template
// target/import-replace; favorite filters/sorts; note is an
// operator annotation; tags drive search/batch/AI scoring.
struct Node {
    std::string id;
    std::string name;
    std::string protocol;
    std::string endpoint;
    std::uint16_t universe{0};
    std::vector<std::string> tags;
    std::map<std::string, std::string, std::less<>> attributes;
    bool locked{};
    bool favorite{};
    std::string note{};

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
    bool locked{};
    bool favorite{};
    std::string note{};

    bool operator==(const NodeTemplate&) const = default;
};

struct Profile {
    std::string name{"default"};
    std::map<std::string, Node, std::less<>> nodes;
    std::map<std::string, NodeTemplate, std::less<>> templates;
    // Registry (drag) order of node ids; empty = id order
    // (legacy profiles), otherwise a permutation of node ids.
    std::vector<std::string> node_order;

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

// Values 0..4 are the original C ABI sort indices; depth sorts
// are appended, never renumbered.
enum class SortField { Id, Name, Protocol, Endpoint, Universe,
                       Registry, Favorite };

struct Filter {
    std::string text;
    std::string protocol;
    std::optional<std::uint16_t> universe;
    std::vector<std::string> required_tags;
    SortField sort{SortField::Id};
    bool descending{false};
    bool favorites_only{};
    bool locked_only{};
};

enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked,
                          RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct NetStats { std::size_t nodes{}; std::size_t templates{};
    std::size_t universes{}; std::size_t protocols{};
    std::size_t locked{}; std::size_t favorites{};
    std::size_t issue_count{}; std::vector<std::string> diagnostics; };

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
    std::vector<std::string> registry_order() const;
    Status import_json(std::string_view json);
    EncodeResult export_json() const;
    // Depth operations (locked-safe; explicit unlock reaches locked).
    Status set_locked(std::string_view id, bool value);
    Status set_favorite(std::string_view id, bool value);
    Status set_note(std::string_view id, std::string note);
    Status set_tags(std::string_view id, std::vector<std::string> tags);
    Status move_node(std::string_view id, std::size_t new_index);
    Status rename_node(std::string_view id, std::string new_id);
    Status duplicate_node(std::string_view id, std::string new_id);
    bool erase_template(std::string_view id);
    Status rename_template(std::string_view id, std::string new_name);
    Status add_template_from_node(std::string template_id,
                                  std::string name,
                                  std::string_view node_id);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock|
    //     set-universe|set-protocol (value_int = universe)
    BatchResult batch_nodes(const std::vector<std::string>& ids,
                            std::string_view op,
                            std::string_view value_text, int value_int,
                            std::string* error = nullptr);
    NetStats stats() const;
    std::size_t favorite_tag_hits(
        const std::vector<std::string>& tags) const;
    std::optional<std::string> report(int format,
                                      std::string* error = nullptr) const;
    Status import_policy(std::string_view json, ImportPolicy policy,
                         ImportResult* result = nullptr);

private:
    Profile profile_;
};

// AI hooks: deterministic listen-only node proposal from a
// purpose keyword (art-net/sacn/rdm/osc/midi/stage/foh/house/
// backup/custom), scored purpose recognition + favorite-tag
// overlap + universe fit; teach-rejected signatures excluded,
// variant shifts universe. Apply = validated undoable insert
// at the bridge; the proposal is registry data only, endpoint
// stays empty (nothing discovered/resolved), output blocked,
// no socket, TX OFF.
struct NodeRequest { std::string purpose;
    std::vector<std::string> tags; std::uint16_t universe = 0;
    bool favorite{}; };
struct NodeProposal { bool valid{}; Node node; int score{};
    std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string node_signature(const Node& node);
NodeProposal propose_node(const Profile& profile,
                          const NodeRequest& request,
                          const TeachFeedback& teach = {});
std::string preview_node(const Profile& profile, const Node& node);

}  // namespace lumen::netdata
