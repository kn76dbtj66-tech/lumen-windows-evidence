#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::portinter {

using StringMap = std::map<std::string, std::string, std::less<>>;

enum class Platform { MacOS, Linux, RaspberryPi };
enum class Device { Keyboard, Mouse, TouchPen };
enum class Command {
    Select, ToggleSelection, SelectAll, ClearSelection,
    BatchDelete, BatchDuplicate, DropBefore, DropAfter
};

std::string_view to_string(Platform value);
std::string_view to_string(Device value);
std::string_view to_string(Command value);

struct Binding {
    Device device = Device::Keyboard;
    std::string trigger;
    std::string modifiers;
    std::string context;
    Command command = Command::Select;
};

struct Asset {
    std::string id;
    std::string name;
    StringMap values;
};

struct Profile {
    std::string id;
    Platform platform = Platform::Linux;
    std::string name;
    std::vector<Binding> bindings;
    std::vector<Asset> presets;
    std::vector<Asset> templates;

    bool valid(std::string* error = nullptr) const;
};

struct Outcome {
    bool ok = false;
    std::string error;
    std::vector<std::string> affected;

    explicit operator bool() const { return ok; }
    static Outcome success(std::vector<std::string> ids = {});
    static Outcome failure(std::string message);
};

struct ProfileResult {
    std::optional<Profile> profile;
    std::string error;

    explicit operator bool() const { return profile.has_value(); }
};

enum class SearchScope { All, Identity, Bindings, Assets };
enum class ProfileSort { Name, Platform, Id };

struct ProfileQuery {
    std::string text;
    SearchScope scope = SearchScope::All;
    std::optional<Platform> platform;
    std::optional<Device> device;
    std::optional<Command> command;
    ProfileSort sort = ProfileSort::Name;
    bool descending = false;
};

enum class BindingSort { Device, Trigger, Action };

struct BindingQuery {
    std::string text;
    SearchScope scope = SearchScope::All;
    std::optional<Device> device;
    std::optional<Command> command;
    BindingSort sort = BindingSort::Trigger;
    bool descending = false;
};

class ProfileRegistry {
public:
    Outcome upsert(Profile profile);
    bool erase(std::string_view id);
    const Profile* find(std::string_view id) const;
    std::vector<Profile> list(const ProfileQuery& query = {}) const;

    static ProfileRegistry platform_defaults();

private:
    std::map<std::string, Profile, std::less<>> profiles_;
};

std::vector<Binding> search_bindings(
    const Profile& profile, const BindingQuery& query = {});

std::string encode_profile(const Profile& profile, std::string* error = nullptr);
ProfileResult decode_profile(std::string_view encoded);

enum class ImportMode { Replace, Merge };
ProfileResult import_profile(
    const Profile& current, std::string_view encoded, ImportMode mode);

struct Item {
    std::string id;
    StringMap fields;
};

enum class DropPosition { Before, After };

class Workspace {
public:
    Outcome add_item(Item item);
    const std::vector<Item>& items() const;
    const Item* find_item(std::string_view id) const;

    Outcome select(std::string_view id, bool extend = false);
    Outcome toggle_selection(std::string_view id);
    Outcome select_all();
    void clear_selection();
    std::vector<std::string> selected_ids() const;

    Outcome batch_set(std::string_view field, std::string value);
    Outcome batch_delete();
    Outcome batch_duplicate();
    Outcome drop_items(
        const std::vector<std::string>& source_ids,
        const std::string& target_id,
        DropPosition position);
    Outcome drop_selected(const std::string& target_id, DropPosition position);

    Outcome apply_preset(const Profile& profile, std::string_view preset_id);
    Outcome instantiate_template(
        const Profile& profile, std::string_view template_id, std::string new_id);

    Outcome dispatch(
        const Profile& profile, Device device, std::string_view trigger,
        std::string_view modifiers, std::string_view context,
        std::string_view target_id = {}, bool extend = false);

private:
    std::vector<Item> items_;
    std::map<std::string, bool, std::less<>> selection_;
};

} // namespace lumen::portinter
