#include "lumen/netdata/netdata.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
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
    if (!profile.node_order.empty()) {
        if (profile.node_order.size() != profile.nodes.size()) {
            error = "node order must be a permutation of node ids";
            return false;
        }
        std::unordered_set<std::string_view> seen;
        seen.reserve(profile.node_order.size() * 2);
        for (const auto& id : profile.node_order) {
            if (!seen.insert(id).second) {
                error = "node order has duplicate ids";
                return false;
            }
        }
        for (const auto& id : profile.node_order) {
            if (profile.nodes.find(id) == profile.nodes.end()) {
                error = "node order references unknown node";
                return false;
            }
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
    if (needle.empty()) return true;
    if (needle.size() > value.size()) return false;
    for (std::size_t at = 0; at + needle.size() <= value.size(); ++at) {
        bool match = true;
        for (std::size_t i = 0; i < needle.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(value[at + i])) !=
                needle[i]) { match = false; break; }
        }
        if (match) return true;
    }
    return false;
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

bool optional_bool_member(const Json& object, std::string_view key,
                          bool& result, std::string& error) {
    const Json* value = member(object, key);
    if (value == nullptr) return true;  // schema 1: default meta
    if (value->kind != Json::Kind::Boolean) {
        error = "invalid boolean field: " + std::string(key);
        return false;
    }
    result = value->scalar == "true";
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
        !decode_attributes(value, record.attributes, error) ||
        !optional_bool_member(value, "locked", record.locked, error) ||
        !optional_bool_member(value, "favorite", record.favorite,
                              error)) {
        return false;
    }
    if (const Json* note = member(value, "note")) {
        if (note->kind != Json::Kind::String) {
            error = "invalid string field: note";
            return false;
        }
        record.note = note->scalar;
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
    out += "},\"locked\":";
    out += record.locked ? "true" : "false";
    out += ",\"favorite\":";
    out += record.favorite ? "true" : "false";
    out += ",\"note\":";
    append_json_string(out, record.note);
    out += "}";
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
    out += "},\"locked\":";
    out += record.locked ? "true" : "false";
    out += ",\"favorite\":";
    out += record.favorite ? "true" : "false";
    out += ",\"note\":";
    append_json_string(out, record.note);
    out += "}";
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
    out += "{\"schema\":2,\"listenOnly\":true,\"txOff\":true,\"name\":";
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
    out += "],\"order\":[";
    first = true;
    const std::vector<std::string>& order = profile.node_order;
    for (const auto& id : order) {
        if (!first) out.push_back(',');
        first = false;
        append_json_string(out, id);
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
    if (schema != 1 && schema != 2) {
        return {std::nullopt, "unsupported profile schema"};
    }
    // Output blocked by construction: a payload claiming
    // transmit/output (listenOnly or txOff not true) is refused.
    for (const char* key : {"listenOnly", "txOff"}) {
        if (const Json* flag = member(root, key)) {
            if (flag->kind != Json::Kind::Boolean ||
                flag->scalar != "true") {
                return {std::nullopt,
                        "listen-only/TX OFF required: output blocked"};
            }
        }
    }
    if (const Json* tx = member(root, "transmit")) {
        if (tx->kind != Json::Kind::Boolean || tx->scalar != "false") {
            return {std::nullopt,
                    "listen-only/TX OFF required: output blocked"};
        }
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

    if (const Json* order = member(root, "order")) {
        if (order->kind != Json::Kind::Array) {
            return {std::nullopt, "profile order must be an array"};
        }
        for (const Json& item : order->array) {
            if (item.kind != Json::Kind::String) {
                return {std::nullopt, "order entries must be strings"};
            }
            profile.node_order.push_back(item.scalar);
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
    const auto existing = profile_.nodes.find(node.id);
    if (existing != profile_.nodes.end() && existing->second.locked &&
        !(existing->second == node)) {
        return Status::failure("node is locked: unlock it first");
    }
    const bool is_new = existing == profile_.nodes.end();
    const std::string key = node.id;
    profile_.nodes.insert_or_assign(key, std::move(node));
    if (is_new && !profile_.node_order.empty())
        profile_.node_order.push_back(key);
    return {};
}

bool Registry::erase_node(std::string_view id) {
    const auto found = profile_.nodes.find(id);
    if (found == profile_.nodes.end() || found->second.locked)
        return false;
    profile_.nodes.erase(found);
    auto& order = profile_.node_order;
    order.erase(std::remove(order.begin(), order.end(),
                            std::string(id)), order.end());
    return true;
}

Status Registry::upsert_template(NodeTemplate node_template) {
    std::string error;
    if (!validate_record(node_template, error)) {
        return Status::failure(std::move(error));
    }
    normalize_tags(node_template);
    const auto existing = profile_.templates.find(node_template.id);
    if (existing != profile_.templates.end() &&
        existing->second.locked &&
        !(existing->second == node_template)) {
        return Status::failure("template is locked: unlock it first");
    }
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
        const auto existing = candidate.templates.find(key);
        if (existing != candidate.templates.end() &&
            existing->second.locked)
            continue;  // locked template kept, never overwritten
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
    node.favorite = source.favorite;
    node.note = source.note;
    return upsert_node(std::move(node));  // locked target refused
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

    struct Decorated { const Node* node; std::string id, name,
        protocol, endpoint; std::size_t registry; };
    const std::vector<std::string> order = registry_order();
    std::map<std::string, std::size_t, std::less<>> registry_index;
    for (std::size_t i = 0; i < order.size(); ++i)
        registry_index[order[i]] = i;
    std::vector<Decorated> matches;
    for (const auto& [id, node] : profile_.nodes) {
        (void)id;
        if (filter.favorites_only && !node.favorite) continue;
        if (filter.locked_only && !node.locked) continue;
        if (!matches_text(node)) continue;
        if (!wanted_protocol.empty() &&
            fold_case(node.protocol) != wanted_protocol) continue;
        if (filter.universe && node.universe != *filter.universe)
            continue;
        bool has_all_tags = true;
        for (const auto& required : filter.required_tags) {
            const std::string wanted = fold_case(required);
            if (!std::any_of(node.tags.begin(), node.tags.end(),
                    [&](const std::string& tag) {
                        return fold_case(tag) == wanted; })) {
                has_all_tags = false; break;
            }
        }
        if (has_all_tags)
            matches.push_back({&node, fold_case(node.id),
                fold_case(node.name), fold_case(node.protocol),
                fold_case(node.endpoint),
                registry_index.count(node.id)
                    ? registry_index[node.id] : order.size()});
    }
    const auto cmp_str = [](const std::string& a,
                            const std::string& b) {
        return a < b ? -1 : (a > b ? 1 : 0); };
    std::sort(matches.begin(), matches.end(),
              [&](const Decorated& l, const Decorated& r) {
        int comparison = 0;
        switch (filter.sort) {
            case SortField::Id: comparison = cmp_str(l.id, r.id); break;
            case SortField::Name:
                comparison = cmp_str(l.name, r.name); break;
            case SortField::Protocol:
                comparison = cmp_str(l.protocol, r.protocol); break;
            case SortField::Endpoint:
                comparison = cmp_str(l.endpoint, r.endpoint); break;
            case SortField::Universe:
                comparison = l.node->universe < r.node->universe ? -1
                    : (l.node->universe > r.node->universe ? 1 : 0);
                break;
            case SortField::Registry:
                comparison = l.registry < r.registry ? -1
                    : (l.registry > r.registry ? 1 : 0);
                break;
            case SortField::Favorite:
                comparison = (l.node->favorite == r.node->favorite)
                    ? cmp_str(l.name, r.name)
                    : (l.node->favorite ? -1 : 1);
                break;
        }
        if (comparison == 0)
            comparison = l.node->id.compare(r.node->id);
        return filter.descending ? comparison > 0 : comparison < 0;
    });
    std::vector<Node> result;
    result.reserve(matches.size());
    for (const auto& match : matches) result.push_back(*match.node);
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

// ---- Depth (S24.91) -------------------------------------------------
std::vector<std::string> Registry::registry_order() const {
    if (!profile_.node_order.empty()) return profile_.node_order;
    std::vector<std::string> ids;
    for (const auto& [id, node] : profile_.nodes) {
        (void)node; ids.push_back(id);
    }
    return ids;
}
namespace {
Node* mutable_node(Profile& profile, std::string_view id) {
    const auto found = profile.nodes.find(id);
    return found == profile.nodes.end() ? nullptr : &found->second;
}
Status locked_guard(const Node& node) {
    return node.locked
        ? Status::failure("node is locked: unlock it first")
        : Status{};
}
std::string csv_escape(std::string_view value) {
    if (value.find_first_of(",\"\n\r") == std::string_view::npos)
        return std::string(value);
    std::string out = "\"";
    for (const char ch : value) {
        if (ch == '"') out += "\"\""; else out.push_back(ch);
    }
    return out + "\"";
}
std::string slug(std::string_view value) {
    std::string out;
    for (const unsigned char ch : value) {
        if (std::isalnum(ch)) out.push_back(
            static_cast<char>(std::tolower(ch)));
        else if (!out.empty() && out.back() != '-') out.push_back('-');
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "node" : out;
}
}  // namespace

Status Registry::set_locked(std::string_view id, bool value) {
    Node* node = mutable_node(profile_, id);
    if (node == nullptr) return Status::failure("node not found");
    node->locked = value;  // explicit lock/unlock reaches locked
    return {};
}
Status Registry::set_favorite(std::string_view id, bool value) {
    Node* node = mutable_node(profile_, id);
    if (node == nullptr) return Status::failure("node not found");
    if (const Status guard = locked_guard(*node); !guard) return guard;
    node->favorite = value;
    return {};
}
Status Registry::set_note(std::string_view id, std::string note) {
    Node* node = mutable_node(profile_, id);
    if (node == nullptr) return Status::failure("node not found");
    if (const Status guard = locked_guard(*node); !guard) return guard;
    node->note = std::move(note);
    return {};
}
Status Registry::set_tags(std::string_view id,
                          std::vector<std::string> tags) {
    Node* node = mutable_node(profile_, id);
    if (node == nullptr) return Status::failure("node not found");
    if (const Status guard = locked_guard(*node); !guard) return guard;
    Node candidate = *node;
    candidate.tags = std::move(tags);
    std::string error;
    if (!validate_record(candidate, error))
        return Status::failure(std::move(error));
    normalize_tags(candidate);
    *node = std::move(candidate);
    return {};
}
Status Registry::move_node(std::string_view id, std::size_t new_index) {
    const Node* node = find_node(id);
    if (node == nullptr) return Status::failure("node not found");
    if (const Status guard = locked_guard(*node); !guard) return guard;
    std::vector<std::string> order = registry_order();
    const auto at = std::find(order.begin(), order.end(), std::string(id));
    if (at == order.end()) return Status::failure("node not in order");
    if (new_index >= order.size())
        return Status::failure("move index out of range");
    const std::string moved = *at;
    order.erase(at);
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(new_index),
                 moved);
    profile_.node_order = std::move(order);
    return {};
}
Status Registry::rename_node(std::string_view id, std::string new_id) {
    Node* node = mutable_node(profile_, id);
    if (node == nullptr) return Status::failure("node not found");
    if (const Status guard = locked_guard(*node); !guard) return guard;
    if (new_id.empty()) return Status::failure("new id must be non-empty");
    if (new_id == id) return {};
    if (profile_.nodes.count(new_id) != 0)
        return Status::failure("node id already exists");
    Node renamed = *node;
    renamed.id = new_id;
    profile_.nodes.erase(std::string(id));
    profile_.nodes.emplace(new_id, std::move(renamed));
    for (auto& entry : profile_.node_order)
        if (entry == id) entry = new_id;
    return {};
}
Status Registry::duplicate_node(std::string_view id, std::string new_id) {
    const Node* node = find_node(id);
    if (node == nullptr) return Status::failure("node not found");
    if (new_id.empty()) return Status::failure("new id must be non-empty");
    if (profile_.nodes.count(new_id) != 0)
        return Status::failure("node id already exists");
    Node copy = *node;  // locked source may be copied; copy unlocked
    copy.id = std::move(new_id);
    copy.name += " copy";
    copy.locked = false;
    return upsert_node(std::move(copy));
}
bool Registry::erase_template(std::string_view id) {
    const auto found = profile_.templates.find(id);
    if (found == profile_.templates.end() || found->second.locked)
        return false;
    profile_.templates.erase(found);
    return true;
}
Status Registry::rename_template(std::string_view id,
                                 std::string new_name) {
    const auto found = profile_.templates.find(id);
    if (found == profile_.templates.end())
        return Status::failure("template not found");
    if (found->second.locked)
        return Status::failure("template is locked: unlock it first");
    if (new_name.empty())
        return Status::failure("template name must be non-empty");
    found->second.name = std::move(new_name);
    return {};
}
Status Registry::add_template_from_node(std::string template_id,
                                        std::string name,
                                        std::string_view node_id) {
    const Node* node = find_node(node_id);
    if (node == nullptr) return Status::failure("node not found");
    if (profile_.templates.count(template_id) != 0)
        return Status::failure("template id already exists");
    NodeTemplate created;
    created.id = std::move(template_id);
    created.name = name.empty() ? node->name : std::move(name);
    created.protocol = node->protocol;
    created.endpoint = node->endpoint;
    created.universe = node->universe;
    created.tags = node->tags;
    created.attributes = node->attributes;
    created.favorite = node->favorite;
    created.note = node->note;
    return upsert_template(std::move(created));
}
BatchResult Registry::batch_nodes(const std::vector<std::string>& ids,
                                  std::string_view op,
                                  std::string_view value_text,
                                  int value_int, std::string* error) {
    BatchResult result;
    const auto fail = [&](std::string message) {
        if (error != nullptr) *error = std::move(message);
        return result;
    };
    const bool known = op == "delete" || op == "add-tag" ||
        op == "remove-tag" || op == "prefix-name" ||
        op == "favorite" || op == "lock" || op == "set-universe" ||
        op == "set-protocol";
    if (!known) return fail("unknown batch op");
    if ((op == "add-tag" || op == "remove-tag" ||
         op == "prefix-name" || op == "set-protocol") &&
        value_text.empty())
        return fail("batch value must be non-empty");
    if (op == "set-universe" && (value_int < 0 || value_int > 65535))
        return fail("batch universe out of range 0..65535");
    result.valid = true;
    std::vector<std::string> unique_ids;
    for (const auto& id : ids)
        if (std::find(unique_ids.begin(), unique_ids.end(), id) ==
            unique_ids.end())
            unique_ids.push_back(id);
    for (const auto& id : unique_ids) {
        Node* node = mutable_node(profile_, id);
        if (node == nullptr) { ++result.missing; continue; }
        if (node->locked && op != "lock") { ++result.locked; continue; }
        bool changed = true;
        if (op == "delete") {
            profile_.nodes.erase(id);
            auto& order = profile_.node_order;
            order.erase(std::remove(order.begin(), order.end(), id),
                        order.end());
        } else if (op == "add-tag") {
            if (std::find(node->tags.begin(), node->tags.end(),
                          value_text) != node->tags.end())
                changed = false;
            else { node->tags.emplace_back(value_text);
                   normalize_tags(*node); }
        } else if (op == "remove-tag") {
            const auto at = std::find(node->tags.begin(), node->tags.end(),
                                      value_text);
            if (at == node->tags.end()) changed = false;
            else node->tags.erase(at);
        } else if (op == "prefix-name") {
            if (node->name.rfind(value_text, 0) == 0) changed = false;
            else node->name = std::string(value_text) + node->name;
        } else if (op == "favorite") {
            changed = node->favorite != (value_int != 0);
            node->favorite = value_int != 0;
        } else if (op == "lock") {
            changed = node->locked != (value_int != 0);
            node->locked = value_int != 0;
        } else if (op == "set-universe") {
            changed = node->universe !=
                      static_cast<std::uint16_t>(value_int);
            node->universe = static_cast<std::uint16_t>(value_int);
        } else {  // set-protocol
            changed = node->protocol != value_text;
            node->protocol = std::string(value_text);
        }
        if (changed) ++result.changed; else ++result.skipped;
    }
    return result;
}
NetStats Registry::stats() const {
    NetStats out;
    out.nodes = profile_.nodes.size();
    out.templates = profile_.templates.size();
    std::unordered_map<std::string, std::size_t> names, endpoints;
    std::unordered_set<std::uint16_t> universes;
    std::unordered_set<std::string> protocols;
    for (const auto& [id, node] : profile_.nodes) {
        (void)id;
        if (node.locked) ++out.locked;
        if (node.favorite) ++out.favorites;
        universes.insert(node.universe);
        const std::string protocol = fold_case(node.protocol);
        protocols.insert(protocol);
        ++names[fold_case(node.name)];
        if (!node.endpoint.empty())
            ++endpoints[protocol + "|" + fold_case(node.endpoint) +
                        "|" + std::to_string(node.universe)];
        if (node.tags.empty())
            out.diagnostics.push_back("untagged node: " + node.id);
        if (node.endpoint.empty())
            out.diagnostics.push_back(
                "no endpoint recorded (listen-only model): " + node.id);
    }
    for (const auto& [name, count] : names)
        if (count > 1)
            out.diagnostics.push_back("duplicate node name: " + name);
    for (const auto& [key, count] : endpoints)
        if (count > 1)
            out.diagnostics.push_back(
                "endpoint/protocol/universe collision: " + key);
    out.universes = universes.size();
    out.protocols = protocols.size();
    out.issue_count = out.diagnostics.size();
    return out;
}
std::size_t Registry::favorite_tag_hits(
        const std::vector<std::string>& tags) const {
    std::size_t hits = 0;
    for (const auto& [id, node] : profile_.nodes) {
        (void)id;
        if (!node.favorite) continue;
        for (const auto& tag : tags)
            if (std::find(node.tags.begin(), node.tags.end(), tag) !=
                node.tags.end())
                ++hits;
    }
    return hits;
}
std::optional<std::string> Registry::report(int format,
                                            std::string* error) const {
    if (format < 0 || format > 2) {
        if (error != nullptr) *error = "report format out of range";
        return std::nullopt;
    }
    const NetStats summary = stats();
    std::string out;
    if (format == 1) {
        out = "id,name,protocol,endpoint,universe,tags,locked,"
              "favorite,note\n";
        for (const auto& id : registry_order()) {
            const Node& node = profile_.nodes.at(id);
            std::string tags;
            for (const auto& tag : node.tags) {
                if (!tags.empty()) tags += ";";
                tags += tag;
            }
            out += csv_escape(node.id) + "," + csv_escape(node.name) +
                "," + csv_escape(node.protocol) + "," +
                csv_escape(node.endpoint) + "," +
                std::to_string(node.universe) + "," + csv_escape(tags) +
                "," + (node.locked ? "1" : "0") + "," +
                (node.favorite ? "1" : "0") + "," +
                csv_escape(node.note) + "\n";
        }
        return out;
    }
    out += format == 2 ? "# LUMEN netdata report\n\n"
                       : "LUMEN netdata report\n";
    out += "Profile: " + profile_.name + " | nodes " +
        std::to_string(summary.nodes) + " | templates " +
        std::to_string(summary.templates) + " | universes " +
        std::to_string(summary.universes) + " | protocols " +
        std::to_string(summary.protocols) +
        " | listen-only, no socket, no discovery, output blocked,"
        " TX OFF\n";
    for (const auto& id : registry_order()) {
        const Node& node = profile_.nodes.at(id);
        out += (format == 2 ? "- " : "") + node.id + " | " + node.name +
            " | " + node.protocol + " | U" +
            std::to_string(node.universe) + " | " +
            (node.endpoint.empty() ? std::string("(no endpoint)")
                                   : node.endpoint) +
            (node.locked ? " | locked" : "") +
            (node.favorite ? " | favorite" : "") + "\n";
    }
    for (const auto& issue : summary.diagnostics)
        out += "diagnostic: " + issue + "\n";
    return out;
}
Status Registry::import_policy(std::string_view json,
                               ImportPolicy policy,
                               ImportResult* result) {
    ImportResult counts;
    DecodeResult decoded = decode_profile(json);
    if (!decoded.ok()) {
        if (result != nullptr) *result = counts;
        return Status::failure(std::move(decoded.error));
    }
    Profile candidate = profile_;
    if (candidate.node_order.empty() && !candidate.nodes.empty())
        candidate.node_order = registry_order();
    const auto unique_id = [](const auto& map, std::string base) {
        std::string id = base;
        for (int suffix = 2; map.count(id) != 0; ++suffix)
            id = base + "-" + std::to_string(suffix);
        return id;
    };
    for (auto& [id, node] : decoded.profile->nodes) {
        const auto existing = candidate.nodes.find(id);
        if (existing == candidate.nodes.end()) {
            candidate.node_order.push_back(id);
            candidate.nodes.emplace(id, std::move(node));
            ++counts.added;
        } else if (policy == ImportPolicy::Reject) {
            if (result != nullptr) *result = counts;
            return Status::failure("import rejected: node id exists: " +
                                   id);
        } else if (policy == ImportPolicy::SkipExisting) {
            ++counts.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->second.locked) ++counts.skipped;
            else { existing->second = std::move(node);
                   ++counts.replaced; }
        } else {
            Node renamed = std::move(node);
            renamed.id = unique_id(candidate.nodes, id);
            candidate.node_order.push_back(renamed.id);
            candidate.nodes.emplace(renamed.id, std::move(renamed));
            ++counts.renamed;
        }
    }
    for (auto& [id, node_template] : decoded.profile->templates) {
        const auto existing = candidate.templates.find(id);
        if (existing == candidate.templates.end()) {
            candidate.templates.emplace(id, std::move(node_template));
            ++counts.added;
        } else if (policy == ImportPolicy::Reject) {
            if (result != nullptr) *result = counts;
            return Status::failure(
                "import rejected: template id exists: " + id);
        } else if (policy == ImportPolicy::SkipExisting) {
            ++counts.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->second.locked) ++counts.skipped;
            else { existing->second = std::move(node_template);
                   ++counts.replaced; }
        } else {
            NodeTemplate renamed = std::move(node_template);
            renamed.id = unique_id(candidate.templates, id);
            candidate.templates.emplace(renamed.id, std::move(renamed));
            ++counts.renamed;
        }
    }
    std::string error;
    if (!validate_profile(candidate, error)) {
        if (result != nullptr) *result = counts;
        return Status::failure(std::move(error));
    }
    counts.valid = true;
    if (result != nullptr) *result = counts;
    profile_ = std::move(candidate);
    return {};
}
std::string node_signature(const Node& node) {
    std::string out = fold_case(node.protocol) + "|" +
                      std::to_string(node.universe) + "|";
    std::vector<std::string> tags = node.tags;
    std::sort(tags.begin(), tags.end());
    for (const auto& tag : tags) out += tag + ",";
    return out;
}
NodeProposal propose_node(const Profile& profile,
                          const NodeRequest& request,
                          const TeachFeedback& teach) {
    NodeProposal proposal;
    const std::string purpose = fold_case(request.purpose);
    std::string protocol = "art-net";
    bool recognized = true;
    if (purpose.find("sacn") != std::string::npos ||
        purpose.find("e1.31") != std::string::npos ||
        purpose.find("foh") != std::string::npos ||
        purpose.find("house") != std::string::npos ||
        purpose.find("backup") != std::string::npos)
        protocol = "sacn";
    else if (purpose.find("rdm") != std::string::npos) protocol = "rdm";
    else if (purpose.find("osc") != std::string::npos) protocol = "osc";
    else if (purpose.find("midi") != std::string::npos)
        protocol = "midi";
    else if (purpose.find("art") == std::string::npos &&
             purpose.find("stage") == std::string::npos &&
             purpose.find("laser") == std::string::npos &&
             purpose.find("custom") == std::string::npos)
        recognized = false;
    Node node;
    node.protocol = protocol;
    node.universe = request.universe;
    node.tags = request.tags;
    node.tags.push_back("listen-only");
    if (!purpose.empty()) node.tags.push_back(slug(purpose));
    normalize_tags(node);
    node.favorite = request.favorite;
    node.note = "AI proposal: endpoint empty, nothing discovered";
    const std::string base = slug(request.purpose.empty()
        ? protocol : request.purpose) + "-listener";
    node.id = base;
    for (int suffix = 2; profile.nodes.count(node.id) != 0; ++suffix)
        node.id = base + "-" + std::to_string(suffix);
    node.name = (request.purpose.empty() ? protocol : request.purpose) +
                " listener (AI)";
    // Teach: a rejected signature is excluded; variant shifts universe.
    for (int shift = 0; shift < 8; ++shift) {
        if (std::find(teach.rejected_signatures.begin(),
                      teach.rejected_signatures.end(),
                      node_signature(node)) ==
            teach.rejected_signatures.end())
            break;
        node.universe = static_cast<std::uint16_t>(node.universe + 1);
        if (shift == 0) node.name += " variant";
    }
    std::size_t fav_hits = 0;
    for (const auto& [id, existing] : profile.nodes) {
        (void)id;
        if (!existing.favorite) continue;
        for (const auto& tag : request.tags)
            if (std::find(existing.tags.begin(), existing.tags.end(),
                          tag) != existing.tags.end())
                ++fav_hits;
    }
    bool collision = false, shared_universe = false;
    for (const auto& [id, existing] : profile.nodes) {
        (void)id;
        if (existing.universe == node.universe) {
            shared_universe = true;
            if (fold_case(existing.protocol) == protocol)
                collision = true;
        }
    }
    const int purpose_score = recognized ? 50 : 20;
    const int tag_score = static_cast<int>(
        std::min<std::size_t>(fav_hits * 10, 30));
    const int universe_score = collision ? 0 : (shared_universe ? 10 : 20);
    proposal.score = purpose_score + tag_score + universe_score;
    proposal.node = node;
    proposal.valid = true;
    proposal.rationale = "purpose '" + request.purpose + "' -> " +
        protocol + " U" + std::to_string(node.universe) +
        " listen-only registry data";
    proposal.explain = "inputs purpose=" + request.purpose +
        " universe=" + std::to_string(request.universe) +
        " | score purpose " + std::to_string(purpose_score) +
        " + favorite-tags " + std::to_string(tag_score) +
        " + universe-fit " + std::to_string(universe_score) +
        " = " + std::to_string(proposal.score) +
        " | teach accepted " + std::to_string(teach.accepted) +
        " rejected " + std::to_string(teach.rejected) +
        " edited " + std::to_string(teach.edited) +
        " | safety: endpoint empty, no socket, no discovery,"
        " output blocked, TX OFF";
    return proposal;
}
std::string preview_node(const Profile& profile, const Node& node) {
    std::string error;
    if (!validate_record(node, error))
        return "invalid: " + error + " | output blocked, TX OFF";
    std::string verdict = "valid listen-only node data";
    const auto existing = profile.nodes.find(node.id);
    if (existing != profile.nodes.end())
        verdict = existing->second.locked
            ? "duplicate id, existing node locked (apply refused)"
            : "duplicate id (apply refused, rename first)";
    bool collision = false;
    for (const auto& [id, other] : profile.nodes) {
        if (id != node.id && other.universe == node.universe &&
            fold_case(other.protocol) == fold_case(node.protocol) &&
            !node.endpoint.empty() &&
            fold_case(other.endpoint) == fold_case(node.endpoint))
            collision = true;
    }
    return verdict + " | " + node.protocol + " U" +
        std::to_string(node.universe) + " | endpoint " +
        (node.endpoint.empty() ? std::string("(empty, undiscovered)")
                               : node.endpoint) +
        (collision ? " | endpoint collision warning" : "") +
        " | no socket, no discovery, output blocked, TX OFF";
}

}  // namespace lumen::netdata
