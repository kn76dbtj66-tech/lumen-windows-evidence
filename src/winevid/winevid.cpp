#include "lumen/winevid/winevid.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <utility>

namespace lumen::winevid {
namespace {

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (char raw : value) {
        const auto ch = static_cast<unsigned char>(raw);
        result.push_back(static_cast<char>(std::tolower(ch)));
    }
    return result;
}

bool contains_ci(std::string_view haystack, std::string_view needle) {
    return lower_ascii(haystack).find(lower_ascii(needle)) != std::string::npos;
}

bool nonblank(std::string_view value) {
    return std::any_of(value.begin(), value.end(), [](char raw) {
        return std::isspace(static_cast<unsigned char>(raw)) == 0;
    });
}

bool valid_hash(std::string_view hash) {
    if (hash.size() != 64) {
        return false;
    }
    return std::all_of(hash.begin(), hash.end(), [](char raw) {
        return std::isxdigit(static_cast<unsigned char>(raw)) != 0;
    });
}

bool qualifying_windows_evidence(const Evidence& evidence) {
    switch (evidence.build_kind) {
    case BuildKind::mingw:
    case BuildKind::msvc:
    case BuildKind::ci:
        break;
    default:
        return false;
    }

    return lower_ascii(evidence.platform) == "windows" &&
           evidence.build_succeeded && nonblank(evidence.build_ref) &&
           evidence.run_succeeded && nonblank(evidence.run_ref) &&
           lower_ascii(evidence.artifact_format) == "pe" &&
           valid_hash(evidence.artifact_hash) && nonblank(evidence.preset) &&
           evidence.tests_total > 0 &&
           evidence.tests_passed == evidence.tests_total;
}

void append_escaped(std::string& output, std::string_view field) {
    for (char ch : field) {
        switch (ch) {
        case '\\':
            output += "\\\\";
            break;
        case '|':
            output += "\\|";
            break;
        case '\n':
            output += "\\n";
            break;
        case '\r':
            output += "\\r";
            break;
        default:
            output.push_back(ch);
            break;
        }
    }
}

void append_record(std::string& output,
                   const std::vector<std::string>& fields) {
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i != 0) {
            output.push_back('|');
        }
        append_escaped(output, fields[i]);
    }
    output.push_back('\n');
}

std::vector<std::string> evidence_fields(std::string_view feature_id,
                                         const Evidence& evidence) {
    return {"E",
            std::string(feature_id),
            std::string(to_string(evidence.build_kind)),
            evidence.platform,
            evidence.build_succeeded ? "1" : "0",
            evidence.build_ref,
            evidence.run_succeeded ? "1" : "0",
            evidence.run_ref,
            evidence.artifact_format,
            evidence.artifact_hash,
            evidence.preset,
            std::to_string(evidence.tests_passed),
            std::to_string(evidence.tests_total)};
}

std::string encoded_record(const std::vector<std::string>& fields) {
    std::string result;
    append_record(result, fields);
    return result;
}

bool split_record(std::string_view line, std::vector<std::string>& fields) {
    fields.clear();
    std::string field;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (ch == '|') {
            fields.push_back(std::move(field));
            field.clear();
            continue;
        }
        if (ch != '\\') {
            field.push_back(ch);
            continue;
        }
        if (++i >= line.size()) {
            return false;
        }
        switch (line[i]) {
        case '\\':
            field.push_back('\\');
            break;
        case '|':
            field.push_back('|');
            break;
        case 'n':
            field.push_back('\n');
            break;
        case 'r':
            field.push_back('\r');
            break;
        default:
            return false;
        }
    }
    fields.push_back(std::move(field));
    return true;
}

bool parse_status(std::string_view value, Status& status) {
    if (value == "PLANNED") {
        status = Status::planned;
    } else if (value == "PARTIAL") {
        status = Status::partial;
    } else if (value == "IMPLEMENTED") {
        status = Status::implemented;
    } else if (value == "VERIFIED") {
        status = Status::verified;
    } else if (value == "BLOCKED") {
        status = Status::blocked;
    } else if (value == "MISSING") {
        status = Status::missing;
    } else {
        return false;
    }
    return true;
}

bool parse_build_kind(std::string_view value, BuildKind& kind) {
    if (value == "mingw") {
        kind = BuildKind::mingw;
    } else if (value == "msvc") {
        kind = BuildKind::msvc;
    } else if (value == "ci") {
        kind = BuildKind::ci;
    } else {
        return false;
    }
    return true;
}

bool parse_bool(std::string_view value, bool& result) {
    if (value == "0") {
        result = false;
    } else if (value == "1") {
        result = true;
    } else {
        return false;
    }
    return true;
}

bool parse_size(std::string_view value, std::size_t& result) {
    if (value.empty()) {
        return false;
    }
    const auto parsed =
        std::from_chars(value.data(), value.data() + value.size(), result);
    return parsed.ec == std::errc{} &&
           parsed.ptr == value.data() + value.size();
}

std::string sort_value(const Feature& feature, SortKey key) {
    switch (key) {
    case SortKey::id:
        return lower_ascii(feature.id);
    case SortKey::name:
        return lower_ascii(feature.name);
    case SortKey::status:
        return std::string(to_string(feature.status));
    case SortKey::platform:
        return lower_ascii(feature.platform);
    case SortKey::preset:
        return lower_ascii(feature.preset);
    }
    return lower_ascii(feature.id);
}

} // namespace

std::string_view to_string(Status value) noexcept {
    switch (value) {
    case Status::planned:
        return "PLANNED";
    case Status::partial:
        return "PARTIAL";
    case Status::implemented:
        return "IMPLEMENTED";
    case Status::verified:
        return "VERIFIED";
    case Status::blocked:
        return "BLOCKED";
    case Status::missing:
        return "MISSING";
    }
    return "MISSING";
}

std::string_view to_string(BuildKind value) noexcept {
    switch (value) {
    case BuildKind::mingw:
        return "mingw";
    case BuildKind::msvc:
        return "msvc";
    case BuildKind::ci:
        return "ci";
    }
    return "ci";
}

bool Registry::upsert_feature(Feature feature) {
    if (feature.id.empty()) {
        return false;
    }
    const std::string key = feature.id;
    features_.insert_or_assign(key, std::move(feature));
    return true;
}

bool Registry::erase_feature(std::string_view id) {
    return features_.erase(std::string(id)) != 0;
}

Feature* Registry::find_feature(std::string_view id) noexcept {
    const auto found = features_.find(id);
    return found == features_.end() ? nullptr : &found->second;
}

const Feature* Registry::find_feature(std::string_view id) const noexcept {
    const auto found = features_.find(id);
    return found == features_.end() ? nullptr : &found->second;
}

bool Registry::add_evidence(std::string_view id, Evidence evidence) {
    Feature* feature = find_feature(id);
    if (feature == nullptr ||
        std::find(feature->evidence.begin(), feature->evidence.end(), evidence) !=
            feature->evidence.end()) {
        return false;
    }
    feature->evidence.push_back(std::move(evidence));
    return true;
}

bool Registry::upsert_preset(Preset preset) {
    if (preset.name.empty()) {
        return false;
    }
    const std::string key = preset.name;
    presets_.insert_or_assign(key, std::move(preset));
    return true;
}

bool Registry::upsert_template(FeatureTemplate feature_template) {
    if (feature_template.name.empty()) {
        return false;
    }
    const std::string key = feature_template.name;
    templates_.insert_or_assign(key, std::move(feature_template));
    return true;
}

bool Registry::apply_preset(std::string_view feature_id,
                            std::string_view preset_name) {
    Feature* feature = find_feature(feature_id);
    if (feature == nullptr || presets_.find(preset_name) == presets_.end()) {
        return false;
    }
    feature->preset = std::string(preset_name);
    return true;
}

bool Registry::apply_template(std::string id, std::string template_name,
                              std::string feature_name) {
    const auto found = templates_.find(template_name);
    if (id.empty() || found == templates_.end() ||
        features_.find(id) != features_.end()) {
        return false;
    }

    const FeatureTemplate& source = found->second;
    Feature feature;
    feature.id = std::move(id);
    feature.name = feature_name.empty() ? feature.id : std::move(feature_name);
    feature.summary = source.summary;
    feature.preset = source.preset;
    feature.tags = source.tags;
    return upsert_feature(std::move(feature));
}

std::vector<Feature> Registry::search(const Query& query) const {
    std::vector<Feature> result;
    const std::string text = lower_ascii(query.text);
    const std::string platform = lower_ascii(query.platform);
    const std::string preset = lower_ascii(query.preset);
    const std::string tag = lower_ascii(query.tag);

    for (const auto& [id, feature] : features_) {
        (void)id;
        if (query.status.has_value() && feature.status != *query.status) {
            continue;
        }
        if (!platform.empty() &&
            lower_ascii(feature.platform) != platform) {
            continue;
        }
        if (!preset.empty() && lower_ascii(feature.preset) != preset) {
            continue;
        }
        if (!tag.empty() &&
            std::none_of(feature.tags.begin(), feature.tags.end(),
                         [&tag](const std::string& value) {
                             return lower_ascii(value) == tag;
                         })) {
            continue;
        }

        if (!text.empty()) {
            bool matches = contains_ci(feature.id, text) ||
                           contains_ci(feature.name, text) ||
                           contains_ci(feature.summary, text) ||
                           contains_ci(feature.platform, text) ||
                           contains_ci(feature.preset, text);
            if (!matches) {
                matches = std::any_of(
                    feature.tags.begin(), feature.tags.end(),
                    [&text](const std::string& value) {
                        return contains_ci(value, text);
                    });
            }
            if (!matches) {
                continue;
            }
        }
        result.push_back(feature);
    }

    std::sort(result.begin(), result.end(),
              [&query](const Feature& left, const Feature& right) {
                  const std::string left_value = sort_value(left, query.sort);
                  const std::string right_value = sort_value(right, query.sort);
                  if (left_value != right_value) {
                      return query.descending ? left_value > right_value
                                              : left_value < right_value;
                  }
                  return left.id < right.id;
              });
    return result;
}

void Registry::merge(const Registry& incoming) {
    for (const auto& [name, preset] : incoming.presets_) {
        presets_.insert_or_assign(name, preset);
    }
    for (const auto& [name, feature_template] : incoming.templates_) {
        templates_.insert_or_assign(name, feature_template);
    }

    for (const auto& [id, incoming_feature] : incoming.features_) {
        auto [position, inserted] = features_.try_emplace(id, incoming_feature);
        if (inserted) {
            continue;
        }

        Feature& current = position->second;
        current.name = incoming_feature.name;
        current.summary = incoming_feature.summary;
        current.status = incoming_feature.status;
        current.platform = incoming_feature.platform;
        current.preset = incoming_feature.preset;
        current.tags.insert(incoming_feature.tags.begin(),
                            incoming_feature.tags.end());
        for (const Evidence& evidence : incoming_feature.evidence) {
            if (std::find(current.evidence.begin(), current.evidence.end(),
                          evidence) == current.evidence.end()) {
                current.evidence.push_back(evidence);
            }
        }
    }
}

GateResult evaluate_windows_gate(const Feature& feature) {
    GateResult result;
    const bool source_status =
        feature.status == Status::implemented ||
        (feature.status == Status::verified &&
         lower_ascii(feature.platform) == "linux");
    if (!source_status) {
        result.reasons.emplace_back(
            "feature must be IMPLEMENTED or VERIFIED on linux");
        return result;
    }

    for (std::size_t i = 0; i < feature.evidence.size(); ++i) {
        if (qualifying_windows_evidence(feature.evidence[i])) {
            result.eligible = true;
            result.evidence_index = i;
            return result;
        }
    }
    result.reasons.emplace_back(
        "no complete Windows build and run evidence");
    return result;
}

GateResult Registry::convert_to_windows(std::string_view id) {
    Feature* feature = find_feature(id);
    if (feature == nullptr) {
        GateResult result;
        result.reasons.emplace_back("feature not found");
        return result;
    }

    GateResult result = evaluate_windows_gate(*feature);
    if (result.eligible) {
        feature->status = Status::verified;
        feature->platform = "windows";
    }
    return result;
}

const FeatureMap& Registry::features() const noexcept {
    return features_;
}

const PresetMap& Registry::presets() const noexcept {
    return presets_;
}

const TemplateMap& Registry::templates() const noexcept {
    return templates_;
}

std::string encode(const Registry& registry) {
    std::string output = "WINEVID/1\n";

    for (const auto& [name, preset] : registry.presets_) {
        append_record(output,
                      {"P", name, std::string(to_string(preset.build_kind)),
                       preset.platform, std::to_string(preset.expected_tests)});
    }

    for (const auto& [name, feature_template] : registry.templates_) {
        append_record(output, {"M", name, feature_template.summary,
                               feature_template.preset});
        for (const std::string& tag : feature_template.tags) {
            append_record(output, {"MT", name, tag});
        }
    }

    for (const auto& [id, feature] : registry.features_) {
        append_record(output,
                      {"F", id, feature.name,
                       std::string(to_string(feature.status)), feature.platform,
                       feature.preset, feature.summary});
        for (const std::string& tag : feature.tags) {
            append_record(output, {"T", id, tag});
        }

        std::vector<std::string> evidence_records;
        evidence_records.reserve(feature.evidence.size());
        for (const Evidence& evidence : feature.evidence) {
            evidence_records.push_back(
                encoded_record(evidence_fields(id, evidence)));
        }
        std::sort(evidence_records.begin(), evidence_records.end());
        for (const std::string& record : evidence_records) {
            output += record;
        }
    }
    return output;
}

bool decode(std::string_view text, Registry& registry, std::string* error) {
    auto fail = [error](std::string message) {
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    };

    if (text.empty()) {
        return fail("empty registry");
    }

    Registry decoded;
    std::vector<std::string> fields;
    bool header_seen = false;
    std::size_t line_number = 0;
    std::size_t position = 0;

    while (position < text.size()) {
        const std::size_t end = text.find('\n', position);
        std::string_view line =
            end == std::string_view::npos
                ? text.substr(position)
                : text.substr(position, end - position);
        position = end == std::string_view::npos ? text.size() : end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        ++line_number;

        if (!header_seen) {
            if (line != "WINEVID/1") {
                return fail("invalid registry header");
            }
            header_seen = true;
            continue;
        }
        if (line.empty() || !split_record(line, fields)) {
            return fail("invalid record at line " +
                        std::to_string(line_number));
        }

        const std::string& type = fields[0];
        if (type == "P") {
            BuildKind kind{};
            std::size_t expected_tests = 0;
            if (fields.size() != 5 || fields[1].empty() ||
                !parse_build_kind(fields[2], kind) ||
                !parse_size(fields[4], expected_tests) ||
                decoded.presets_.find(fields[1]) != decoded.presets_.end()) {
                return fail("invalid preset at line " +
                            std::to_string(line_number));
            }
            decoded.presets_.emplace(
                fields[1],
                Preset{fields[1], kind, fields[3], expected_tests});
        } else if (type == "M") {
            if (fields.size() != 4 || fields[1].empty() ||
                decoded.templates_.find(fields[1]) !=
                    decoded.templates_.end()) {
                return fail("invalid template at line " +
                            std::to_string(line_number));
            }
            decoded.templates_.emplace(
                fields[1],
                FeatureTemplate{fields[1], fields[2], fields[3], {}});
        } else if (type == "MT") {
            if (fields.size() != 3) {
                return fail("invalid template tag at line " +
                            std::to_string(line_number));
            }
            const auto found = decoded.templates_.find(fields[1]);
            if (found == decoded.templates_.end() ||
                !found->second.tags.insert(fields[2]).second) {
                return fail("orphan or duplicate template tag at line " +
                            std::to_string(line_number));
            }
        } else if (type == "F") {
            Status status{};
            if (fields.size() != 7 || fields[1].empty() ||
                !parse_status(fields[3], status) ||
                decoded.features_.find(fields[1]) != decoded.features_.end()) {
                return fail("invalid feature at line " +
                            std::to_string(line_number));
            }
            Feature feature;
            feature.id = fields[1];
            feature.name = fields[2];
            feature.status = status;
            feature.platform = fields[4];
            feature.preset = fields[5];
            feature.summary = fields[6];
            decoded.features_.emplace(feature.id, std::move(feature));
        } else if (type == "T") {
            if (fields.size() != 3) {
                return fail("invalid feature tag at line " +
                            std::to_string(line_number));
            }
            const auto found = decoded.features_.find(fields[1]);
            if (found == decoded.features_.end() ||
                !found->second.tags.insert(fields[2]).second) {
                return fail("orphan or duplicate feature tag at line " +
                            std::to_string(line_number));
            }
        } else if (type == "E") {
            Evidence evidence;
            bool build_succeeded = false;
            bool run_succeeded = false;
            if (fields.size() != 13 ||
                !parse_build_kind(fields[2], evidence.build_kind) ||
                !parse_bool(fields[4], build_succeeded) ||
                !parse_bool(fields[6], run_succeeded) ||
                !parse_size(fields[11], evidence.tests_passed) ||
                !parse_size(fields[12], evidence.tests_total)) {
                return fail("invalid evidence at line " +
                            std::to_string(line_number));
            }
            const auto found = decoded.features_.find(fields[1]);
            if (found == decoded.features_.end()) {
                return fail("orphan evidence at line " +
                            std::to_string(line_number));
            }
            evidence.platform = fields[3];
            evidence.build_succeeded = build_succeeded;
            evidence.build_ref = fields[5];
            evidence.run_succeeded = run_succeeded;
            evidence.run_ref = fields[7];
            evidence.artifact_format = fields[8];
            evidence.artifact_hash = fields[9];
            evidence.preset = fields[10];
            evidence.tests_passed = evidence.tests_passed;
            evidence.tests_total = evidence.tests_total;
            found->second.evidence.push_back(std::move(evidence));
        } else {
            return fail("unknown record at line " +
                        std::to_string(line_number));
        }
    }

    if (!header_seen) {
        return fail("invalid registry header");
    }
    registry = std::move(decoded);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::string Registry::export_text() const {
    return encode(*this);
}

bool Registry::import_text(std::string_view text, std::string* error) {
    return decode(text, *this, error);
}

} // namespace lumen::winevid
