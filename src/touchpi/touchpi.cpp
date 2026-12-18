#include "lumen/touchpi/touchpi.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::touchpi {
namespace {

std::string lower(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result.push_back(static_cast<char>(std::tolower(ch)));
    }
    return result;
}

bool contains(std::string_view value, std::string_view query) {
    return lower(value).find(lower(query)) != std::string::npos;
}

std::string number(double value) {
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(),
                                      value, std::chars_format::general,
                                      17);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer.data(), result.ptr);
}

bool parse_number(std::string_view text, double& value) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(),
                                        value, std::chars_format::general);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size()
        && std::isfinite(value);
}

bool parse_bool(std::string_view text, bool& value) {
    if (text == "0") {
        value = false;
        return true;
    }
    if (text == "1") {
        value = true;
        return true;
    }
    return false;
}

std::string escaped(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char ch : value) {
        if (ch == '%' || ch == '|' || ch == '\n' || ch == '\r' || ch < 0x20) {
            result.push_back('%');
            result.push_back(hex[ch >> 4]);
            result.push_back(hex[ch & 0x0F]);
        } else {
            result.push_back(static_cast<char>(ch));
        }
    }
    return result;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

bool unescaped(std::string_view value, std::string& result) {
    result.clear();
    result.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            result.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) {
            return false;
        }
        const int high = hex_value(value[i + 1]);
        const int low_digit = hex_value(value[i + 2]);
        if (high < 0 || low_digit < 0) {
            return false;
        }
        result.push_back(static_cast<char>((high << 4) | low_digit));
        i += 2;
    }
    return true;
}

std::vector<std::string_view> fields(std::string_view line) {
    std::vector<std::string_view> result;
    std::size_t start = 0;
    for (;;) {
        const auto separator = line.find('|', start);
        if (separator == std::string_view::npos) {
            result.push_back(line.substr(start));
            return result;
        }
        result.push_back(line.substr(start, separator - start));
        start = separator + 1;
    }
}

std::string gesture_name(Gesture gesture) {
    switch (gesture) {
    case Gesture::Tap: return "tap";
    case Gesture::DoubleTap: return "double-tap";
    case Gesture::LongPress: return "long-press";
    case Gesture::SwipeLeft: return "swipe-left";
    case Gesture::SwipeRight: return "swipe-right";
    case Gesture::SwipeUp: return "swipe-up";
    case Gesture::SwipeDown: return "swipe-down";
    case Gesture::PinchIn: return "pinch-in";
    case Gesture::PinchOut: return "pinch-out";
    }
    return {};
}

bool parse_gesture(std::string_view text, Gesture& gesture) {
    constexpr std::array<std::pair<std::string_view, Gesture>, 9> values{{
        {"tap", Gesture::Tap},
        {"double-tap", Gesture::DoubleTap},
        {"long-press", Gesture::LongPress},
        {"swipe-left", Gesture::SwipeLeft},
        {"swipe-right", Gesture::SwipeRight},
        {"swipe-up", Gesture::SwipeUp},
        {"swipe-down", Gesture::SwipeDown},
        {"pinch-in", Gesture::PinchIn},
        {"pinch-out", Gesture::PinchOut}
    }};
    for (const auto& [name, kind] : values) {
        if (text == name) {
            gesture = kind;
            return true;
        }
    }
    return false;
}

bool matches_query(const Profile& profile, std::string_view query) {
    if (query.empty() || contains(profile.id, query) || contains(profile.name, query)
        || contains(profile.description, query)) {
        return true;
    }
    for (const auto& tag : profile.tags) {
        if (contains(tag, query)) {
            return true;
        }
    }
    for (const auto& control : profile.controls) {
        if (contains(control.id, query) || contains(control.label, query)
            || contains(control.accessible_name, query)) {
            return true;
        }
    }
    return false;
}

std::vector<Profile> sorted(std::vector<Profile> result, SortBy sort) {
    std::sort(result.begin(), result.end(), [sort](const Profile& left,
                                                   const Profile& right) {
        if (sort == SortBy::Name) {
            const auto left_name = lower(left.name);
            const auto right_name = lower(right.name);
            if (left_name != right_name) {
                return left_name < right_name;
            }
        }
        return left.id < right.id;
    });
    return result;
}

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

} // namespace

Point Calibration::apply(Point raw) const {
    return {raw.x * scale_x + offset_x, raw.y * scale_y + offset_y};
}

std::vector<ValidationIssue> validate(const Profile& profile,
                                      double minimum_target_size) {
    std::vector<ValidationIssue> issues;
    const auto add = [&issues](std::string code, std::string item,
                               std::string message) {
        issues.push_back({std::move(code), std::move(item), std::move(message)});
    };

    if (profile.id.empty()) {
        add("profile-id-empty", {}, "Profile id must not be empty.");
    }
    if (profile.name.empty()) {
        add("profile-name-empty", profile.id, "Profile name must not be empty.");
    }
    if (!std::isfinite(profile.viewport_width) || !std::isfinite(profile.viewport_height)
        || profile.viewport_width <= 0.0 || profile.viewport_height <= 0.0) {
        add("viewport-invalid", profile.id, "Viewport dimensions must be finite and positive.");
    }
    if (!std::isfinite(minimum_target_size) || minimum_target_size < 0.0) {
        add("target-threshold-invalid", profile.id,
            "Target size threshold must be finite and nonnegative.");
    }
    if (!std::isfinite(profile.calibration.offset_x)
        || !std::isfinite(profile.calibration.offset_y)
        || !std::isfinite(profile.calibration.scale_x)
        || !std::isfinite(profile.calibration.scale_y)
        || profile.calibration.scale_x <= 0.0
        || profile.calibration.scale_y <= 0.0) {
        add("calibration-invalid", profile.id,
            "Calibration values must be finite with positive scales.");
    }

    for (std::size_t i = 0; i < profile.controls.size(); ++i) {
        const auto& control = profile.controls[i];
        for (std::size_t j = i + 1; j < profile.controls.size(); ++j) {
            if (control.id == profile.controls[j].id) {
                add("control-id-duplicate", control.id, "Control ids must be unique.");
                break;
            }
        }
        const auto& bounds = control.bounds;
        if (!std::isfinite(bounds.x) || !std::isfinite(bounds.y)
            || !std::isfinite(bounds.width) || !std::isfinite(bounds.height)
            || bounds.width <= 0.0 || bounds.height <= 0.0) {
            add("bounds-invalid", control.id, "Control bounds must be finite and positive.");
        } else if (bounds.x < 0.0 || bounds.y < 0.0
                   || bounds.x + bounds.width > profile.viewport_width
                   || bounds.y + bounds.height > profile.viewport_height) {
            add("bounds-outside-viewport", control.id,
                "Control bounds must fit within the viewport.");
        }
        if (control.id.empty()) {
            add("control-id-empty", {}, "Control id must not be empty.");
        }
        if (control.enabled) {
            if (control.bounds.width < minimum_target_size
                || control.bounds.height < minimum_target_size
                || control.bounds.width < control.minimum_target_width
                || control.bounds.height < control.minimum_target_height) {
                add("target-too-small", control.id,
                    "Enabled control does not meet its minimum touch target size.");
            }
            if (control.accessible_name.empty()) {
                add("accessible-name-empty", control.id,
                    "Enabled control needs an accessible name.");
            }
        }
    }

    for (std::size_t i = 0; i < profile.gestures.size(); ++i) {
        const auto& binding = profile.gestures[i];
        for (std::size_t j = i + 1; j < profile.gestures.size(); ++j) {
            if (binding.id == profile.gestures[j].id) {
                add("gesture-id-duplicate", binding.id,
                    "Gesture binding ids must be unique.");
                break;
            }
        }
        if (binding.id.empty()) {
            add("gesture-id-empty", {}, "Gesture binding id must not be empty.");
        }
        if (binding.enabled && binding.action.empty()) {
            add("gesture-action-empty", binding.id,
                "Enabled gesture binding needs an action.");
        }
        if (std::none_of(profile.controls.begin(), profile.controls.end(),
                         [&binding](const Control& control) {
                             return control.id == binding.control_id;
                         })) {
            add("gesture-control-missing", binding.id,
                "Gesture binding references an unknown control.");
        }
    }

    return issues;
}

bool is_accessible(const Profile& profile, double minimum_target_size) {
    if (profile.controls.empty() || !std::isfinite(minimum_target_size)
        || minimum_target_size < 0.0) {
        return false;
    }
    for (const auto& control : profile.controls) {
        if (!control.enabled) {
            continue;
        }
        if (control.accessible_name.empty()
            || control.bounds.width < minimum_target_size
            || control.bounds.height < minimum_target_size
            || control.bounds.width < control.minimum_target_width
            || control.bounds.height < control.minimum_target_height) {
            return false;
        }
    }
    return true;
}

bool Registry::upsert(Profile profile) {
    if (profile.id.empty()) {
        return false;
    }
    profiles_.insert_or_assign(profile.id, std::move(profile));
    return true;
}

bool Registry::erase(std::string_view id) {
    return profiles_.erase(std::string(id)) != 0;
}

const Profile* Registry::find(std::string_view id) const {
    const auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}

std::vector<Profile> Registry::all(SortBy sort) const {
    std::vector<Profile> result;
    result.reserve(profiles_.size());
    for (const auto& [id, profile] : profiles_) {
        static_cast<void>(id);
        result.push_back(profile);
    }
    return sorted(std::move(result), sort);
}

std::vector<Profile> Registry::filter(const ProfileFilter& criteria,
                                      SortBy sort) const {
    std::vector<Profile> result;
    for (const auto& [id, profile] : profiles_) {
        static_cast<void>(id);
        if (!matches_query(profile, criteria.query)
            || profile.controls.size() < criteria.minimum_controls
            || (criteria.accessible_only && !is_accessible(profile))
            || (criteria.enabled_only
                && std::none_of(profile.controls.begin(), profile.controls.end(),
                                [](const Control& control) {
                                    return control.enabled;
                                }))) {
            continue;
        }
        result.push_back(profile);
    }
    return sorted(std::move(result), sort);
}

std::vector<Profile> Registry::search(std::string_view query, SortBy sort) const {
    ProfileFilter criteria;
    criteria.query = std::string(query);
    return filter(criteria, sort);
}

std::optional<std::string> Registry::export_profile(std::string_view id) const {
    const Profile* profile = find(id);
    if (profile == nullptr) {
        return std::nullopt;
    }
    return encode(*profile);
}

bool Registry::import_profile(std::string_view encoded, ImportMode mode,
                              std::string* error) {
    auto decoded = decode(encoded, error);
    if (!decoded) {
        return false;
    }
    const auto existing = profiles_.find(decoded->id);
    if (existing != profiles_.end() && mode == ImportMode::KeepExisting) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    profiles_.insert_or_assign(decoded->id, std::move(*decoded));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::string Registry::encode(const Profile& profile) {
    std::string output = "LTP1\n";
    const auto line = [&output](std::initializer_list<std::string> values) {
        bool first = true;
        for (const auto& value : values) {
            if (!first) {
                output.push_back('|');
            }
            first = false;
            output += value;
        }
        output.push_back('\n');
    };
    line({"P", escaped(profile.id), escaped(profile.name),
          escaped(profile.description)});
    line({"V", number(profile.viewport_width), number(profile.viewport_height)});
    line({"K", number(profile.calibration.offset_x),
          number(profile.calibration.offset_y), number(profile.calibration.scale_x),
          number(profile.calibration.scale_y)});

    auto tags = profile.tags;
    std::sort(tags.begin(), tags.end());
    for (const auto& tag : tags) {
        line({"T", escaped(tag)});
    }

    std::vector<const Control*> controls;
    controls.reserve(profile.controls.size());
    for (const auto& control : profile.controls) {
        controls.push_back(&control);
    }
    std::sort(controls.begin(), controls.end(), [](const Control* left,
                                                   const Control* right) {
        return left->id < right->id;
    });
    for (const Control* control : controls) {
        line({"C", escaped(control->id), escaped(control->label),
              number(control->bounds.x), number(control->bounds.y),
              number(control->bounds.width), number(control->bounds.height),
              number(control->minimum_target_width),
              number(control->minimum_target_height),
              escaped(control->accessible_name), control->enabled ? "1" : "0"});
    }

    std::vector<const GestureBinding*> gestures;
    gestures.reserve(profile.gestures.size());
    for (const auto& binding : profile.gestures) {
        gestures.push_back(&binding);
    }
    std::sort(gestures.begin(), gestures.end(),
              [](const GestureBinding* left, const GestureBinding* right) {
                  return left->id < right->id;
              });
    for (const GestureBinding* binding : gestures) {
        line({"G", escaped(binding->id), escaped(binding->control_id),
              gesture_name(binding->gesture), escaped(binding->action),
              binding->enabled ? "1" : "0"});
    }
    return output;
}

std::optional<Profile> Registry::decode(std::string_view encoded,
                                        std::string* error) {
    if (!encoded.starts_with("LTP1\n")) {
        set_error(error, "Unsupported or missing LTP1 header.");
        return std::nullopt;
    }

    Profile profile;
    bool has_profile = false;
    bool has_viewport = false;
    bool has_calibration = false;
    std::string_view body = encoded.substr(5);
    std::size_t position = 0;

    while (position < body.size()) {
        const auto end = body.find('\n', position);
        auto record = body.substr(position, end == std::string_view::npos
                                               ? body.size() - position
                                               : end - position);
        position = end == std::string_view::npos ? body.size() : end + 1;
        if (!record.empty() && record.back() == '\r') {
            record.remove_suffix(1);
        }
        if (record.empty()) {
            continue;
        }

        const auto parts = fields(record);
        if (parts.empty()) {
            continue;
        }
        const auto fail = [error](std::string message) -> std::optional<Profile> {
            set_error(error, std::move(message));
            return std::nullopt;
        };

        if (parts[0] == "P") {
            if (parts.size() != 4 || has_profile
                || !unescaped(parts[1], profile.id)
                || !unescaped(parts[2], profile.name)
                || !unescaped(parts[3], profile.description)) {
                return fail("Invalid or duplicate profile record.");
            }
            has_profile = true;
        } else if (parts[0] == "V") {
            if (parts.size() != 3 || has_viewport
                || !parse_number(parts[1], profile.viewport_width)
                || !parse_number(parts[2], profile.viewport_height)) {
                return fail("Invalid or duplicate viewport record.");
            }
            has_viewport = true;
        } else if (parts[0] == "K") {
            if (parts.size() != 5 || has_calibration
                || !parse_number(parts[1], profile.calibration.offset_x)
                || !parse_number(parts[2], profile.calibration.offset_y)
                || !parse_number(parts[3], profile.calibration.scale_x)
                || !parse_number(parts[4], profile.calibration.scale_y)) {
                return fail("Invalid or duplicate calibration record.");
            }
            has_calibration = true;
        } else if (parts[0] == "T") {
            std::string tag;
            if (parts.size() != 2 || !unescaped(parts[1], tag)) {
                return fail("Invalid tag record.");
            }
            profile.tags.push_back(std::move(tag));
        } else if (parts[0] == "C") {
            Control control;
            if (parts.size() != 11
                || !unescaped(parts[1], control.id)
                || !unescaped(parts[2], control.label)
                || !parse_number(parts[3], control.bounds.x)
                || !parse_number(parts[4], control.bounds.y)
                || !parse_number(parts[5], control.bounds.width)
                || !parse_number(parts[6], control.bounds.height)
                || !parse_number(parts[7], control.minimum_target_width)
                || !parse_number(parts[8], control.minimum_target_height)
                || !unescaped(parts[9], control.accessible_name)
                || !parse_bool(parts[10], control.enabled)) {
                return fail("Invalid control record.");
            }
            profile.controls.push_back(std::move(control));
        } else if (parts[0] == "G") {
            GestureBinding binding;
            std::string_view gesture;
            if (parts.size() != 6
                || !unescaped(parts[1], binding.id)
                || !unescaped(parts[2], binding.control_id)
                || !(gesture = parts[3], parse_gesture(gesture, binding.gesture))
                || !unescaped(parts[4], binding.action)
                || !parse_bool(parts[5], binding.enabled)) {
                return fail("Invalid gesture record.");
            }
            profile.gestures.push_back(std::move(binding));
        } else {
            return fail("Unknown profile record.");
        }
    }

    if (!has_profile || !has_viewport || !has_calibration) {
        set_error(error, "Profile is missing a required record.");
        return std::nullopt;
    }
    if (profile.id.empty()) {
        set_error(error, "Profile id must not be empty.");
        return std::nullopt;
    }

    if (error != nullptr) {
        error->clear();
    }
    return profile;
}

Profile Registry::make_template(std::string id, std::string name) {
    Profile profile;
    profile.id = std::move(id);
    profile.name = std::move(name);
    profile.description = "Touchscreen layout template";
    profile.tags = {"custom", "touch"};
    return profile;
}

Profile Registry::make_preset(Preset preset) {
    Profile profile;
    profile.id = preset == Preset::Compact ? "preset-compact"
               : preset == Preset::Accessible ? "preset-accessible"
                                              : "preset-standard";
    profile.name = preset == Preset::Compact ? "Compact"
                 : preset == Preset::Accessible ? "Accessible"
                                                : "Standard";
    profile.description = "LUMEN touchscreen demo layout";
    profile.tags = {"demo", "preset", "touch"};

    const double size = preset == Preset::Compact ? 56.0
                      : preset == Preset::Accessible ? 96.0
                                                     : 72.0;
    const double gap = 16.0;
    const std::array<std::string, 3> ids{"back", "select", "next"};
    const std::array<std::string, 3> labels{"Back", "Select", "Next"};
    const std::array<std::string, 3> names{
        "Go back", "Select current item", "Go to next item"
    };
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const double x = gap + static_cast<double>(i) * (size + gap);
        profile.controls.push_back({
            ids[i], labels[i], {x, gap, size, size}, size, size, names[i], true
        });
        profile.gestures.push_back({
            ids[i] + "-tap", ids[i], Gesture::Tap, "navigate", true
        });
    }
    return profile;
}

std::vector<Profile> Registry::presets() {
    return {make_preset(Preset::Compact), make_preset(Preset::Standard),
            make_preset(Preset::Accessible)};
}

} // namespace lumen::touchpi
