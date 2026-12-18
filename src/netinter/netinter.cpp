#include "lumen/netinter/netinter.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::netinter {
namespace {

constexpr std::uint32_t kMaxUniverseId = 63999;
constexpr std::size_t kMaxRecords = 4096;
constexpr std::size_t kMaxFieldBytes = 4096;
constexpr std::size_t kMaxProfileBytes = 1024 * 1024;

bool validText(std::string_view value, bool allow_empty = false) {
    return (allow_empty || !value.empty()) &&
           value.size() <= kMaxFieldBytes &&
           value.find('\0') == std::string_view::npos;
}

bool validProtocol(Protocol protocol) {
    return protocol == Protocol::ArtNet || protocol == Protocol::Sacn ||
           protocol == Protocol::Rdm;
}

bool validUniverse(const Universe& universe) {
    return universe.id <= kMaxUniverseId && validText(universe.name);
}

bool validNodeFields(const Node& node) {
    return validText(node.id) && validText(node.label) &&
           validText(node.endpoint) && validProtocol(node.protocol) &&
           node.universe_id <= kMaxUniverseId;
}

char asciiLower(char value) {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value - 'A' + 'a');
    }
    return value;
}

bool containsAsciiInsensitive(std::string_view value,
                              std::string_view query) {
    if (query.empty()) {
        return true;
    }
    if (query.size() > value.size()) {
        return false;
    }

    for (std::size_t start = 0; start <= value.size() - query.size(); ++start) {
        std::size_t offset = 0;
        while (offset < query.size() &&
               asciiLower(value[start + offset]) ==
                   asciiLower(query[offset])) {
            ++offset;
        }
        if (offset == query.size()) {
            return true;
        }
    }
    return false;
}

bool matches(const Node& node, const Filter& filter) {
    if (filter.protocol && node.protocol != *filter.protocol) {
        return false;
    }
    if (filter.universe_id && node.universe_id != *filter.universe_id) {
        return false;
    }
    if (filter.favorites_only && !node.favorite) {
        return false;
    }
    return filter.text.empty() ||
           containsAsciiInsensitive(node.id, filter.text) ||
           containsAsciiInsensitive(node.label, filter.text) ||
           containsAsciiInsensitive(node.endpoint, filter.text);
}

const Universe* findUniverse(const std::vector<Universe>& universes,
                             std::uint32_t id) {
    const auto found = std::find_if(
        universes.begin(), universes.end(),
        [id](const Universe& universe) { return universe.id == id; });
    return found == universes.end() ? nullptr : &*found;
}

bool validProfile(const Profile& profile) {
    if (!validText(profile.name) || profile.universes.size() > kMaxRecords ||
        profile.nodes.size() > kMaxRecords) {
        return false;
    }

    for (std::size_t i = 0; i < profile.universes.size(); ++i) {
        if (!validUniverse(profile.universes[i])) {
            return false;
        }
        for (std::size_t j = i + 1; j < profile.universes.size(); ++j) {
            if (profile.universes[i].id == profile.universes[j].id) {
                return false;
            }
        }
    }

    for (std::size_t i = 0; i < profile.nodes.size(); ++i) {
        const Node& node = profile.nodes[i];
        if (!validNodeFields(node) ||
            findUniverse(profile.universes, node.universe_id) == nullptr) {
            return false;
        }
        for (std::size_t j = i + 1; j < profile.nodes.size(); ++j) {
            if (node.id == profile.nodes[j].id) {
                return false;
            }
        }
    }
    return true;
}

std::string escapeField(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string escaped;
    escaped.reserve(value.size());
    for (const unsigned char byte : value) {
        if (byte >= 0x20U && byte <= 0x7eU && byte != '%') {
            escaped.push_back(static_cast<char>(byte));
        } else {
            escaped.push_back('%');
            escaped.push_back(hex[(byte >> 4U) & 0x0fU]);
            escaped.push_back(hex[byte & 0x0fU]);
        }
    }
    return escaped;
}

int hexValue(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return -1;
}

std::optional<std::string> unescapeField(std::string_view value) {
    std::string decoded;
    decoded.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        const unsigned char byte = static_cast<unsigned char>(value[i]);
        if (value[i] == '%') {
            if (i + 2 >= value.size()) {
                return std::nullopt;
            }
            const int high = hexValue(value[i + 1]);
            const int low = hexValue(value[i + 2]);
            if (high < 0 || low < 0) {
                return std::nullopt;
            }
            decoded.push_back(static_cast<char>((high << 4) | low));
            i += 2;
        } else {
            if (byte < 0x20U || byte == 0x7fU) {
                return std::nullopt;
            }
            decoded.push_back(value[i]);
        }
    }
    if (!validText(decoded, true)) {
        return std::nullopt;
    }
    return decoded;
}

std::vector<std::string_view> split(std::string_view value, char delimiter) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = value.find(delimiter, start);
        if (end == std::string_view::npos) {
            fields.push_back(value.substr(start));
            break;
        }
        fields.push_back(value.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

bool parseUnsigned(std::string_view value, std::uint32_t& result) {
    if (value.empty()) {
        return false;
    }
    std::uint32_t parsed = 0;
    const char* const begin = value.data();
    const char* const end = begin + value.size();
    const auto conversion = std::from_chars(begin, end, parsed);
    if (conversion.ec != std::errc{} || conversion.ptr != end) {
        return false;
    }
    result = parsed;
    return true;
}

} // namespace

std::string_view protocolName(Protocol protocol) noexcept {
    switch (protocol) {
    case Protocol::ArtNet:
        return "artnet";
    case Protocol::Sacn:
        return "sacn";
    case Protocol::Rdm:
        return "rdm";
    }
    return {};
}

std::optional<Protocol> parseProtocol(std::string_view name) noexcept {
    if (name == "artnet") {
        return Protocol::ArtNet;
    }
    if (name == "sacn") {
        return Protocol::Sacn;
    }
    if (name == "rdm") {
        return Protocol::Rdm;
    }
    return std::nullopt;
}

bool Registry::addUniverse(Universe universe) {
    if (!validUniverse(universe) ||
        findUniverse(universes_, universe.id) != nullptr) {
        return false;
    }
    universes_.push_back(std::move(universe));
    std::sort(universes_.begin(), universes_.end(),
              [](const Universe& left, const Universe& right) {
                  return left.id < right.id;
              });
    bumpRevision();
    return true;
}

bool Registry::upsertNode(Node node) {
    if (!validNodeFields(node) ||
        findUniverse(universes_, node.universe_id) == nullptr) {
        return false;
    }

    const auto found = std::find_if(
        nodes_.begin(), nodes_.end(),
        [&node](const Node& current) { return current.id == node.id; });
    if (found != nodes_.end()) {
        node.selected = found->selected;
        if (*found == node) {
            return true;
        }
        *found = std::move(node);
    } else {
        node.selected = false;
        nodes_.push_back(std::move(node));
    }

    std::sort(nodes_.begin(), nodes_.end(),
              [](const Node& left, const Node& right) {
                  return left.id < right.id;
              });
    bumpRevision();
    return true;
}

bool Registry::removeNode(std::string_view id) {
    const auto found = std::find_if(
        nodes_.begin(), nodes_.end(),
        [id](const Node& node) { return node.id == id; });
    if (found == nodes_.end()) {
        return false;
    }
    nodes_.erase(found);
    bumpRevision();
    return true;
}

bool Registry::renameNode(std::string_view id, std::string label) {
    if (!validText(label)) {
        return false;
    }
    const auto found = std::find_if(
        nodes_.begin(), nodes_.end(),
        [id](const Node& node) { return node.id == id; });
    if (found == nodes_.end()) {
        return false;
    }
    if (found->label != label) {
        found->label = std::move(label);
        bumpRevision();
    }
    return true;
}

bool Registry::setFavorite(std::string_view id, bool favorite) {
    const auto found = std::find_if(
        nodes_.begin(), nodes_.end(),
        [id](const Node& node) { return node.id == id; });
    if (found == nodes_.end()) {
        return false;
    }
    if (found->favorite != favorite) {
        found->favorite = favorite;
        bumpRevision();
    }
    return true;
}

bool Registry::select(std::string_view id, bool selected) {
    const auto found = std::find_if(
        nodes_.begin(), nodes_.end(),
        [id](const Node& node) { return node.id == id; });
    if (found == nodes_.end()) {
        return false;
    }
    if (found->selected != selected) {
        found->selected = selected;
        bumpRevision();
    }
    return true;
}

bool Registry::selectMany(const std::vector<std::string>& ids) {
    for (const std::string& id : ids) {
        const auto found = std::find_if(
            nodes_.begin(), nodes_.end(),
            [&id](const Node& node) { return node.id == id; });
        if (found == nodes_.end()) {
            return false;
        }
    }

    bool changed = false;
    for (Node& node : nodes_) {
        const bool should_select =
            std::find(ids.begin(), ids.end(), node.id) != ids.end();
        if (node.selected != should_select) {
            node.selected = should_select;
            changed = true;
        }
    }
    if (changed) {
        bumpRevision();
    }
    return true;
}

void Registry::clearSelection() {
    bool changed = false;
    for (Node& node : nodes_) {
        if (node.selected) {
            node.selected = false;
            changed = true;
        }
    }
    if (changed) {
        bumpRevision();
    }
}

BatchSummary Registry::batchAssignUniverse(std::uint32_t universe_id) {
    if (findUniverse(universes_, universe_id) == nullptr) {
        return {};
    }

    BatchSummary summary;
    for (Node& node : nodes_) {
        if (node.selected) {
            ++summary.matched;
            if (node.universe_id != universe_id) {
                node.universe_id = universe_id;
                ++summary.changed;
            }
        }
    }
    if (summary.changed > 0) {
        bumpRevision();
    }
    return summary;
}

BatchSummary Registry::batchSetFavorite(bool favorite) {
    BatchSummary summary;
    for (Node& node : nodes_) {
        if (node.selected) {
            ++summary.matched;
            if (node.favorite != favorite) {
                node.favorite = favorite;
                ++summary.changed;
            }
        }
    }
    if (summary.changed > 0) {
        bumpRevision();
    }
    return summary;
}

BatchSummary Registry::batchRemoveSelected() {
    BatchSummary summary;
    const auto new_end = std::remove_if(
        nodes_.begin(), nodes_.end(), [&summary](const Node& node) {
            if (node.selected) {
                ++summary.matched;
                return true;
            }
            return false;
        });
    summary.changed = summary.matched;
    nodes_.erase(new_end, nodes_.end());
    if (summary.changed > 0) {
        bumpRevision();
    }
    return summary;
}

std::vector<Node> Registry::findNodes(const Filter& filter) const {
    std::vector<Node> result;
    for (const Node& node : nodes_) {
        if (matches(node, filter)) {
            result.push_back(node);
        }
    }
    return result;
}

std::vector<AccessibleNode> Registry::accessibleNodes(
    const Filter& filter) const {
    const std::vector<Node> found = findNodes(filter);
    std::vector<AccessibleNode> result;
    result.reserve(found.size());
    for (std::size_t i = 0; i < found.size(); ++i) {
        const Node& node = found[i];
        std::string description(protocolName(node.protocol));
        description += "; endpoint ";
        description += node.endpoint;
        description += "; universe ";
        description += std::to_string(node.universe_id);
        description += node.favorite ? "; favourite" : "; not favourite";
        description += node.selected ? "; selected" : "; not selected";
        result.push_back(
            {"network node", node.label, std::move(description), i + 1,
             found.size()});
    }
    return result;
}

std::vector<std::string> Registry::accessibleActions() const {
    return {"Select node",
            "Clear selection",
            "Filter nodes by text, protocol, or universe",
            "Assign selected nodes to a universe",
            "Mark selected nodes as favourite",
            "Remove selected nodes from the registry",
            "Save or load a profile"};
}

std::size_t Registry::selectedCount() const noexcept {
    return static_cast<std::size_t>(std::count_if(
        nodes_.begin(), nodes_.end(),
        [](const Node& node) { return node.selected; }));
}

std::uint64_t Registry::revision() const noexcept {
    return revision_;
}

const std::vector<Universe>& Registry::universes() const noexcept {
    return universes_;
}

const std::vector<Node>& Registry::nodes() const noexcept {
    return nodes_;
}

Profile Registry::profile(std::string name) const {
    Profile result{name, universes_, nodes_};
    for (Node& node : result.nodes) {
        node.selected = false;
    }
    return result;
}

bool Registry::loadProfile(const Profile& profile_value) {
    if (!validProfile(profile_value)) {
        return false;
    }

    std::vector<Universe> candidate_universes = profile_value.universes;
    std::vector<Node> candidate_nodes = profile_value.nodes;
    for (Node& node : candidate_nodes) {
        node.selected = false;
    }
    std::sort(candidate_universes.begin(), candidate_universes.end(),
              [](const Universe& left, const Universe& right) {
                  return left.id < right.id;
              });
    std::sort(candidate_nodes.begin(), candidate_nodes.end(),
              [](const Node& left, const Node& right) {
                  return left.id < right.id;
              });

    if (universes_ == candidate_universes && nodes_ == candidate_nodes) {
        return true;
    }
    universes_ = std::move(candidate_universes);
    nodes_ = std::move(candidate_nodes);
    bumpRevision();
    return true;
}

void Registry::bumpRevision() noexcept {
    if (revision_ != std::numeric_limits<std::uint64_t>::max()) {
        ++revision_;
    }
}

std::optional<std::string> encodeProfile(const Profile& profile_value) {
    if (!validProfile(profile_value)) {
        return std::nullopt;
    }

    std::vector<Universe> universes = profile_value.universes;
    std::vector<Node> nodes = profile_value.nodes;
    std::sort(universes.begin(), universes.end(),
              [](const Universe& left, const Universe& right) {
                  return left.id < right.id;
              });
    std::sort(nodes.begin(), nodes.end(),
              [](const Node& left, const Node& right) {
                  return left.id < right.id;
              });

    std::string output;
    const auto append = [&output](std::string_view value) {
        if (value.size() > kMaxProfileBytes - output.size()) {
            return false;
        }
        output.append(value);
        return true;
    };
    const auto appendLine = [&append](std::string_view line) {
        return append(line) && append("\n");
    };

    if (!appendLine("LNI-PROFILE/1") ||
        !append("P\t" + escapeField(profile_value.name) + "\n")) {
        return std::nullopt;
    }

    for (const Universe& universe : universes) {
        const std::string line =
            "U\t" + std::to_string(universe.id) + "\t" +
            escapeField(universe.name) + "\n";
        if (!append(line)) {
            return std::nullopt;
        }
    }
    for (const Node& node : nodes) {
        const std::string line =
            "N\t" + escapeField(node.id) + "\t" +
            std::string(protocolName(node.protocol)) + "\t" +
            std::to_string(node.universe_id) + "\t" +
            (node.favorite ? "1" : "0") + "\t" +
            escapeField(node.label) + "\t" + escapeField(node.endpoint) +
            "\n";
        if (!append(line)) {
            return std::nullopt;
        }
    }
    return output;
}

std::optional<Profile> decodeProfile(std::string_view encoded) {
    if (encoded.empty() || encoded.size() > kMaxProfileBytes) {
        return std::nullopt;
    }

    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start < encoded.size()) {
        const std::size_t end = encoded.find('\n', start);
        if (end == std::string_view::npos) {
            lines.push_back(encoded.substr(start));
            break;
        }
        lines.push_back(encoded.substr(start, end - start));
        start = end + 1;
    }
    if (lines.size() < 2 || lines[0] != "LNI-PROFILE/1") {
        return std::nullopt;
    }

    const std::vector<std::string_view> profile_fields =
        split(lines[1], '\t');
    if (profile_fields.size() != 2 || profile_fields[0] != "P") {
        return std::nullopt;
    }
    const std::optional<std::string> profile_name =
        unescapeField(profile_fields[1]);
    if (!profile_name || profile_name->empty()) {
        return std::nullopt;
    }

    Profile result;
    result.name = *profile_name;
    bool seen_node = false;
    for (std::size_t i = 2; i < lines.size(); ++i) {
        const std::vector<std::string_view> fields = split(lines[i], '\t');
        if (fields[0] == "U") {
            if (seen_node || fields.size() != 3) {
                return std::nullopt;
            }
            std::uint32_t id = 0;
            const std::optional<std::string> name = unescapeField(fields[2]);
            if (!parseUnsigned(fields[1], id) || !name) {
                return std::nullopt;
            }
            result.universes.push_back({id, *name});
        } else if (fields[0] == "N") {
            if (fields.size() != 7) {
                return std::nullopt;
            }
            seen_node = true;
            const std::optional<std::string> id = unescapeField(fields[1]);
            const std::optional<Protocol> protocol = parseProtocol(fields[2]);
            std::uint32_t universe_id = 0;
            const std::optional<std::string> label = unescapeField(fields[5]);
            const std::optional<std::string> endpoint =
                unescapeField(fields[6]);
            if (!id || !protocol || !parseUnsigned(fields[3], universe_id) ||
                (fields[4] != "0" && fields[4] != "1") || !label ||
                !endpoint) {
                return std::nullopt;
            }
            result.nodes.push_back(
                {*id, *label, *endpoint, *protocol, universe_id,
                 fields[4] == "1", false});
        } else {
            return std::nullopt;
        }
        if (result.universes.size() > kMaxRecords ||
            result.nodes.size() > kMaxRecords) {
            return std::nullopt;
        }
    }

    if (!validProfile(result)) {
        return std::nullopt;
    }
    return result;
}

} // namespace lumen::netinter
