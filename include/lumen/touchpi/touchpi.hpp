#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::touchpi {

struct Point {
    double x = 0.0;
    double y = 0.0;
    bool operator==(const Point&) const = default;
};

struct Rect {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
    bool operator==(const Rect&) const = default;
};

struct Calibration {
    double offset_x = 0.0;
    double offset_y = 0.0;
    double scale_x = 1.0;
    double scale_y = 1.0;

    Point apply(Point raw) const;
    bool operator==(const Calibration&) const = default;
};

enum class Gesture {
    Tap,
    DoubleTap,
    LongPress,
    SwipeLeft,
    SwipeRight,
    SwipeUp,
    SwipeDown,
    PinchIn,
    PinchOut
};

struct Control {
    std::string id;
    std::string label;
    Rect bounds;
    double minimum_target_width = 44.0;
    double minimum_target_height = 44.0;
    std::string accessible_name;
    bool enabled = true;
    bool operator==(const Control&) const = default;
};

struct GestureBinding {
    std::string id;
    std::string control_id;
    Gesture gesture = Gesture::Tap;
    std::string action;
    bool enabled = true;
    bool operator==(const GestureBinding&) const = default;
};

struct Profile {
    std::string id;
    std::string name;
    std::string description;
    double viewport_width = 800.0;
    double viewport_height = 480.0;
    Calibration calibration;
    std::vector<std::string> tags;
    std::vector<Control> controls;
    std::vector<GestureBinding> gestures;
    bool operator==(const Profile&) const = default;
};

struct ValidationIssue {
    std::string code;
    std::string item_id;
    std::string message;
    bool operator==(const ValidationIssue&) const = default;
};

enum class SortBy {
    Id,
    Name
};

enum class ImportMode {
    ReplaceExisting,
    KeepExisting
};

enum class Preset {
    Compact,
    Standard,
    Accessible
};

struct ProfileFilter {
    std::string query;
    bool accessible_only = false;
    bool enabled_only = false;
    std::size_t minimum_controls = 0;
};

std::vector<ValidationIssue> validate(const Profile& profile,
                                      double minimum_target_size = 44.0);
bool is_accessible(const Profile& profile, double minimum_target_size = 44.0);

class Registry {
public:
    bool upsert(Profile profile);
    bool erase(std::string_view id);
    const Profile* find(std::string_view id) const;

    std::vector<Profile> all(SortBy sort = SortBy::Id) const;
    std::vector<Profile> filter(const ProfileFilter& criteria,
                                SortBy sort = SortBy::Name) const;
    std::vector<Profile> search(std::string_view query,
                                SortBy sort = SortBy::Name) const;

    std::optional<std::string> export_profile(std::string_view id) const;
    bool import_profile(std::string_view encoded, ImportMode mode,
                        std::string* error = nullptr);

    static std::string encode(const Profile& profile);
    static std::optional<Profile> decode(std::string_view encoded,
                                         std::string* error = nullptr);
    static Profile make_template(std::string id = "custom",
                                 std::string name = "Custom layout");
    static Profile make_preset(Preset preset);
    static std::vector<Profile> presets();

private:
    std::map<std::string, Profile, std::less<>> profiles_;
};

} // namespace lumen::touchpi
