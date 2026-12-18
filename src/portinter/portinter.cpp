#include "lumen/portinter/portinter.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <tuple>
#include <utility>

namespace lumen::portinter {
namespace {

void set_error(std::string* error, std::string message) {
    if (error) *error = std::move(message);
}

bool usable(std::string_view value) {
    return !value.empty() && value.find('\0') == std::string_view::npos;
}

std::string fold(std::string_view value) {
    std::string result(value);
    for (char& ch : result) {
        const auto c = static_cast<unsigned char>(ch);
        if (c >= 'A' && c <= 'Z') ch = static_cast<char>(c + ('a' - 'A'));
    }
    return result;
}

bool contains(std::string_view text, std::string_view query) {
    return query.empty() || fold(text).find(fold(query)) != std::string::npos;
}

bool safe_byte(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_' ||
           c == '.' || c == '~';
}

std::string encode_token(std::string_view value) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char c : value) {
        if (safe_byte(c)) {
            result.push_back(static_cast<char>(c));
        } else {
            result.push_back('%');
            result.push_back(hex[c >> 4]);
            result.push_back(hex[c & 0x0F]);
        }
    }
    return result;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool decode_token(std::string_view value, std::string& result) {
    result.clear();
    for (std::size_t i = 0; i < value.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        if (c == '%') {
            if (i + 2 >= value.size()) return false;
            const int high = hex_value(value[i + 1]);
            const int low = hex_value(value[i + 2]);
            if (high < 0 || low < 0) return false;
            const auto decoded = static_cast<unsigned char>((high << 4) | low);
            if (safe_byte(decoded) || decoded == 0) return false;
            result.push_back(static_cast<char>(decoded));
            i += 2;
        } else {
            if (!safe_byte(c)) return false;
            result.push_back(static_cast<char>(c));
        }
    }
    return true;
}

std::vector<std::string_view> split(std::string_view line, char delimiter) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const auto end = line.find(delimiter, start);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
}

bool parse_platform(std::string_view value, Platform& result) {
    if (value == "macos") result = Platform::MacOS;
    else if (value == "linux") result = Platform::Linux;
    else if (value == "raspberry_pi") result = Platform::RaspberryPi;
    else return false;
    return true;
}

bool parse_device(std::string_view value, Device& result) {
    if (value == "keyboard") result = Device::Keyboard;
    else if (value == "mouse") result = Device::Mouse;
    else if (value == "touch_pen") result = Device::TouchPen;
    else return false;
    return true;
}

bool parse_command(std::string_view value, Command& result) {
    if (value == "select") result = Command::Select;
    else if (value == "toggle_selection") result = Command::ToggleSelection;
    else if (value == "select_all") result = Command::SelectAll;
    else if (value == "clear_selection") result = Command::ClearSelection;
    else if (value == "batch_delete") result = Command::BatchDelete;
    else if (value == "batch_duplicate") result = Command::BatchDuplicate;
    else if (value == "drop_before") result = Command::DropBefore;
    else if (value == "drop_after") result = Command::DropAfter;
    else return false;
    return true;
}

using BindingKey = std::tuple<Device, std::string, std::string, std::string>;

BindingKey binding_key(const Binding& binding) {
    return {binding.device, binding.trigger, binding.modifiers, binding.context};
}

bool asset_valid(const Asset& asset) {
    if (!usable(asset.id) || !usable(asset.name)) return false;
    for (const auto& [key, value] : asset.values) {
        if (!usable(key) || value.find('\0') != std::string::npos) return false;
    }
    return true;
}

bool binding_matches(const Binding& binding, const BindingQuery& query) {
    if (query.device && binding.device != *query.device) return false;
    if (query.command && binding.command != *query.command) return false;
    if (query.text.empty()) return true;
    if (query.scope == SearchScope::Identity || query.scope == SearchScope::Assets)
        return false;
    return contains(to_string(binding.device), query.text) ||
           contains(binding.trigger, query.text) ||
           contains(binding.modifiers, query.text) ||
           contains(binding.context, query.text) ||
           contains(to_string(binding.command), query.text);
}

bool profile_matches(const Profile& profile, const ProfileQuery& query) {
    if (query.platform && profile.platform != *query.platform) return false;
    if (query.device || query.command) {
        const bool found = std::any_of(profile.bindings.begin(), profile.bindings.end(),
            [&](const Binding& binding) {
                return (!query.device || binding.device == *query.device) &&
                       (!query.command || binding.command == *query.command);
            });
        if (!found) return false;
    }
    if (query.text.empty()) return true;

    bool match = false;
    if (query.scope == SearchScope::All || query.scope == SearchScope::Identity) {
        match = contains(profile.id, query.text) || contains(profile.name, query.text) ||
                contains(to_string(profile.platform), query.text);
    }
    if (!match && (query.scope == SearchScope::All ||
                   query.scope == SearchScope::Bindings)) {
        for (const auto& binding : profile.bindings) {
            BindingQuery bq;
            bq.text = query.text;
            if (binding_matches(binding, bq)) {
                match = true;
                break;
            }
        }
    }
    if (!match && (query.scope == SearchScope::All ||
                   query.scope == SearchScope::Assets)) {
        for (const auto* group : {&profile.presets, &profile.templates}) {
            for (const auto& asset : *group) {
                if (contains(asset.id, query.text) || contains(asset.name, query.text)) {
                    match = true;
                    break;
                }
                for (const auto& [key, value] : asset.values) {
                    if (contains(key, query.text) || contains(value, query.text)) {
                        match = true;
                        break;
                    }
                }
                if (match) break;
            }
            if (match) break;
        }
    }
    return match;
}

std::vector<std::string> ordered_selection(
    const std::vector<Item>& items,
    const std::map<std::string, bool, std::less<>>& selection) {
    std::vector<std::string> result;
    for (const auto& item : items) {
        if (selection.find(item.id) != selection.end()) result.push_back(item.id);
    }
    return result;
}

Outcome require_selection(
    const std::map<std::string, bool, std::less<>>& selection) {
    if (selection.empty()) return Outcome::failure("no items selected");
    return Outcome::success();
}

} // namespace

std::string_view to_string(Platform value) {
    switch (value) {
    case Platform::MacOS: return "macos";
    case Platform::Linux: return "linux";
    case Platform::RaspberryPi: return "raspberry_pi";
    }
    return {};
}

std::string_view to_string(Device value) {
    switch (value) {
    case Device::Keyboard: return "keyboard";
    case Device::Mouse: return "mouse";
    case Device::TouchPen: return "touch_pen";
    }
    return {};
}

std::string_view to_string(Command value) {
    switch (value) {
    case Command::Select: return "select";
    case Command::ToggleSelection: return "toggle_selection";
    case Command::SelectAll: return "select_all";
    case Command::ClearSelection: return "clear_selection";
    case Command::BatchDelete: return "batch_delete";
    case Command::BatchDuplicate: return "batch_duplicate";
    case Command::DropBefore: return "drop_before";
    case Command::DropAfter: return "drop_after";
    }
    return {};
}

bool Profile::valid(std::string* error) const {
    if (!usable(id) || !usable(name) || to_string(platform).empty()) {
        set_error(error, "profile needs a valid id, platform, and name");
        return false;
    }
    std::set<BindingKey> keys;
    for (const auto& binding : bindings) {
        if (to_string(binding.device).empty() || to_string(binding.command).empty() ||
            !usable(binding.trigger) || !usable(binding.context) ||
            binding.modifiers.find('\0') != std::string::npos) {
            set_error(error, "binding has an invalid device, command, or field");
            return false;
        }
        if (!keys.insert(binding_key(binding)).second) {
            set_error(error, "duplicate binding chord");
            return false;
        }
    }
    for (const auto* group : {&presets, &templates}) {
        std::set<std::string, std::less<>> ids;
        for (const auto& asset : *group) {
            if (!asset_valid(asset) || !ids.insert(asset.id).second) {
                set_error(error, "asset has invalid or duplicate id and fields");
                return false;
            }
        }
    }
    set_error(error, {});
    return true;
}

Outcome Outcome::success(std::vector<std::string> ids) {
    return {true, {}, std::move(ids)};
}

Outcome Outcome::failure(std::string message) {
    return {false, std::move(message), {}};
}

Outcome ProfileRegistry::upsert(Profile profile) {
    std::string error;
    if (!profile.valid(&error)) return Outcome::failure(std::move(error));
    const std::string id = profile.id;
    profiles_.insert_or_assign(id, std::move(profile));
    return Outcome::success({id});
}

bool ProfileRegistry::erase(std::string_view id) {
    return profiles_.erase(std::string(id)) != 0;
}

const Profile* ProfileRegistry::find(std::string_view id) const {
    const auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}

std::vector<Profile> ProfileRegistry::list(const ProfileQuery& query) const {
    std::vector<Profile> result;
    for (const auto& [id, profile] : profiles_) {
        (void)id;
        if (profile_matches(profile, query)) result.push_back(profile);
    }
    auto less = [&](const Profile& left, const Profile& right) {
        if (query.sort == ProfileSort::Name && left.name != right.name)
            return left.name < right.name;
        if (query.sort == ProfileSort::Platform &&
            left.platform != right.platform)
            return left.platform < right.platform;
        if (query.sort == ProfileSort::Id && left.id != right.id)
            return left.id < right.id;
        return left.id < right.id;
    };
    std::sort(result.begin(), result.end(), less);
    if (query.descending) std::reverse(result.begin(), result.end());
    return result;
}

ProfileRegistry ProfileRegistry::platform_defaults() {
    ProfileRegistry registry;
    const auto make = [](std::string id, Platform platform, std::string name) {
        Profile profile{std::move(id), platform, std::move(name), {}, {}, {}};
        profile.bindings = {
            {Device::Keyboard, "A", "Primary", "selection", Command::ToggleSelection},
            {Device::Keyboard, "Escape", "None", "global", Command::ClearSelection},
            {Device::Mouse, "primary", "None", "canvas", Command::Select},
            {Device::Mouse, "drag-before", "None", "canvas", Command::DropBefore},
            {Device::TouchPen, "tap", "None", "canvas", Command::Select},
            {Device::TouchPen, "drag-before", "None", "canvas", Command::DropBefore}
        };
        return profile;
    };
    registry.upsert(make("default-macos", Platform::MacOS, "macOS Default"));
    registry.upsert(make("default-linux", Platform::Linux, "Linux Default"));
    registry.upsert(make("default-raspberry-pi", Platform::RaspberryPi,
                         "Raspberry Pi Default"));
    return registry;
}

std::vector<Binding> search_bindings(
    const Profile& profile, const BindingQuery& query) {
    std::vector<Binding> result;
    for (const auto& binding : profile.bindings)
        if (binding_matches(binding, query)) result.push_back(binding);

    auto less = [&](const Binding& left, const Binding& right) {
        if (query.sort == BindingSort::Device && left.device != right.device)
            return left.device < right.device;
        if (query.sort == BindingSort::Action && left.command != right.command)
            return left.command < right.command;
        return std::tie(left.trigger, left.modifiers, left.context, left.device,
                        left.command) <
               std::tie(right.trigger, right.modifiers, right.context, right.device,
                        right.command);
    };
    std::sort(result.begin(), result.end(), less);
    if (query.descending) std::reverse(result.begin(), result.end());
    return result;
}

std::string encode_profile(const Profile& profile, std::string* error) {
    if (!profile.valid(error)) return {};
    std::string result = "LUMEN-PORTINTER/1\n";
    const auto field = [&](std::string_view value) {
        result += encode_token(value);
    };
    const auto row = [&](const std::vector<std::string_view>& fields) {
        for (std::size_t i = 0; i < fields.size(); ++i) {
            if (i != 0) result.push_back('\t');
            field(fields[i]);
        }
        result.push_back('\n');
    };
    row({"profile", profile.id, to_string(profile.platform), profile.name});

    auto bindings = profile.bindings;
    std::sort(bindings.begin(), bindings.end(), [](const Binding& a, const Binding& b) {
        return std::tie(a.device, a.trigger, a.modifiers, a.context, a.command) <
               std::tie(b.device, b.trigger, b.modifiers, b.context, b.command);
    });
    for (const auto& binding : bindings) {
        row({"binding", to_string(binding.device), binding.trigger, binding.modifiers,
             binding.context, to_string(binding.command)});
    }

    const auto write_assets = [&](std::string_view kind, std::string_view value_kind,
                                  const std::vector<Asset>& assets) {
        std::vector<const Asset*> sorted;
        for (const auto& asset : assets) sorted.push_back(&asset);
        std::sort(sorted.begin(), sorted.end(), [](const Asset* a, const Asset* b) {
            return a->id < b->id;
        });
        for (const auto* asset : sorted) {
            row({kind, asset->id, asset->name});
            for (const auto& [key, value] : asset->values)
                row({value_kind, asset->id, key, value});
        }
    };
    write_assets("preset", "preset-value", profile.presets);
    write_assets("template", "template-value", profile.templates);
    set_error(error, {});
    return result;
}

ProfileResult decode_profile(std::string_view encoded) {
    const auto fail = [](std::string message) {
        return ProfileResult{std::nullopt, std::move(message)};
    };
    if (encoded.substr(0, encoded.find('\n')) != "LUMEN-PORTINTER/1")
        return fail("unsupported profile encoding");

    Profile profile;
    bool have_profile = false;
    std::size_t row_number = 0;
    std::map<std::string, StringMap, std::less<>> preset_values;
    std::map<std::string, StringMap, std::less<>> template_values;
    std::size_t start = encoded.find('\n');
    if (start == std::string_view::npos) return fail("missing profile record");
    ++start;

    while (start < encoded.size()) {
        const auto end = encoded.find('\n', start);
        const auto line = encoded.substr(start,
            end == std::string_view::npos ? encoded.size() - start : end - start);
        if (line.empty()) return fail("empty record");
        const auto parts = split(line, '\t');
        std::vector<std::string> values(parts.size());
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (!decode_token(parts[i], values[i])) return fail("invalid escaped field");
        }
        if (row_number == 0) {
            Platform platform;
            if (parts.size() != 4 || values[0] != "profile" ||
                !parse_platform(values[2], platform))
                return fail("invalid profile record");
            profile.id = values[1];
            profile.platform = platform;
            profile.name = values[3];
            have_profile = true;
        } else if (!have_profile) {
            return fail("profile record must be first");
        } else if (values[0] == "binding" && parts.size() == 6) {
            Binding binding;
            if (!parse_device(values[1], binding.device) ||
                !parse_command(values[5], binding.command))
                return fail("unknown binding device or command");
            binding.trigger = values[2];
            binding.modifiers = values[3];
            binding.context = values[4];
            profile.bindings.push_back(std::move(binding));
        } else if (values[0] == "preset" && parts.size() == 3) {
            profile.presets.push_back({values[1], values[2], {}});
        } else if (values[0] == "template" && parts.size() == 3) {
            profile.templates.push_back({values[1], values[2], {}});
        } else if (values[0] == "preset-value" && parts.size() == 4) {
            if (!preset_values[values[1]].emplace(values[2], values[3]).second)
                return fail("duplicate preset field");
        } else if (values[0] == "template-value" && parts.size() == 4) {
            if (!template_values[values[1]].emplace(values[2], values[3]).second)
                return fail("duplicate template field");
        } else {
            return fail("unknown or malformed record");
        }
        ++row_number;
        if (end == std::string_view::npos) break;
        start = end + 1;
    }

    if (!have_profile) return fail("missing profile record");
    const auto attach = [](std::vector<Asset>& assets,
                           const std::map<std::string, StringMap, std::less<>>& values)
        -> bool {
        for (const auto& [id, fields] : values) {
            const auto it = std::find_if(assets.begin(), assets.end(),
                [&](const Asset& asset) { return asset.id == id; });
            if (it == assets.end()) return false;
            it->values = fields;
        }
        return true;
    };
    if (!attach(profile.presets, preset_values) ||
        !attach(profile.templates, template_values))
        return fail("asset field refers to an unknown asset");
    std::string error;
    if (!profile.valid(&error)) return fail(std::move(error));
    return {std::move(profile), {}};
}

ProfileResult import_profile(
    const Profile& current, std::string_view encoded, ImportMode mode) {
    auto incoming = decode_profile(encoded);
    if (!incoming) return incoming;
    if (mode == ImportMode::Replace) return incoming;
    std::string error;
    if (!current.valid(&error)) return {std::nullopt, std::move(error)};
    if (current.id != incoming.profile->id ||
        current.platform != incoming.profile->platform)
        return {std::nullopt, "merge requires matching profile id and platform"};

    Profile merged = current;
    merged.name = incoming.profile->name;
    std::map<BindingKey, Binding> bindings;
    for (const auto& binding : current.bindings)
        bindings.insert_or_assign(binding_key(binding), binding);
    for (const auto& binding : incoming.profile->bindings)
        bindings.insert_or_assign(binding_key(binding), binding);
    merged.bindings.clear();
    for (const auto& [key, binding] : bindings) {
        (void)key;
        merged.bindings.push_back(binding);
    }

    const auto merge_assets = [](std::vector<Asset>& target,
                                 const std::vector<Asset>& source) {
        std::map<std::string, Asset, std::less<>> assets;
        for (const auto& asset : target) assets.insert_or_assign(asset.id, asset);
        for (const auto& asset : source) assets.insert_or_assign(asset.id, asset);
        target.clear();
        for (auto& [id, asset] : assets) {
            (void)id;
            target.push_back(std::move(asset));
        }
    };
    merge_assets(merged.presets, incoming.profile->presets);
    merge_assets(merged.templates, incoming.profile->templates);
    return {std::move(merged), {}};
}

Outcome Workspace::add_item(Item item) {
    if (!usable(item.id)) return Outcome::failure("item needs a valid id");
    if (find_item(item.id)) return Outcome::failure("item id already exists");
    for (const auto& [key, value] : item.fields) {
        if (!usable(key) || value.find('\0') != std::string::npos)
            return Outcome::failure("item has an invalid field");
    }
    const auto id = item.id;
    items_.push_back(std::move(item));
    return Outcome::success({id});
}

const std::vector<Item>& Workspace::items() const { return items_; }

const Item* Workspace::find_item(std::string_view id) const {
    const auto it = std::find_if(items_.begin(), items_.end(),
        [&](const Item& item) { return item.id == id; });
    return it == items_.end() ? nullptr : &*it;
}

Outcome Workspace::select(std::string_view id, bool extend) {
    if (!find_item(id)) return Outcome::failure("unknown item");
    if (!extend) selection_.clear();
    selection_.insert_or_assign(std::string(id), true);
    return Outcome::success({std::string(id)});
}

Outcome Workspace::toggle_selection(std::string_view id) {
    if (!find_item(id)) return Outcome::failure("unknown item");
    const std::string key(id);
    const auto it = selection_.find(key);
    if (it == selection_.end()) {
        selection_.emplace(key, true);
        return Outcome::success({key});
    }
    selection_.erase(key);
    return Outcome::success({key});
}

Outcome Workspace::select_all() {
    selection_.clear();
    for (const auto& item : items_) selection_.emplace(item.id, true);
    return Outcome::success(ordered_selection(items_, selection_));
}

void Workspace::clear_selection() { selection_.clear(); }

std::vector<std::string> Workspace::selected_ids() const {
    return ordered_selection(items_, selection_);
}

Outcome Workspace::batch_set(std::string_view field, std::string value) {
    const auto ready = require_selection(selection_);
    if (!ready) return ready;
    if (!usable(field) || value.find('\0') != std::string::npos)
        return Outcome::failure("invalid field or value");
    const auto ids = ordered_selection(items_, selection_);
    for (auto& item : items_) {
        if (selection_.find(item.id) != selection_.end())
            item.fields.insert_or_assign(std::string(field), value);
    }
    return Outcome::success(ids);
}

Outcome Workspace::batch_delete() {
    const auto ready = require_selection(selection_);
    if (!ready) return ready;
    const auto ids = ordered_selection(items_, selection_);
    items_.erase(std::remove_if(items_.begin(), items_.end(),
        [&](const Item& item) { return selection_.find(item.id) != selection_.end(); }),
        items_.end());
    selection_.clear();
    return Outcome::success(ids);
}

Outcome Workspace::batch_duplicate() {
    const auto ready = require_selection(selection_);
    if (!ready) return ready;
    const auto sources = ordered_selection(items_, selection_);
    std::set<std::string, std::less<>> used;
    for (const auto& item : items_) used.insert(item.id);
    std::map<std::string, std::string, std::less<>> copies;
    for (const auto& id : sources) {
        const std::string base = id + "-copy";
        std::string candidate = base;
        std::size_t suffix = 2;
        while (used.find(candidate) != used.end())
            candidate = base + "-" + std::to_string(suffix++);
        used.insert(candidate);
        copies.emplace(id, std::move(candidate));
    }

    std::vector<Item> result;
    result.reserve(items_.size() + sources.size());
    std::map<std::string, bool, std::less<>> next_selection;
    std::vector<std::string> affected;
    for (const auto& item : items_) {
        result.push_back(item);
        const auto copy = copies.find(item.id);
        if (copy != copies.end()) {
            Item duplicate = item;
            duplicate.id = copy->second;
            result.push_back(std::move(duplicate));
            next_selection.emplace(copy->second, true);
            affected.push_back(copy->second);
        }
    }
    items_ = std::move(result);
    selection_ = std::move(next_selection);
    return Outcome::success(std::move(affected));
}

Outcome Workspace::drop_items(
    const std::vector<std::string>& source_ids,
    const std::string& target_id, DropPosition position) {
    if (source_ids.empty()) return Outcome::failure("no drag sources");
    std::set<std::string, std::less<>> sources;
    for (const auto& id : source_ids) {
        if (!find_item(id) || !sources.insert(id).second)
            return Outcome::failure("drag source is missing or duplicated");
    }
    if (!find_item(target_id) || sources.find(target_id) != sources.end())
        return Outcome::failure("drop target is missing or is a drag source");

    std::vector<Item> moving;
    std::vector<Item> remaining;
    for (const auto& item : items_) {
        if (sources.find(item.id) != sources.end()) moving.push_back(item);
        else remaining.push_back(item);
    }
    const auto target = std::find_if(remaining.begin(), remaining.end(),
        [&](const Item& item) { return item.id == target_id; });
    auto insert_at = static_cast<std::size_t>(target - remaining.begin());
    if (position == DropPosition::After) ++insert_at;
    remaining.insert(remaining.begin() + static_cast<std::ptrdiff_t>(insert_at),
                     moving.begin(), moving.end());
    items_ = std::move(remaining);
    return Outcome::success(ordered_selection(items_, selection_));
}

Outcome Workspace::drop_selected(
    const std::string& target_id, DropPosition position) {
    return drop_items(ordered_selection(items_, selection_), target_id, position);
}

Outcome Workspace::apply_preset(const Profile& profile, std::string_view preset_id) {
    const auto ready = require_selection(selection_);
    if (!ready) return ready;
    const auto preset = std::find_if(profile.presets.begin(), profile.presets.end(),
        [&](const Asset& asset) { return asset.id == preset_id; });
    if (preset == profile.presets.end() || !asset_valid(*preset))
        return Outcome::failure("preset is missing or invalid");
    const auto ids = ordered_selection(items_, selection_);
    for (auto& item : items_) {
        if (selection_.find(item.id) == selection_.end()) continue;
        for (const auto& [key, value] : preset->values)
            item.fields.insert_or_assign(key, value);
    }
    return Outcome::success(ids);
}

Outcome Workspace::instantiate_template(
    const Profile& profile, std::string_view template_id, std::string new_id) {
    if (!usable(new_id)) return Outcome::failure("item needs a valid id");
    if (find_item(new_id)) return Outcome::failure("item id already exists");
    const auto source = std::find_if(profile.templates.begin(), profile.templates.end(),
        [&](const Asset& asset) { return asset.id == template_id; });
    if (source == profile.templates.end() || !asset_valid(*source))
        return Outcome::failure("template is missing or invalid");
    return add_item({std::move(new_id), source->values});
}

Outcome Workspace::dispatch(
    const Profile& profile, Device device, std::string_view trigger,
    std::string_view modifiers, std::string_view context,
    std::string_view target_id, bool extend) {
    const auto binding = std::find_if(profile.bindings.begin(), profile.bindings.end(),
        [&](const Binding& candidate) {
            return candidate.device == device && candidate.trigger == trigger &&
                   candidate.modifiers == modifiers && candidate.context == context;
        });
    if (binding == profile.bindings.end())
        return Outcome::failure("no matching local binding");

    switch (binding->command) {
    case Command::Select:
        return select(target_id, extend);
    case Command::ToggleSelection:
        return toggle_selection(target_id);
    case Command::SelectAll:
        return select_all();
    case Command::ClearSelection:
        clear_selection();
        return Outcome::success();
    case Command::BatchDelete:
        return batch_delete();
    case Command::BatchDuplicate:
        return batch_duplicate();
    case Command::DropBefore:
        return drop_selected(std::string(target_id), DropPosition::Before);
    case Command::DropAfter:
        return drop_selected(std::string(target_id), DropPosition::After);
    }
    return Outcome::failure("unsupported local command");
}

} // namespace lumen::portinter
