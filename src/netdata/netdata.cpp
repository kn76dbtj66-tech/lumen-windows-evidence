#include "lumen/netdata/netdata.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace lumen::netdata {
namespace {

template <class Record>
bool validate_record(const Record& record, std::string& error) {
    if (record.id.empty() || record.name.empty() || record.protocol.empty()) {
        error = "record id, name, and protocol must be non-empty";
        return false;
    }
    for (const auto& tag : record.tags) {
        if (tag.empty()) {
            error = "tags must be non-empty";
            return false;
        }
    }
    for (const auto& [key, value] : record.attributes) {
        (void)value;
        if (key.empty()) {
            error = "attribute keys must be non-empty";
            return false;
        }
    }
    return true;
}

template <class Record>
void normalize_tags(Record& record) {
    std::sort(record.tags.begin(), record.tags.end());
    record.tags.erase(std::unique(record.tags.begin(), record.tags.end()),
                      record.tags.end());
}

bool validate_profile(const Profile& profile, std::string& error) {
    if (profile.name.empty()) {
        error = "profile name must be non-empty";
        return false;
    }
    for (const auto& [key, node] : profile.nodes) {
        if (key != node.id) {
            error = "node map key must match node id";
            return false;
        }
        if (!validate_record(node, error)) {
            return false;
        }
    }
    for (const auto& [key, node_template] : profile.templates) {
        if (key != node_template.id) {
            error = "template map key must match template id";
            return false;
        }
        if (!validate_record(node_template, error)) {
            return false;
        }
    }
    return true;
}

std::string fold_case(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result.push_back(static_cast<char>(std::tolower(ch)));
    }
    return result;
}

bool contains_folded(std::string_view value, std::string_view needle) {
    return fold_case(value).find(needle) != std::string::npos;
}

void append_json_string(std::string& out, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    out.push_back('"');
    for (const unsigned char ch : value) {
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20) {
                    out += "\\u00";
                    out.push_back(hex[ch >> 4]);
                    out.push_back(hex[ch & 0x0f]);
                } else {
                    out.push_back(static_cast<char>(ch));
                }
        }
    }
    out.push_back('"');
}

struct Json {
    enum class Kind { Null, Boolean, Number, String, Array, Object };

    Kind kind{Kind::Null};
    std::string scalar;
    std::vector<Json> array;
    std::map<std::string, Json, std::less<>> object;
};

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    bool parse(Json& out) {
        skip_space();
        if (!parse_value(out, 0)) {
            return false;
        }
        skip_space();
        if (position_ != input_.size()) {
            return fail("trailing characters");
        }
        return true;
    }

    const std::string& error() const noexcept { return error_; }

private:
    bool fail(std::string message) {
        if (error_.empty()) {
            error_ = std::move(message);
        }
        return false;
    }

    void skip_space() {
        while (position_ < input_.size()) {
            const char ch = input_[position_];
            if (ch != ' ' && ch != '\t' && ch != '\n' && ch != '\r') {
                break;
            }
            ++position_;
        }
    }

    bool consume(char expected) {
        if (position_ >= input_.size() || input_[position_] != expected) {
            return false;
        }
        ++position_;
        return true;
    }

    bool parse_value(Json& out, unsigned depth) {
        if (depth > 64) {
            return fail("JSON nesting limit exceeded");
        }
        skip_space();
        if (position_ >= input_.size()) {
            return fail("expected a JSON value");
        }

        const char ch = input_[position_];
        if (ch == '"') {
            out.kind = Json::Kind::String;
            return parse_string(out.scalar);
        }
        if (ch == '{') {
            return parse_object(out, depth + 1);
        }
        if (ch == '[') {
            return parse_array(out, depth + 1);
        }
        if (ch == '-' || (ch >= '0' && ch <= '9')) {
            return parse_number(out);
        }
        if (match_literal("true")) {
            out.kind = Json::Kind::Boolean;
            out.scalar = "true";
            return true;
        }
        if (match_literal("false")) {
            out.kind = Json::Kind::Boolean;
            out.scalar = "false";
            return true;
        }
        if (match_literal("null")) {
            out.kind = Json::Kind::Null;
            return true;
        }
        return fail("invalid JSON value");
    }

    bool match_literal(std::string_view literal) {
        if (input_.substr(position_, literal.size()) != literal) {
            return false;
        }
        position_ += literal.size();
        return true;
    }

    bool parse_object(Json& out, unsigned depth) {
        out.kind = Json::Kind::Object;
        ++position_;
        skip_space();
        if (consume('}')) {
            return true;
        }
        while (position_ < input_.size()) {
            std::string key;
            if (!parse_string(key)) {
                return false;
            }
            skip_space();
            if (!consume(':')) {
                return fail("expected ':' in object");
            }
            Json value;
            if (!parse_value(value, depth)) {
                return false;
            }
            if (!out.object.emplace(std::move(key), std::move(value)).second) {
                return fail("duplicate object key");
            }
            skip_space();
            if (consume('}')) {
                return true;
            }
            if (!consume(',')) {
                return fail("expected ',' or '}' in object");
            }
            skip_space();
        }
        return fail("unterminated object");
    }

    bool parse_array(Json& out, unsigned depth) {
        out.kind = Json::Kind::Array;
        ++position_;
        skip_space();
        if (consume(']')) {
            return true;
        }
        while (position_ < input_.size()) {
            Json value;
            if (!parse_value(value, depth)) {
                return false;
            }
            out.array.push_back(std::move(value));
            skip_space();
            if (consume(']')) {
                return true;
            }
            if (!consume(',')) {
                return fail("expected ',' or ']' in array");
            }
        }
        return fail("unterminated array");
    }

    bool parse_string(std::string& out) {
        if (!consume('"')) {
            return fail("expected string");
        }
        while (position_ < input_.size()) {
            const unsigned char ch =
                static_cast<unsigned char>(input_[position_++]);
            if (ch == '"') {
                return true;
            }
            if (ch < 0x20) {
                return fail("unescaped control character in string");
            }
            if (ch != '\\') {
                out.push_back(static_cast<char>(ch));
                continue;
            }
            if (position_ >= input_.size()) {
                return fail("unterminated escape sequence");
            }
            const char escape = input_[position_++];
            switch (escape) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    std::uint32_t codepoint = 0;
                    if (!parse_hex4(codepoint)) {
                        return false;
                    }
                    if (codepoint >= 0xd800 && codepoint <= 0xdbff) {
                        if (position_ + 2 > input_.size() ||
                            input_[position_] != '\\' ||
                            input_[position_ + 1] != 'u') {
                            return fail("missing low surrogate");
                        }
                        position_ += 2;
                        std::uint32_t low = 0;
                        if (!parse_hex4(low)) {
                            return false;
                        }
                        if (low < 0xdc00 || low > 0xdfff) {
                            return fail("invalid low surrogate");
                        }
                        codepoint = 0x10000 +
                                    ((codepoint - 0xd800) << 10) +
                                    (low - 0xdc00);
                    } else if (codepoint >= 0xdc00 && codepoint <= 0xdfff) {
                        return fail("unexpected low surrogate");
                    }
                    append_utf8(out, codepoint);
                    break;
                }
                default: return fail("invalid string escape");
            }
        }
        return fail("unterminated string");
    }

    bool parse_hex4(std::uint32_t& value) {
        if (input_.size() - position_ < 4) {
            return fail("incomplete unicode escape");
        }
        value = 0;
        for (int index = 0; index < 4; ++index) {
            const char ch = input_[position_++];
            value <<= 4;
            if (ch >= '0' && ch <= '9') {
                value += static_cast<std::uint32_t>(ch - '0');
            } else if (ch >= 'a' && ch <= 'f') {
                value += static_cast<std::uint32_t>(ch - 'a' + 10);
            } else if (ch >= 'A' && ch <= 'F') {
                value += static_cast<std::uint32_t>(ch - 'A' + 10);
            } else {
                return fail("invalid unicode escape");
            }
        }
        return true;
    }

    static void append_utf8(std::string& out, std::uint32_t codepoint) {
        if (codepoint <= 0x7f) {
            out.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7ff) {
            out.push_back(static_cast<char>(0xc0 | (codepoint >> 6)));
            out.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
        } else if (codepoint <= 0xffff) {
            out.push_back(static_cast<char>(0xe0 | (codepoint >> 12)));
            out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
        } else {
            out.push_back(static_cast<char>(0xf0 | (codepoint >> 18)));
            out.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | (codepoint & 0x3f)));
        }
    }

    bool parse_number(Json& out) {
        const std::size_t start = position_;
        consume('-');
        if (position_ >= input_.size()) {
            return fail("incomplete number");
        }
        if (consume('0')) {
            if (position_ < input_.size() && input_[position_] >= '0' &&
                input_[position_] <= '9') {
                return fail("leading zero in number");
            }
        } else {
            if (input_[position_] < '1' || input_[position_] > '9') {
                return fail("invalid number");
            }
            while (position_ < input_.size() && input_[position_] >= '0' &&
                   input_[position_] <= '9') {
                ++position_;
            }
        }
        if (consume('.')) {
            const std::size_t fraction_start = position_;
            while (position_ < input_.size() && input_[position_] >= '0' &&
                   input_[position_] <= '9') {
                ++position_;
            }
            if (fraction_start == position_) {
                return fail("missing fraction digits");
            }
        }
        if (position_ < input_.size() &&
            (input_[position_] == 'e' || input_[position_] == 'E')) {
            ++position_;
            if (position_ < input_.size() &&
                (input_[position_] == '+' || input_[position_] == '-')) {
                ++position_;
            }
            const std::size_t exponent_start = position_;
            while (position_ < input_.size() && input_[position_] >= '0' &&
                   input_[position_] <= '9') {
                ++position_;
            }
            if (exponent_start == position_) {
                return fail("missing exponent digits");
            }
        }
        out.kind = Json::Kind::Number;
        out.scalar = std::string(input_.substr(start, position_ - start));
        return true;
    }

    std::string_view input_;
    std::size_t position_{0};
    std::string error_;
};

const Json* member(const Json& value, std::string_view key) {
    if (value.kind != Json::Kind::Object) {
        return nullptr;
    }
    const auto found = value.object.find(key);
    return found == value.object.end() ? nullptr : &found->second;
}

bool string_member(const Json& object,
                   std::string_view key,
                   std::string& result,
                   std::string& error) {
    const Json* value = member(object, key);
    if (value == nullptr || value->kind != Json::Kind::String) {
        error = "missing or invalid string field: " + std::string(key);
        return false;
    }
    result = value->scalar;
    return true;
}

bool uint_member(const Json& object,
                 std::string_view key,
                 std::uint16_t& result,
                 std::string& error) {
    const Json* value = member(object, key);
    if (value == nullptr || value->kind != Json::Kind::Number) {
        error = "missing or invalid integer field: " + std::string(key);
        return false;
    }
    unsigned int parsed = 0;
    const char* begin = value->scalar.data();
    const char* end = begin + value->scalar.size();
    const auto conversion = std::from_chars(begin, end, parsed);
    if (conversion.ec != std::errc{} || conversion.ptr != end ||
        parsed > 65535U) {
        error = "integer field out of range: " + std::string(key);
        return false;
    }
    result = static_cast<std::uint16_t>(parsed);
    return true;
}

bool decode_tags(const Json& object,
                 std::vector<std::string>& tags,
                 std::string& error) {
    const Json* value = member(object, "tags");
    if (value == nullptr || value->kind != Json::Kind::Array) {
        error = "missing or invalid tags array";
        return false;
    }
    for (const Json& item : value->array) {
        if (item.kind != Json::Kind::String) {
            error = "tag entries must be strings";
            return false;
        }
        tags.push_back(item.scalar);
    }
    return true;
}

bool decode_attributes(
    const Json& object,
    std::map<std::string, std::string, std::less<>>& attributes,
    std::string& error) {
    const Json* value = member(object, "attributes");
    if (value == nullptr || value->kind != Json::Kind::Object) {
        error = "missing or invalid attributes object";
        return false;
    }
    for (const auto& [key, item] : value->object) {
        if (item.kind != Json::Kind::String) {
            error = "attribute values must be strings";
            return false;
        }
        attributes.emplace(key, item.scalar);
    }
    return true;
}

template <class Record>
bool decode_record(const Json& value, Record& record, std::string& error) {
    if (value.kind != Json::Kind::Object ||
        !string_member(value, "id", record.id, error) ||
        !string_member(value, "name", record.name, error) ||
        !string_member(value, "protocol", record.protocol, error) ||
        !string_member(value, "endpoint", record.endpoint, error) ||
        !uint_member(value, "universe", record.universe, error) ||
        !decode_tags(value, record.tags, error) ||
        !decode_attributes(value, record.attributes, error)) {
        return false;
    }
    if (!validate_record(record, error)) {
        return false;
    }
    normalize_tags(record);
    return true;
}

void encode_record(std::string& out, const Node& record) {
    out += "{\"id\":";
    append_json_string(out, record.id);
    out += ",\"name\":";
    append_json_string(out, record.name);
    out += ",\"protocol\":";
    append_json_string(out, record.protocol);
    out += ",\"endpoint\":";
    append_json_string(out, record.endpoint);
    out += ",\"universe\":";
    out += std::to_string(record.universe);
    out += ",\"tags\":";
    std::vector<std::string> tags = record.tags;
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
    out.push_back('[');
    for (std::size_t index = 0; index < tags.size(); ++index) {
        if (index != 0) {
            out.push_back(',');
        }
        append_json_string(out, tags[index]);
    }
    out += "],\"attributes\":{";
    bool first = true;
    for (const auto& [key, value] : record.attributes) {
        if (!first) {
            out.push_back(',');
        }
        first = false;
        append_json_string(out, key);
        out.push_back(':');
        append_json_string(out, value);
    }
    out += "}}";
}

void encode_record(std::string& out, const NodeTemplate& record) {
    out += "{\"id\":";
    append_json_string(out, record.id);
    out += ",\"name\":";
    append_json_string(out, record.name);
    out += ",\"protocol\":";
    append_json_string(out, record.protocol);
    out += ",\"endpoint\":";
    append_json_string(out, record.endpoint);
    out += ",\"universe\":";
    out += std::to_string(record.universe);
    out += ",\"tags\":";
    std::vector<std::string> tags = record.tags;
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
    out.push_back('[');
    for (std::size_t index = 0; index < tags.size(); ++index) {
        if (index != 0) {
            out.push_back(',');
        }
        append_json_string(out, tags[index]);
    }
    out += "],\"attributes\":{";
    bool first = true;
    for (const auto& [key, value] : record.attributes) {
        if (!first) {
            out.push_back(',');
        }
        first = false;
        append_json_string(out, key);
        out.push_back(':');
        append_json_string(out, value);
    }
    out += "}}";
}

}  // namespace

std::vector<NodeTemplate> built_in_templates() {
    return {
        {"artnet-listener", "Art-Net listener", "art-net", "", 0,
         {"lighting", "listen-only"}, {}},
        {"sacn-listener", "sACN listener", "sacn", "", 0,
         {"lighting", "listen-only"}, {}},
        {"rdm-observer", "RDM observer", "rdm", "", 0,
         {"lighting", "listen-only"}, {}},
    };
}

EncodeResult encode_profile(const Profile& profile) {
    std::string error;
    if (!validate_profile(profile, error)) {
        return {{}, std::move(error)};
    }

    std::string out;
    out += "{\"schema\":1,\"name\":";
    append_json_string(out, profile.name);
    out += ",\"nodes\":[";
    bool first = true;
    for (const auto& [key, node] : profile.nodes) {
        (void)key;
        if (!first) {
            out.push_back(',');
        }
        first = false;
        encode_record(out, node);
    }
    out += "],\"templates\":[";
    first = true;
    for (const auto& [key, node_template] : profile.templates) {
        (void)key;
        if (!first) {
            out.push_back(',');
        }
        first = false;
        encode_record(out, node_template);
    }
    out += "]}";
    return {std::move(out), {}};
}

DecodeResult decode_profile(std::string_view json) {
    Json root;
    JsonParser parser(json);
    if (!parser.parse(root)) {
        return {std::nullopt, parser.error()};
    }
    if (root.kind != Json::Kind::Object) {
        return {std::nullopt, "profile root must be an object"};
    }

    std::uint16_t schema = 0;
    std::string error;
    if (!uint_member(root, "schema", schema, error)) {
        return {std::nullopt, std::move(error)};
    }
    if (schema != 1) {
        return {std::nullopt, "unsupported profile schema"};
    }

    Profile profile;
    if (!string_member(root, "name", profile.name, error)) {
        return {std::nullopt, std::move(error)};
    }

    const Json* nodes = member(root, "nodes");
    const Json* templates = member(root, "templates");
    if (nodes == nullptr || nodes->kind != Json::Kind::Array ||
        templates == nullptr || templates->kind != Json::Kind::Array) {
        return {std::nullopt, "profile nodes and templates must be arrays"};
    }

    for (const Json& item : nodes->array) {
        Node node;
        if (!decode_record(item, node, error)) {
            return {std::nullopt, std::move(error)};
        }
        const std::string key = node.id;
        if (!profile.nodes.emplace(key, std::move(node)).second) {
            return {std::nullopt, "duplicate node id"};
        }
    }
    for (const Json& item : templates->array) {
        NodeTemplate node_template;
        if (!decode_record(item, node_template, error)) {
            return {std::nullopt, std::move(error)};
        }
        const std::string key = node_template.id;
        if (!profile.templates.emplace(key, std::move(node_template)).second) {
            return {std::nullopt, "duplicate template id"};
        }
    }

    if (!validate_profile(profile, error)) {
        return {std::nullopt, std::move(error)};
    }
    return {std::move(profile), {}};
}

const Node* Registry::find_node(std::string_view id) const noexcept {
    const auto found = profile_.nodes.find(id);
    return found == profile_.nodes.end() ? nullptr : &found->second;
}

Status Registry::replace(Profile profile) {
    std::string error;
    if (!validate_profile(profile, error)) {
        return Status::failure(std::move(error));
    }
    for (auto& [key, node] : profile.nodes) {
        (void)key;
        normalize_tags(node);
    }
    for (auto& [key, node_template] : profile.templates) {
        (void)key;
        normalize_tags(node_template);
    }
    profile_ = std::move(profile);
    return {};
}

Status Registry::upsert_node(Node node) {
    std::string error;
    if (!validate_record(node, error)) {
        return Status::failure(std::move(error));
    }
    normalize_tags(node);
    const std::string key = node.id;
    profile_.nodes.insert_or_assign(key, std::move(node));
    return {};
}

bool Registry::erase_node(std::string_view id) {
    return profile_.nodes.erase(std::string(id)) != 0;
}

Status Registry::upsert_template(NodeTemplate node_template) {
    std::string error;
    if (!validate_record(node_template, error)) {
        return Status::failure(std::move(error));
    }
    normalize_tags(node_template);
    const std::string key = node_template.id;
    profile_.templates.insert_or_assign(key, std::move(node_template));
    return {};
}

Status Registry::install_builtin_templates() {
    Profile candidate = profile_;
    for (auto node_template : built_in_templates()) {
        std::string error;
        if (!validate_record(node_template, error)) {
            return Status::failure(std::move(error));
        }
        normalize_tags(node_template);
        const std::string key = node_template.id;
        candidate.templates.insert_or_assign(key, std::move(node_template));
    }
    profile_ = std::move(candidate);
    return {};
}

Status Registry::apply_template(std::string_view template_id,
                                std::string node_id,
                                std::string name,
                                std::string endpoint) {
    const auto found = profile_.templates.find(template_id);
    if (found == profile_.templates.end()) {
        return Status::failure("template not found");
    }
    const NodeTemplate& source = found->second;
    Node node;
    node.id = std::move(node_id);
    node.name = name.empty() ? source.name : std::move(name);
    node.protocol = source.protocol;
    node.endpoint = endpoint.empty() ? source.endpoint : std::move(endpoint);
    node.universe = source.universe;
    node.tags = source.tags;
    node.attributes = source.attributes;
    return upsert_node(std::move(node));
}

std::vector<Node> Registry::search(const Filter& filter) const {
    const std::string needle = fold_case(filter.text);
    const std::string wanted_protocol = fold_case(filter.protocol);

    const auto matches_text = [&](const Node& node) {
        if (needle.empty()) {
            return true;
        }
        if (contains_folded(node.id, needle) ||
            contains_folded(node.name, needle) ||
            contains_folded(node.protocol, needle) ||
            contains_folded(node.endpoint, needle)) {
            return true;
        }
        for (const auto& tag : node.tags) {
            if (contains_folded(tag, needle)) {
                return true;
            }
        }
        for (const auto& [key, value] : node.attributes) {
            if (contains_folded(key, needle) || contains_folded(value, needle)) {
                return true;
            }
        }
        return false;
    };

    std::vector<const Node*> matches;
    for (const auto& [id, node] : profile_.nodes) {
        (void)id;
        if (!matches_text(node)) {
            continue;
        }
        if (!wanted_protocol.empty() &&
            fold_case(node.protocol) != wanted_protocol) {
            continue;
        }
        if (filter.universe && node.universe != *filter.universe) {
            continue;
        }
        bool has_all_tags = true;
        for (const auto& required : filter.required_tags) {
            const std::string wanted = fold_case(required);
            const bool found_tag = std::any_of(
                node.tags.begin(), node.tags.end(), [&](const std::string& tag) {
                    return fold_case(tag) == wanted;
                });
            if (!found_tag) {
                has_all_tags = false;
                break;
            }
        }
        if (has_all_tags) {
            matches.push_back(&node);
        }
    }

    const auto compare_strings = [](std::string_view left,
                                    std::string_view right) {
        const std::string folded_left = fold_case(left);
        const std::string folded_right = fold_case(right);
        if (folded_left < folded_right) {
            return -1;
        }
        if (folded_left > folded_right) {
            return 1;
        }
        return 0;
    };

    std::sort(matches.begin(), matches.end(), [&](const Node* left,
                                                  const Node* right) {
        int comparison = 0;
        switch (filter.sort) {
            case SortField::Id:
                comparison = compare_strings(left->id, right->id);
                break;
            case SortField::Name:
                comparison = compare_strings(left->name, right->name);
                break;
            case SortField::Protocol:
                comparison = compare_strings(left->protocol, right->protocol);
                break;
            case SortField::Endpoint:
                comparison = compare_strings(left->endpoint, right->endpoint);
                break;
            case SortField::Universe:
                if (left->universe < right->universe) {
                    comparison = -1;
                } else if (left->universe > right->universe) {
                    comparison = 1;
                }
                break;
        }
        if (comparison == 0) {
            comparison = left->id.compare(right->id);
        }
        return filter.descending ? comparison > 0 : comparison < 0;
    });

    std::vector<Node> result;
    result.reserve(matches.size());
    for (const Node* node : matches) {
        result.push_back(*node);
    }
    return result;
}

Status Registry::import_json(std::string_view json) {
    DecodeResult decoded = decode_profile(json);
    if (!decoded.ok()) {
        return Status::failure(std::move(decoded.error));
    }
    return replace(std::move(*decoded.profile));
}

EncodeResult Registry::export_json() const {
    return encode_profile(profile_);
}

}  // namespace lumen::netdata
