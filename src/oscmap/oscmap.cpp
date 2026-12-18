#include "lumen/oscmap/oscmap.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::oscmap {
namespace {

constexpr std::size_t kMaxPatternLength = 1024;
constexpr std::size_t kMaxAddressLength = 4096;
constexpr std::size_t kMaxAlternatives = 128;
constexpr std::size_t kMaxMappings = 100000;
constexpr std::size_t kFieldCount = 14;

Status success() {
    return {true, {}};
}

Status failure(std::string message) {
    return {false, std::move(message)};
}

bool valid_address(std::string_view address) {
    if (address.empty() || address.size() > kMaxAddressLength ||
        address.front() != '/') {
        return false;
    }
    for (const unsigned char c : address) {
        if (c < 0x20 || c == 0x7f) {
            return false;
        }
    }
    return true;
}

bool parse_class(std::string_view pattern, std::size_t start,
                 std::size_t& next, std::array<bool, 256>* characters,
                 bool* negated) {
    if (start >= pattern.size() || pattern[start] != '[') {
        return false;
    }

    std::size_t close = start + 1;
    while (close < pattern.size()) {
        if (pattern[close] == '\\') {
            if (close + 1 >= pattern.size()) {
                return false;
            }
            close += 2;
        } else if (pattern[close] == ']') {
            break;
        } else {
            ++close;
        }
    }
    if (close >= pattern.size() || close == start + 1) {
        return false;
    }

    std::size_t pos = start + 1;
    bool invert = false;
    if (pos < close && (pattern[pos] == '!' || pattern[pos] == '^')) {
        invert = true;
        ++pos;
    }
    if (pos == close) {
        return false;
    }

    if (characters != nullptr) {
        characters->fill(false);
    }

    const auto read_character = [&](std::size_t& cursor,
                                    unsigned char& value,
                                    bool& escaped) -> bool {
        if (cursor >= close) {
            return false;
        }
        escaped = pattern[cursor] == '\\';
        if (escaped) {
            ++cursor;
            if (cursor >= close) {
                return false;
            }
        }
        value = static_cast<unsigned char>(pattern[cursor]);
        ++cursor;
        return true;
    };

    while (pos < close) {
        unsigned char first = 0;
        bool first_escaped = false;
        if (!read_character(pos, first, first_escaped)) {
            return false;
        }

        if (pos < close && pattern[pos] == '-' && pos + 1 < close) {
            ++pos;
            unsigned char last = 0;
            bool last_escaped = false;
            if (!read_character(pos, last, last_escaped) || first > last) {
                return false;
            }
            (void)first_escaped;
            (void)last_escaped;
            if (characters != nullptr) {
                for (unsigned int c = first; c <= last; ++c) {
                    (*characters)[c] = true;
                }
            }
        } else if (characters != nullptr) {
            (*characters)[first] = true;
        }
    }

    if (characters != nullptr) {
        // A slash is always a path separator, including in a negated class.
        (*characters)[static_cast<unsigned char>('/') ] = false;
    }
    if (negated != nullptr) {
        *negated = invert;
    }
    next = close + 1;
    return true;
}

bool validate_glob(std::string_view pattern) {
    std::size_t pos = 0;
    while (pos < pattern.size()) {
        const char c = pattern[pos];
        if (c == '\\') {
            if (pos + 1 >= pattern.size()) {
                return false;
            }
            pos += 2;
        } else if (c == '[') {
            std::size_t next = 0;
            if (!parse_class(pattern, pos, next, nullptr, nullptr)) {
                return false;
            }
            pos = next;
        } else if (c == ']' || c == '{' || c == '}') {
            return false;
        } else {
            ++pos;
        }
    }
    return true;
}

bool expand_pattern(std::string_view pattern, std::vector<std::string>& output,
                    std::size_t depth = 0) {
    if (depth > 16) {
        return false;
    }

    std::size_t open = std::string_view::npos;
    std::size_t pos = 0;
    while (pos < pattern.size()) {
        if (pattern[pos] == '\\') {
            if (pos + 1 >= pattern.size()) {
                return false;
            }
            pos += 2;
        } else if (pattern[pos] == '[') {
            std::size_t next = 0;
            if (!parse_class(pattern, pos, next, nullptr, nullptr)) {
                return false;
            }
            pos = next;
        } else if (pattern[pos] == ']') {
            return false;
        } else if (pattern[pos] == '}') {
            return false;
        } else if (pattern[pos] == '{') {
            open = pos;
            break;
        } else {
            ++pos;
        }
    }

    if (open == std::string_view::npos) {
        if (!validate_glob(pattern) || output.size() >= kMaxAlternatives) {
            return false;
        }
        output.emplace_back(pattern);
        return true;
    }

    std::size_t close = std::string_view::npos;
    std::vector<std::size_t> commas;
    std::size_t level = 1;
    pos = open + 1;
    while (pos < pattern.size()) {
        if (pattern[pos] == '\\') {
            if (pos + 1 >= pattern.size()) {
                return false;
            }
            pos += 2;
        } else if (pattern[pos] == '[') {
            std::size_t next = 0;
            if (!parse_class(pattern, pos, next, nullptr, nullptr)) {
                return false;
            }
            pos = next;
        } else if (pattern[pos] == '{') {
            ++level;
            ++pos;
        } else if (pattern[pos] == '}') {
            --level;
            if (level == 0) {
                close = pos;
                break;
            }
            ++pos;
        } else {
            if (pattern[pos] == ',' && level == 1) {
                commas.push_back(pos);
            }
            ++pos;
        }
    }

    if (close == std::string_view::npos || commas.empty()) {
        return false;
    }

    const std::string_view prefix = pattern.substr(0, open);
    const std::string_view suffix = pattern.substr(close + 1);
    std::size_t option_start = open + 1;
    commas.push_back(close);
    for (const std::size_t comma : commas) {
        std::string expanded;
        expanded.reserve(pattern.size());
        expanded.append(prefix);
        expanded.append(pattern.substr(option_start, comma - option_start));
        expanded.append(suffix);
        if (!expand_pattern(expanded, output, depth + 1)) {
            return false;
        }
        option_start = comma + 1;
    }
    return true;
}

bool match_glob(std::string_view pattern, std::string_view address) {
    const std::size_t width = address.size() + 1;
    std::vector<std::int8_t> memo((pattern.size() + 1) * width, -1);

    std::function<bool(std::size_t, std::size_t)> visit =
        [&](std::size_t pi, std::size_t ai) -> bool {
        const std::size_t key = pi * width + ai;
        if (memo[key] != -1) {
            return memo[key] != 0;
        }

        bool matched = false;
        if (pi == pattern.size()) {
            matched = ai == address.size();
        } else if (pattern[pi] == '*') {
            std::size_t end = ai;
            for (;;) {
                if (visit(pi + 1, end)) {
                    matched = true;
                    break;
                }
                if (end >= address.size() || address[end] == '/') {
                    break;
                }
                ++end;
            }
        } else if (pattern[pi] == '?') {
            matched = ai < address.size() && address[ai] != '/' &&
                      visit(pi + 1, ai + 1);
        } else if (pattern[pi] == '[') {
            std::array<bool, 256> characters{};
            bool negated = false;
            std::size_t next = 0;
            if (ai < address.size() &&
                parse_class(pattern, pi, next, &characters, &negated)) {
                const auto c = static_cast<unsigned char>(address[ai]);
                const bool in_class = characters[c];
                matched = address[ai] != '/' &&
                          (negated ? !in_class : in_class) &&
                          visit(next, ai + 1);
            }
        } else if (pattern[pi] == '\\') {
            matched = pi + 1 < pattern.size() && ai < address.size() &&
                      pattern[pi + 1] == address[ai] &&
                      visit(pi + 2, ai + 1);
        } else {
            matched = ai < address.size() && pattern[pi] == address[ai] &&
                      visit(pi + 1, ai + 1);
        }

        memo[key] = static_cast<std::int8_t>(matched ? 1 : 0);
        return matched;
    };

    return visit(0, 0);
}

bool valid_curve(Curve curve) {
    return curve == Curve::linear || curve == Curve::smoothstep ||
           curve == Curve::exponential;
}

bool valid_action(ActionKind kind) {
    return kind == ActionKind::fader || kind == ActionKind::go ||
           kind == ActionKind::blackout || kind == ActionKind::preset;
}

bool valid_mapping(const Mapping& mapping, std::string& error) {
    if (mapping.id.empty()) {
        error = "mapping id must not be empty";
        return false;
    }
    if (!valid_action(mapping.action.kind) || mapping.action.target.empty()) {
        error = "mapping action or target is invalid";
        return false;
    }
    if (mapping.action.kind == ActionKind::fader &&
        !mapping.argument_index.has_value()) {
        error = "fader mappings require an argument index";
        return false;
    }
    if (mapping.argument_index.has_value() &&
        *mapping.argument_index > 1000000) {
        error = "argument index is too large";
        return false;
    }
    if (!valid_curve(mapping.scale.curve) ||
        !std::isfinite(mapping.scale.input_min) ||
        !std::isfinite(mapping.scale.input_max) ||
        !std::isfinite(mapping.scale.output_min) ||
        !std::isfinite(mapping.scale.output_max) ||
        !std::isfinite(mapping.scale.exponent) ||
        mapping.scale.input_min == mapping.scale.input_max ||
        mapping.scale.exponent <= 0.0) {
        error = "value scale is invalid";
        return false;
    }
    if (!expand_pattern(mapping.address_pattern, *new std::vector<std::string>())) {
        // Kept below as a normal local to avoid accepting malformed patterns.
        error = "address pattern is invalid";
        return false;
    }
    return true;
}

std::optional<double> atom_number(const OscAtom& atom) {
    if (const auto* value = std::get_if<std::int32_t>(&atom)) {
        return static_cast<double>(*value);
    }
    if (const auto* value = std::get_if<float>(&atom)) {
        const double converted = static_cast<double>(*value);
        if (std::isfinite(converted)) {
            return converted;
        }
        return std::nullopt;
    }
    if (const auto* value = std::get_if<bool>(&atom)) {
        return *value ? 1.0 : 0.0;
    }
    return std::nullopt;
}

std::string_view action_name(ActionKind kind) {
    switch (kind) {
    case ActionKind::fader: return "fader";
    case ActionKind::go: return "go";
    case ActionKind::blackout: return "blackout";
    case ActionKind::preset: return "preset";
    }
    return {};
}

std::optional<ActionKind> parse_action(std::string_view name) {
    if (name == "fader") return ActionKind::fader;
    if (name == "go") return ActionKind::go;
    if (name == "blackout") return ActionKind::blackout;
    if (name == "preset") return ActionKind::preset;
    return std::nullopt;
}

std::string_view curve_name(Curve curve) {
    switch (curve) {
    case Curve::linear: return "linear";
    case Curve::smoothstep: return "smoothstep";
    case Curve::exponential: return "exponential";
    }
    return {};
}

std::optional<Curve> parse_curve(std::string_view name) {
    if (name == "linear") return Curve::linear;
    if (name == "smoothstep") return Curve::smoothstep;
    if (name == "exponential") return Curve::exponential;
    return std::nullopt;
}

std::string format_double(double value) {
    std::array<char, 128> buffer{};
    const auto result = std::to_chars(
        buffer.data(), buffer.data() + buffer.size(), value,
        std::chars_format::general, std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer.data(), result.ptr);
}

bool parse_size(std::string_view text, std::size_t& value) {
    if (text.empty()) {
        return false;
    }
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

bool parse_u32(std::string_view text, std::uint32_t& value) {
    if (text.empty()) {
        return false;
    }
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

bool parse_double(std::string_view text, double& value) {
    if (text.empty()) {
        return false;
    }
    const auto result = std::from_chars(
        text.data(), text.data() + text.size(), value, std::chars_format::general);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
           std::isfinite(value);
}

void write_field(std::string& output, std::string_view field) {
    output += std::to_string(field.size());
    output.push_back('\n');
    output.append(field);
    output.push_back('\n');
}

bool read_field(std::string_view input, std::size_t& pos,
                std::string_view& field) {
    if (pos > input.size()) {
        return false;
    }
    const std::size_t line_end = input.find('\n', pos);
    if (line_end == std::string_view::npos) {
        return false;
    }

    std::size_t length = 0;
    if (!parse_size(input.substr(pos, line_end - pos), length)) {
        return false;
    }
    pos = line_end + 1;
    if (length > input.size() - pos || pos + length >= input.size() ||
        input[pos + length] != '\n') {
        return false;
    }
    field = input.substr(pos, length);
    pos += length + 1;
    return true;
}

std::string escaped_address(std::string_view address) {
    std::string pattern;
    pattern.reserve(address.size() * 2);
    for (const char c : address) {
        if (c == '\\' || c == '*' || c == '?' || c == '[' || c == ']' ||
            c == '{' || c == '}') {
            pattern.push_back('\\');
        }
        pattern.push_back(c);
    }
    return pattern;
}

} // namespace

bool address_matches(std::string_view pattern, std::string_view address) {
    if (!valid_address(pattern) || !valid_address(address) ||
        pattern.size() > kMaxPatternLength) {
        return false;
    }

    std::vector<std::string> alternatives;
    if (!expand_pattern(pattern, alternatives)) {
        return false;
    }
    for (const auto& alternative : alternatives) {
        if (match_glob(alternative, address)) {
            return true;
        }
    }
    return false;
}

std::optional<double> scale_value(const ValueScale& scale,
                                  double value) noexcept {
    if (!std::isfinite(value) || !valid_curve(scale.curve) ||
        !std::isfinite(scale.input_min) || !std::isfinite(scale.input_max) ||
        !std::isfinite(scale.output_min) || !std::isfinite(scale.output_max) ||
        !std::isfinite(scale.exponent) || scale.input_min == scale.input_max ||
        scale.exponent <= 0.0) {
        return std::nullopt;
    }

    double normalized = (value - scale.input_min) /
                        (scale.input_max - scale.input_min);
    if (scale.clamp) {
        normalized = std::clamp(normalized, 0.0, 1.0);
    }

    switch (scale.curve) {
    case Curve::linear:
        break;
    case Curve::smoothstep:
        normalized = normalized * normalized * (3.0 - 2.0 * normalized);
        break;
    case Curve::exponential:
        normalized = std::copysign(std::pow(std::abs(normalized), scale.exponent),
                                   normalized);
        break;
    }

    const double result = scale.output_min +
                          normalized * (scale.output_max - scale.output_min);
    if (!std::isfinite(result)) {
        return std::nullopt;
    }
    return result;
}

Status MappingTable::add(Mapping mapping) {
    std::string error;
    if (!valid_mapping(mapping, error)) {
        return failure(std::move(error));
    }
    if (!valid_address(mapping.address_pattern)) {
        return failure("address pattern must start with '/' and contain no controls");
    }
    for (const auto& existing : mappings_) {
        if (existing.id == mapping.id) {
            return failure("mapping id already exists");
        }
    }
    mappings_.push_back(std::move(mapping));
    return success();
}

Status MappingTable::remove(std::string_view id) {
    const auto found = std::find_if(
        mappings_.begin(), mappings_.end(),
        [id](const Mapping& mapping) { return mapping.id == id; });
    if (found == mappings_.end()) {
        return failure("mapping id was not found");
    }
    mappings_.erase(found);
    return success();
}

DispatchResult MappingTable::process(const OscMessage& message) const {
    DispatchResult result;
    if (!valid_address(message.address)) {
        result.valid_message = false;
        result.error = "message address is invalid";
        return result;
    }

    std::vector<const Mapping*> matched;
    for (const auto& mapping : mappings_) {
        if (mapping.enabled &&
            address_matches(mapping.address_pattern, message.address)) {
            matched.push_back(&mapping);
        }
    }

    if (matched.size() > 1) {
        for (const Mapping* mapping : matched) {
            result.conflicts.push_back(mapping->id);
        }
        std::sort(result.conflicts.begin(), result.conflicts.end());
        return result;
    }
    if (matched.empty()) {
        return result;
    }

    const Mapping& mapping = *matched.front();
    double value = 1.0;
    if (mapping.argument_index.has_value()) {
        const std::size_t index = *mapping.argument_index;
        if (index >= message.arguments.size()) {
            result.rejected.push_back(mapping.id);
            return result;
        }
        const auto numeric = atom_number(message.arguments[index]);
        if (!numeric.has_value()) {
            result.rejected.push_back(mapping.id);
            return result;
        }
        const auto scaled = scale_value(mapping.scale, *numeric);
        if (!scaled.has_value()) {
            result.rejected.push_back(mapping.id);
            return result;
        }
        value = *scaled;
    }

    result.actions.push_back({mapping.id, mapping.action, value});
    return result;
}

std::vector<Conflict> MappingTable::find_conflicts() const {
    std::vector<Conflict> conflicts;
    for (std::size_t i = 0; i < mappings_.size(); ++i) {
        if (!mappings_[i].enabled) {
            continue;
        }
        for (std::size_t j = i + 1; j < mappings_.size(); ++j) {
            if (mappings_[j].enabled &&
                mappings_[i].address_pattern == mappings_[j].address_pattern) {
                std::string first = mappings_[i].id;
                std::string second = mappings_[j].id;
                if (second < first) {
                    std::swap(first, second);
                }
                conflicts.push_back({std::move(first), std::move(second)});
            }
        }
    }
    std::sort(conflicts.begin(), conflicts.end(),
              [](const Conflict& a, const Conflict& b) {
                  if (a.first_id != b.first_id) {
                      return a.first_id < b.first_id;
                  }
                  return a.second_id < b.second_id;
              });
    return conflicts;
}

Status MappingTable::begin_learn(Mapping mapping_template) {
    if (learning_.has_value()) {
        return failure("learn mode is already active");
    }
    mapping_template.address_pattern = "/";
    std::string error;
    if (!valid_mapping(mapping_template, error)) {
        return failure(std::move(error));
    }
    for (const auto& existing : mappings_) {
        if (existing.id == mapping_template.id) {
            return failure("mapping id already exists");
        }
    }
    mapping_template.address_pattern.clear();
    learning_ = std::move(mapping_template);
    return success();
}

Status MappingTable::learn_next(const OscMessage& message) {
    if (!learning_.has_value()) {
        return failure("learn mode is not active");
    }
    if (!valid_address(message.address)) {
        return failure("message address is invalid");
    }

    Mapping learned = *learning_;
    learned.address_pattern = escaped_address(message.address);
    const Status result = add(std::move(learned));
    if (result.ok) {
        learning_.reset();
    }
    return result;
}

void MappingTable::cancel_learn() noexcept {
    learning_.reset();
}

std::string MappingTable::encode() const {
    std::vector<const Mapping*> ordered;
    ordered.reserve(mappings_.size());
    for (const auto& mapping : mappings_) {
        ordered.push_back(&mapping);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const Mapping* a, const Mapping* b) {
                  return a->id < b->id;
              });

    std::string output = "LUMEN_OSCMAP/1\n";
    output += std::to_string(ordered.size());
    output.push_back('\n');
    for (const Mapping* mapping : ordered) {
        const std::array<std::string, kFieldCount> fields{
            mapping->id,
            mapping->address_pattern,
            std::string(action_name(mapping->action.kind)),
            mapping->action.target,
            std::to_string(mapping->action.index),
            mapping->argument_index.has_value()
                ? std::to_string(*mapping->argument_index)
                : "-",
            format_double(mapping->scale.input_min),
            format_double(mapping->scale.input_max),
            format_double(mapping->scale.output_min),
            format_double(mapping->scale.output_max),
            std::string(curve_name(mapping->scale.curve)),
            format_double(mapping->scale.exponent),
            mapping->scale.clamp ? "1" : "0",
            mapping->enabled ? "1" : "0"};
        for (const auto& field : fields) {
            write_field(output, field);
        }
    }
    return output;
}

Status MappingTable::decode(std::string_view data, MappingTable& output) {
    constexpr std::string_view header = "LUMEN_OSCMAP/1\n";
    if (!data.starts_with(header)) {
        return failure("mapping data has an unknown header");
    }

    std::size_t pos = header.size();
    const std::size_t count_end = data.find('\n', pos);
    if (count_end == std::string_view::npos) {
        return failure("mapping count is missing");
    }
    std::size_t count = 0;
    if (!parse_size(data.substr(pos, count_end - pos), count) ||
        count > kMaxMappings) {
        return failure("mapping count is invalid");
    }
    pos = count_end + 1;

    MappingTable decoded;
    for (std::size_t i = 0; i < count; ++i) {
        std::array<std::string_view, kFieldCount> fields{};
        for (auto& field : fields) {
            if (!read_field(data, pos, field)) {
                return failure("mapping data is truncated or malformed");
            }
        }

        Mapping mapping;
        mapping.id = std::string(fields[0]);
        mapping.address_pattern = std::string(fields[1]);

        const auto kind = parse_action(fields[2]);
        const auto curve = parse_curve(fields[10]);
        if (!kind.has_value() || !curve.has_value() ||
            !parse_u32(fields[4], mapping.action.index) ||
            !parse_double(fields[6], mapping.scale.input_min) ||
            !parse_double(fields[7], mapping.scale.input_max) ||
            !parse_double(fields[8], mapping.scale.output_min) ||
            !parse_double(fields[9], mapping.scale.output_max) ||
            !parse_double(fields[11], mapping.scale.exponent)) {
            return failure("mapping contains an invalid enum or number");
        }

        mapping.action.kind = *kind;
        mapping.action.target = std::string(fields[3]);
        mapping.scale.curve = *curve;
        if (fields[5] == "-") {
            mapping.argument_index.reset();
        } else {
            std::size_t argument_index = 0;
            if (!parse_size(fields[5], argument_index)) {
                return failure("mapping argument index is invalid");
            }
            mapping.argument_index = argument_index;
        }

        if (fields[12] == "1") {
            mapping.scale.clamp = true;
        } else if (fields[12] == "0") {
            mapping.scale.clamp = false;
        } else {
            return failure("mapping clamp flag is invalid");
        }
        if (fields[13] == "1") {
            mapping.enabled = true;
        } else if (fields[13] == "0") {
            mapping.enabled = false;
        } else {
            return failure("mapping enabled flag is invalid");
        }

        const Status added = decoded.add(std::move(mapping));
        if (!added.ok) {
            return failure("invalid mapping: " + added.error);
        }
    }

    if (pos != data.size()) {
        return failure("mapping data has trailing bytes");
    }
    output = std::move(decoded);
    return success();
}

} // namespace lumen::oscmap
