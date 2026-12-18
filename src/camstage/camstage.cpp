#include "lumen/camstage/camstage.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <locale>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace lumen::camstage {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMinCoverage = 0.75;
constexpr double kMinConfidence = 0.70;

bool valid_fov(double value) {
    return std::isfinite(value) && value > 0.0 && value < 179.0;
}

bool valid_view(View view) {
    return view == View::side || view == View::inside;
}

bool valid_kind(ElementKind kind) {
    return kind == ElementKind::truss || kind == ElementKind::fixture;
}

bool valid(const CaptureSession& session) {
    if (session.id.empty()) {
        return false;
    }

    std::set<std::string, std::less<>> shot_ids;
    for (const Shot& shot : session.shots) {
        if (shot.id.empty() || !shot_ids.insert(shot.id).second ||
            !valid_view(shot.view) || !std::isfinite(shot.reference_pixels) ||
            shot.reference_pixels <= 0.0 ||
            !std::isfinite(shot.reference_size_m) ||
            shot.reference_size_m <= 0.0 ||
            !valid_fov(shot.horizontal_fov_degrees) ||
            !std::isfinite(shot.coverage) || shot.coverage < 0.0 ||
            shot.coverage > 1.0) {
            return false;
        }
    }

    std::set<std::string, std::less<>> element_ids;
    for (const StageElement& element : session.elements) {
        if (element.id.empty() || !element_ids.insert(element.id).second ||
            !valid_kind(element.kind) || !std::isfinite(element.x) ||
            !std::isfinite(element.y) || !std::isfinite(element.z) ||
            !std::isfinite(element.confidence) || element.confidence < 0.0 ||
            element.confidence > 1.0) {
            return false;
        }
        if ((element.override_x && !std::isfinite(*element.override_x)) ||
            (element.override_y && !std::isfinite(*element.override_y)) ||
            (element.override_z && !std::isfinite(*element.override_z))) {
            return false;
        }
        if (std::any_of(element.tags.begin(), element.tags.end(),
                        [](const std::string& tag) { return tag.empty(); })) {
            return false;
        }
    }
    return true;
}

void normalize_tags(std::vector<std::string>& tags) {
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
}

void canonicalize(CaptureSession& session) {
    std::sort(session.shots.begin(), session.shots.end(),
              [](const Shot& a, const Shot& b) { return a.id < b.id; });
    std::sort(session.elements.begin(), session.elements.end(),
              [](const StageElement& a, const StageElement& b) {
                  return a.id < b.id;
              });
    for (StageElement& element : session.elements) {
        normalize_tags(element.tags);
    }
}

std::string number(double value) {
    std::array<char, 64> buffer{};
    const auto result =
        std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                      std::chars_format::general, 17);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer.data(), result.ptr);
}

bool parse_number(std::string_view text, double& value) {
    if (text.empty()) {
        return false;
    }
    const auto result = std::from_chars(text.data(), text.data() + text.size(),
                                        value, std::chars_format::general);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
           std::isfinite(value);
}

bool parse_optional_number(std::string_view text,
                           std::optional<double>& value) {
    if (text.empty()) {
        value.reset();
        return true;
    }
    double parsed = 0.0;
    if (!parse_number(text, parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

std::string escape_field(std::string_view text) {
    std::string result;
    for (char ch : text) {
        if (ch == '\\') {
            result += "\\\\";
        } else if (ch == '|') {
            result += "\\|";
        } else if (ch == '\n') {
            result += "\\n";
        } else if (ch == '\r') {
            result += "\\r";
        } else {
            result += ch;
        }
    }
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
        } else if (ch == '\\') {
            if (++i >= line.size()) {
                return false;
            }
            switch (line[i]) {
                case '\\': field += '\\'; break;
                case '|': field += '|'; break;
                case 'n': field += '\n'; break;
                case 'r': field += '\r'; break;
                default: return false;
            }
        } else {
            field += ch;
        }
    }
    fields.push_back(std::move(field));
    return true;
}

std::string view_name(View view) {
    return view == View::side ? "side" : "inside";
}

std::string kind_name(ElementKind kind) {
    return kind == ElementKind::truss ? "truss" : "fixture";
}

bool parse_view(std::string_view text, View& view) {
    if (text == "side") {
        view = View::side;
        return true;
    }
    if (text == "inside") {
        view = View::inside;
        return true;
    }
    return false;
}

bool parse_kind(std::string_view text, ElementKind& kind) {
    if (text == "truss") {
        kind = ElementKind::truss;
        return true;
    }
    if (text == "fixture") {
        kind = ElementKind::fixture;
        return true;
    }
    return false;
}

std::string lowercase(std::string value) {
    for (char& ch : value) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte >= 'A' && byte <= 'Z') {
            ch = static_cast<char>(byte - 'A' + 'a');
        }
    }
    return value;
}

}  // namespace

Position effective_position(const StageElement& element) {
    return {element.override_x.value_or(element.x),
            element.override_y.value_or(element.y),
            element.override_z.value_or(element.z)};
}

void set_manual_position(StageElement& element, const Position& position) {
    element.override_x = position.x;
    element.override_y = position.y;
    element.override_z = position.z;
}

void clear_manual_position(StageElement& element) {
    element.override_x.reset();
    element.override_y.reset();
    element.override_z.reset();
}

CalibrationResult evaluate_scale(double reference_pixels, double known_size_m) {
    if (!std::isfinite(reference_pixels) || reference_pixels <= 0.0 ||
        !std::isfinite(known_size_m) || known_size_m <= 0.0) {
        return {};
    }
    return {true, known_size_m / reference_pixels};
}

CalibrationResult evaluate_scale(const Shot& shot) {
    return evaluate_scale(shot.reference_pixels, shot.reference_size_m);
}

std::optional<double> focal_length_pixels(double image_width_pixels,
                                          double horizontal_fov_degrees) {
    if (!std::isfinite(image_width_pixels) || image_width_pixels <= 0.0 ||
        !valid_fov(horizontal_fov_degrees)) {
        return std::nullopt;
    }
    const double focal =
        image_width_pixels /
        (2.0 * std::tan(horizontal_fov_degrees * kPi / 360.0));
    if (!std::isfinite(focal) || focal <= 0.0) {
        return std::nullopt;
    }
    return focal;
}

Readiness assess_readiness(const CaptureSession& session) {
    Readiness result;
    bool has_side = false;
    bool has_inside = false;
    for (const Shot& shot : session.shots) {
        has_side = has_side || shot.view == View::side;
        has_inside = has_inside || shot.view == View::inside;
        if (std::isfinite(shot.coverage) && shot.coverage >= 0.0) {
            result.coverage = std::min(1.0, result.coverage + shot.coverage);
        }
        result.calibrated = result.calibrated || evaluate_scale(shot).valid;
    }
    result.enough_views =
        session.shots.size() >= 3 && has_side && has_inside;
    result.enough_coverage = result.coverage >= kMinCoverage;

    if (!session.elements.empty()) {
        double total = 0.0;
        bool confidence_values_valid = true;
        for (const StageElement& element : session.elements) {
            if (!std::isfinite(element.confidence) ||
                element.confidence < 0.0 || element.confidence > 1.0) {
                confidence_values_valid = false;
                break;
            }
            total += element.confidence;
        }
        if (confidence_values_valid) {
            result.mean_confidence =
                total / static_cast<double>(session.elements.size());
            result.enough_confidence =
                result.mean_confidence >= kMinConfidence;
        }
    }

    result.ready = result.enough_views && result.enough_coverage &&
                   result.enough_confidence && result.calibrated;
    return result;
}

std::optional<std::string> encode(const CaptureSession& session) {
    if (!valid(session)) {
        return std::nullopt;
    }

    CaptureSession canonical = session;
    canonicalize(canonical);

    std::string output = "LUMEN_CAMSTAGE_1\n";
    output += "S|" + escape_field(canonical.id) + "|" +
              escape_field(canonical.name) + "\n";
    for (const Shot& shot : canonical.shots) {
        output += "H|" + escape_field(shot.id) + "|" + view_name(shot.view) +
                  "|" + number(shot.reference_pixels) + "|" +
                  number(shot.reference_size_m) + "|" +
                  number(shot.horizontal_fov_degrees) + "|" +
                  number(shot.coverage) + "\n";
    }
    for (const StageElement& element : canonical.elements) {
        output += "E|" + escape_field(element.id) + "|" +
                  kind_name(element.kind) + "|" + number(element.x) + "|" +
                  number(element.y) + "|" + number(element.z) + "|" +
                  number(element.confidence) + "|" +
                  (element.override_x ? number(*element.override_x) : "") +
                  "|" +
                  (element.override_y ? number(*element.override_y) : "") +
                  "|" +
                  (element.override_z ? number(*element.override_z) : "") +
                  "\n";
        for (const std::string& tag : element.tags) {
            output += "T|" + escape_field(element.id) + "|" +
                      escape_field(tag) + "\n";
        }
    }
    return output;
}

std::optional<CaptureSession> decode(std::string_view text) {
    const std::size_t header_end = text.find('\n');
    if (header_end == std::string_view::npos ||
        text.substr(0, header_end) != "LUMEN_CAMSTAGE_1") {
        return std::nullopt;
    }

    CaptureSession session;
    bool has_session = false;
    std::map<std::string, Shot, std::less<>> shots;
    std::map<std::string, StageElement, std::less<>> elements;
    std::vector<std::pair<std::string, std::string>> pending_tags;

    std::size_t position = header_end + 1;
    while (position < text.size()) {
        const std::size_t line_end = text.find('\n', position);
        const std::size_t end =
            line_end == std::string_view::npos ? text.size() : line_end;
        const std::string_view line = text.substr(position, end - position);
        std::vector<std::string> fields;
        if (line.empty() || !split_record(line, fields) || fields.empty()) {
            return std::nullopt;
        }

        if (fields[0] == "S") {
            if (fields.size() != 3 || has_session || !shots.empty() ||
                !elements.empty() || !pending_tags.empty()) {
                return std::nullopt;
            }
            session.id = fields[1];
            session.name = fields[2];
            has_session = true;
        } else if (fields[0] == "H") {
            if (!has_session || fields.size() != 7) {
                return std::nullopt;
            }
            Shot shot;
            shot.id = fields[1];
            if (!parse_view(fields[2], shot.view) ||
                !parse_number(fields[3], shot.reference_pixels) ||
                !parse_number(fields[4], shot.reference_size_m) ||
                !parse_number(fields[5], shot.horizontal_fov_degrees) ||
                !parse_number(fields[6], shot.coverage) ||
                !shots.emplace(shot.id, shot).second) {
                return std::nullopt;
            }
        } else if (fields[0] == "E") {
            if (!has_session || fields.size() != 10) {
                return std::nullopt;
            }
            StageElement element;
            element.id = fields[1];
            if (!parse_kind(fields[2], element.kind) ||
                !parse_number(fields[3], element.x) ||
                !parse_number(fields[4], element.y) ||
                !parse_number(fields[5], element.z) ||
                !parse_number(fields[6], element.confidence) ||
                !parse_optional_number(fields[7], element.override_x) ||
                !parse_optional_number(fields[8], element.override_y) ||
                !parse_optional_number(fields[9], element.override_z) ||
                !elements.emplace(element.id, element).second) {
                return std::nullopt;
            }
        } else if (fields[0] == "T") {
            if (!has_session || fields.size() != 3 || fields[2].empty()) {
                return std::nullopt;
            }
            pending_tags.emplace_back(fields[1], fields[2]);
        } else {
            return std::nullopt;
        }

        if (line_end == std::string_view::npos) {
            break;
        }
        position = line_end + 1;
    }

    if (!has_session) {
        return std::nullopt;
    }
    for (const auto& [element_id, tag] : pending_tags) {
        const auto found = elements.find(element_id);
        if (found == elements.end()) {
            return std::nullopt;
        }
        found->second.tags.push_back(tag);
    }
    for (const auto& [id, shot] : shots) {
        static_cast<void>(id);
        session.shots.push_back(shot);
    }
    for (const auto& [id, element] : elements) {
        static_cast<void>(id);
        session.elements.push_back(element);
    }
    canonicalize(session);
    if (!valid(session)) {
        return std::nullopt;
    }
    return session;
}

Registry::Registry() {
    Preset blank;
    blank.name = "empty";
    presets_.emplace(blank.name, std::move(blank));
}

bool Registry::merge(CaptureSession session) {
    if (!valid(session)) {
        return false;
    }
    canonicalize(session);

    const auto found = sessions_.find(session.id);
    if (found == sessions_.end()) {
        sessions_.emplace(session.id, std::move(session));
        return true;
    }

    CaptureSession merged = found->second;
    if (!session.name.empty()) {
        merged.name = session.name;
    }
    for (const Shot& incoming : session.shots) {
        const auto shot = std::find_if(
            merged.shots.begin(), merged.shots.end(),
            [&incoming](const Shot& current) { return current.id == incoming.id; });
        if (shot == merged.shots.end()) {
            merged.shots.push_back(incoming);
        } else {
            *shot = incoming;
        }
    }
    for (const StageElement& incoming : session.elements) {
        const auto element = std::find_if(
            merged.elements.begin(), merged.elements.end(),
            [&incoming](const StageElement& current) {
                return current.id == incoming.id;
            });
        if (element == merged.elements.end()) {
            merged.elements.push_back(incoming);
        } else {
            std::vector<std::string> tags = element->tags;
            tags.insert(tags.end(), incoming.tags.begin(), incoming.tags.end());
            *element = incoming;
            element->tags = std::move(tags);
        }
    }
    canonicalize(merged);
    if (!valid(merged)) {
        return false;
    }
    found->second = std::move(merged);
    return true;
}

bool Registry::import_encoded(std::string_view text) {
    const std::optional<CaptureSession> session = decode(text);
    return session && merge(*session);
}

std::optional<std::string> Registry::export_encoded(
    std::string_view session_id) const {
    const CaptureSession* session = get(session_id);
    return session == nullptr ? std::nullopt : encode(*session);
}

const CaptureSession* Registry::get(std::string_view session_id) const {
    const auto found = sessions_.find(session_id);
    return found == sessions_.end() ? nullptr : &found->second;
}

std::vector<const CaptureSession*> Registry::search(
    const SearchQuery& query) const {
    const std::string needle = lowercase(query.text);
    std::vector<const CaptureSession*> result;

    for (const auto& [id, session] : sessions_) {
        bool text_match = needle.empty();
        const auto matches_text = [&needle](std::string_view value) {
            return lowercase(std::string(value)).find(needle) !=
                   std::string::npos;
        };
        if (!text_match) {
            text_match = matches_text(id) || matches_text(session.name);
            for (const Shot& shot : session.shots) {
                text_match = text_match || matches_text(shot.id);
            }
            for (const StageElement& element : session.elements) {
                text_match = text_match || matches_text(element.id);
                for (const std::string& tag : element.tags) {
                    text_match = text_match || matches_text(tag);
                }
            }
        }
        if (!text_match) {
            continue;
        }

        const bool view_match =
            !query.view ||
            std::any_of(session.shots.begin(), session.shots.end(),
                        [&query](const Shot& shot) {
                            return shot.view == *query.view;
                        });
        if (!view_match) {
            continue;
        }

        const bool has_element_filter = query.kind || query.min_confidence;
        const bool element_match =
            !has_element_filter ||
            std::any_of(session.elements.begin(), session.elements.end(),
                        [&query](const StageElement& element) {
                            return (!query.kind || element.kind == *query.kind) &&
                                   (!query.min_confidence ||
                                    element.confidence >=
                                        *query.min_confidence);
                        });
        if (element_match) {
            result.push_back(&session);
        }
    }

    std::sort(result.begin(), result.end(),
              [&query](const CaptureSession* a, const CaptureSession* b) {
                  if (query.sort_by == SortField::id) {
                      return query.descending ? a->id > b->id : a->id < b->id;
                  }
                  if (a->name != b->name) {
                      return query.descending ? a->name > b->name
                                              : a->name < b->name;
                  }
                  return a->id < b->id;
              });
    return result;
}

bool Registry::add_preset(Preset preset) {
    if (preset.name.empty()) {
        return false;
    }
    CaptureSession probe{"preset-check", preset.name, preset.shots,
                         preset.elements};
    if (!valid(probe)) {
        return false;
    }
    canonicalize(probe);
    preset.shots = std::move(probe.shots);
    preset.elements = std::move(probe.elements);
    presets_.insert_or_assign(preset.name, std::move(preset));
    return true;
}

std::optional<CaptureSession> Registry::apply_preset(
    std::string_view preset_name, std::string session_id,
    std::string session_name) const {
    const auto found = presets_.find(preset_name);
    if (found == presets_.end()) {
        return std::nullopt;
    }
    CaptureSession session{std::move(session_id), std::move(session_name),
                           found->second.shots, found->second.elements};
    if (!valid(session)) {
        return std::nullopt;
    }
    return session;
}

std::vector<std::string> Registry::preset_names() const {
    std::vector<std::string> names;
    names.reserve(presets_.size());
    for (const auto& [name, preset] : presets_) {
        static_cast<void>(preset);
        names.push_back(name);
    }
    return names;
}

}  // namespace lumen::camstage
