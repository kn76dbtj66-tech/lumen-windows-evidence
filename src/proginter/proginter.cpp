#include "lumen/proginter/proginter.hpp"

#include <algorithm>
#include <set>
#include <utility>

namespace lumen::proginter {
namespace {

Status failure(Error error, const char* message) {
    return {error, message};
}

bool valid_entry(const Entry& entry) {
    return !entry.id.empty() &&
           entry.id.size() <= Registry::max_field_bytes &&
           entry.label.size() <= Registry::max_field_bytes &&
           entry.value.size() <= Registry::max_field_bytes &&
           entry.category.size() <= Registry::max_field_bytes;
}

std::string ascii_lower(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const unsigned char byte : text) {
        if (byte >= 'A' && byte <= 'Z') {
            result.push_back(static_cast<char>(byte + ('a' - 'A')));
        } else {
            result.push_back(static_cast<char>(byte));
        }
    }
    return result;
}

bool safe_byte(unsigned char byte) {
    return (byte >= 'A' && byte <= 'Z') ||
           (byte >= 'a' && byte <= 'z') ||
           (byte >= '0' && byte <= '9') ||
           byte == '-' || byte == '_' || byte == '.' || byte == '~';
}

void append_encoded(std::string_view field, std::string& output) {
    constexpr char hex[] = "0123456789ABCDEF";
    for (const unsigned char byte : field) {
        if (safe_byte(byte)) {
            output.push_back(static_cast<char>(byte));
        } else {
            output.push_back('%');
            output.push_back(hex[(byte >> 4U) & 0x0FU]);
            output.push_back(hex[byte & 0x0FU]);
        }
    }
}

int hex_value(char byte) {
    if (byte >= '0' && byte <= '9') {
        return byte - '0';
    }
    if (byte >= 'A' && byte <= 'F') {
        return byte - 'A' + 10;
    }
    if (byte >= 'a' && byte <= 'f') {
        return byte - 'a' + 10;
    }
    return -1;
}

bool decode_field(std::string_view encoded, std::string& output) {
    output.clear();
    output.reserve(encoded.size());
    for (std::size_t index = 0; index < encoded.size(); ++index) {
        const unsigned char byte =
            static_cast<unsigned char>(encoded[index]);
        if (byte == '%') {
            if (index + 2 >= encoded.size()) {
                return false;
            }
            const int high = hex_value(encoded[index + 1]);
            const int low = hex_value(encoded[index + 2]);
            if (high < 0 || low < 0) {
                return false;
            }
            output.push_back(
                static_cast<char>((high << 4) | low));
            index += 2;
        } else if (safe_byte(byte)) {
            output.push_back(static_cast<char>(byte));
        } else {
            return false;
        }
        if (output.size() > Registry::max_field_bytes) {
            return false;
        }
    }
    return true;
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return fields;
}

DecodeResult decode_failure(Error error, const char* message) {
    return {{error, message}, {}};
}

}  // namespace

Status Registry::add(Entry entry) {
    if (!valid_entry(entry)) {
        return failure(Error::InvalidArgument, "Invalid entry fields");
    }
    if (entries_.size() >= max_entries) {
        return failure(Error::CapacityExceeded, "Entry limit reached");
    }
    if (find(entry.id) != nullptr) {
        return failure(Error::DuplicateId, "Entry ID already exists");
    }

    entries_.push_back(std::move(entry));
    clear_history();
    announce(AccessibilityAction::EntryAdded, 1, "Programmer entry added");
    return {};
}

Status Registry::remove(std::string_view id) {
    const auto entry = std::find_if(entries_.begin(), entries_.end(),
                                    [id](const Entry& candidate) {
                                        return candidate.id == id;
                                    });
    if (entry == entries_.end()) {
        return failure(Error::NotFound, "Entry ID was not found");
    }

    const std::string removed_id = entry->id;
    entries_.erase(entry);
    selected_ids_.erase(
        std::remove(selected_ids_.begin(), selected_ids_.end(), removed_id),
        selected_ids_.end());
    clear_history();
    announce(AccessibilityAction::EntryRemoved, 1, "Programmer entry removed");
    return {};
}

const Entry* Registry::find(std::string_view id) const noexcept {
    const auto entry = std::find_if(entries_.begin(), entries_.end(),
                                    [id](const Entry& candidate) {
                                        return candidate.id == id;
                                    });
    return entry == entries_.end() ? nullptr : &*entry;
}

Status Registry::set_selection(const std::vector<std::string>& ids) {
    std::set<std::string> requested;
    for (const std::string& id : ids) {
        if (find(id) == nullptr) {
            return failure(Error::NotFound, "Selection contains an unknown ID");
        }
        requested.insert(id);
    }

    std::vector<std::string> normalized;
    normalized.reserve(requested.size());
    for (const Entry& entry : entries_) {
        if (requested.count(entry.id) != 0U) {
            normalized.push_back(entry.id);
        }
    }
    if (normalized == selected_ids_) {
        return {};
    }

    selected_ids_ = std::move(normalized);
    announce(AccessibilityAction::SelectionChanged, selected_ids_.size(),
             "Programmer selection changed");
    return {};
}

Status Registry::select(std::string_view id, bool selected) {
    if (find(id) == nullptr) {
        return failure(Error::NotFound, "Entry ID was not found");
    }

    std::vector<std::string> next = selected_ids_;
    const auto current = std::find(next.begin(), next.end(), id);
    if (selected && current == next.end()) {
        next.emplace_back(id);
    } else if (!selected && current != next.end()) {
        next.erase(current);
    }
    return set_selection(next);
}

void Registry::clear_selection() {
    (void)set_selection({});
}

Status Registry::apply_selected(const BatchOperation& operation) {
    return apply_batch(selected_ids_, operation);
}

Status Registry::apply_batch(const std::vector<std::string>& ids,
                             const BatchOperation& operation) {
    if (ids.empty()) {
        return failure(Error::EmptySelection, "No entries were selected");
    }
    if (operation.kind != BatchKind::SetValue &&
        operation.kind != BatchKind::ClearValue) {
        return failure(Error::InvalidArgument, "Unknown batch operation");
    }
    if (operation.kind == BatchKind::SetValue &&
        operation.value.size() > max_field_bytes) {
        return failure(Error::InvalidArgument, "Value exceeds field limit");
    }

    std::set<std::string> requested;
    for (const std::string& id : ids) {
        if (find(id) == nullptr) {
            return failure(Error::NotFound, "Batch contains an unknown ID");
        }
        requested.insert(id);
    }

    std::vector<Entry*> targets;
    targets.reserve(requested.size());
    for (Entry& entry : entries_) {
        if (requested.count(entry.id) == 0U) {
            continue;
        }
        if (!entry.enabled) {
            return failure(Error::Disabled, "Batch contains a disabled entry");
        }
        if (!entry.writable) {
            return failure(Error::ReadOnly, "Batch contains a read-only entry");
        }
        targets.push_back(&entry);
    }

    std::size_t changed = 0;
    for (const Entry* entry : targets) {
        const std::string& desired =
            operation.kind == BatchKind::SetValue
                ? operation.value
                : std::string{};
        if (entry->value != desired) {
            ++changed;
        }
    }
    if (changed == 0) {
        return {};
    }

    undo_.push_back(entries_);
    if (undo_.size() > history_limit) {
        undo_.erase(undo_.begin());
    }
    redo_.clear();

    for (Entry* entry : targets) {
        if (operation.kind == BatchKind::SetValue) {
            entry->value = operation.value;
        } else {
            entry->value.clear();
        }
    }
    announce(AccessibilityAction::ValuesChanged, changed,
             "Programmer values updated");
    return {};
}

Status Registry::undo() {
    if (undo_.empty()) {
        return failure(Error::NoHistory, "Nothing to undo");
    }
    redo_.push_back(entries_);
    entries_ = std::move(undo_.back());
    undo_.pop_back();
    if (redo_.size() > history_limit) {
        redo_.erase(redo_.begin());
    }
    announce(AccessibilityAction::Undone, entries_.size(),
             "Programmer change undone");
    return {};
}

Status Registry::redo() {
    if (redo_.empty()) {
        return failure(Error::NoHistory, "Nothing to redo");
    }
    undo_.push_back(entries_);
    entries_ = std::move(redo_.back());
    redo_.pop_back();
    if (undo_.size() > history_limit) {
        undo_.erase(undo_.begin());
    }
    announce(AccessibilityAction::Redone, entries_.size(),
             "Programmer change redone");
    return {};
}

std::vector<Entry> Registry::search(const SearchFilter& filter) const {
    const std::string query = ascii_lower(filter.query);
    std::set<std::string> selected;
    if (filter.selected_only) {
        selected.insert(selected_ids_.begin(), selected_ids_.end());
    }

    std::vector<Entry> matches;
    for (const Entry& entry : entries_) {
        if (!filter.include_disabled && !entry.enabled) {
            continue;
        }
        if (!filter.category.empty() && entry.category != filter.category) {
            continue;
        }
        if (filter.selected_only && selected.count(entry.id) == 0U) {
            continue;
        }
        const bool matches_query =
            query.empty() ||
            ascii_lower(entry.id).find(query) != std::string::npos ||
            ascii_lower(entry.label).find(query) != std::string::npos ||
            ascii_lower(entry.category).find(query) != std::string::npos ||
            ascii_lower(entry.value).find(query) != std::string::npos;
        if (matches_query) {
            matches.push_back(entry);
        }
    }
    return matches;
}

std::string Registry::accessible_name(std::string_view id) const {
    const Entry* entry = find(id);
    if (entry == nullptr) {
        return {};
    }
    return entry->label.empty() ? entry->id : entry->label;
}

void Registry::set_accessibility_hook(AccessibilityHook hook) {
    accessibility_hook_ = std::move(hook);
}

void Registry::announce(AccessibilityAction action, std::size_t count,
                        std::string message) const noexcept {
    if (!accessibility_hook_) {
        return;
    }
    try {
        accessibility_hook_({action, count, std::move(message)});
    } catch (...) {
        // Accessibility clients must not interrupt model operations.
    }
}

void Registry::clear_history() noexcept {
    undo_.clear();
    redo_.clear();
}

std::string Registry::encode_profile() const {
    std::string encoded = "LUMEN-PROGINTER\t1\n";
    for (const Entry& entry : entries_) {
        encoded += "E\t";
        append_encoded(entry.id, encoded);
        encoded.push_back('\t');
        append_encoded(entry.label, encoded);
        encoded.push_back('\t');
        append_encoded(entry.value, encoded);
        encoded.push_back('\t');
        append_encoded(entry.category, encoded);
        encoded.push_back('\t');
        encoded.push_back(entry.enabled ? '1' : '0');
        encoded.push_back('\t');
        encoded.push_back(entry.writable ? '1' : '0');
        encoded.push_back('\n');
    }
    for (const std::string& id : selected_ids_) {
        encoded += "S\t";
        append_encoded(id, encoded);
        encoded.push_back('\n');
    }
    return encoded;
}

DecodeResult Registry::decode_profile(std::string_view encoded) {
    constexpr std::string_view prefix = "LUMEN-PROGINTER\t";
    if (encoded.size() > max_profile_bytes) {
        return decode_failure(Error::CapacityExceeded,
                              "Profile exceeds size limit");
    }

    const std::size_t header_end = encoded.find('\n');
    if (header_end == std::string_view::npos) {
        return decode_failure(Error::MalformedProfile,
                              "Profile header is incomplete");
    }
    const std::string_view header = encoded.substr(0, header_end);
    if (header.substr(0, prefix.size()) != prefix) {
        return decode_failure(Error::MalformedProfile,
                              "Profile header is invalid");
    }
    if (header.substr(prefix.size()) != "1") {
        return decode_failure(Error::UnsupportedVersion,
                              "Profile version is unsupported");
    }
    if (encoded.empty() || encoded.back() != '\n') {
        return decode_failure(Error::MalformedProfile,
                              "Profile must end with a newline");
    }

    Profile profile;
    std::set<std::string> ids;
    std::set<std::string> selected;
    bool saw_selection = false;
    std::size_t position = header_end + 1;

    while (position < encoded.size()) {
        const std::size_t line_end = encoded.find('\n', position);
        if (line_end == std::string_view::npos) {
            return decode_failure(Error::MalformedProfile,
                                  "Profile record is incomplete");
        }
        const std::string_view line =
            encoded.substr(position, line_end - position);
        position = line_end + 1;
        if (line.empty()) {
            return decode_failure(Error::MalformedProfile,
                                  "Profile contains an empty record");
        }

        const std::vector<std::string_view> fields = split_tabs(line);
        if (fields[0] == "E") {
            if (saw_selection || fields.size() != 7U ||
                profile.entries.size() >= max_entries ||
                (fields[5] != "0" && fields[5] != "1") ||
                (fields[6] != "0" && fields[6] != "1")) {
                return decode_failure(Error::MalformedProfile,
                                      "Entry record is invalid");
            }

            Entry entry;
            if (!decode_field(fields[1], entry.id) ||
                !decode_field(fields[2], entry.label) ||
                !decode_field(fields[3], entry.value) ||
                !decode_field(fields[4], entry.category) ||
                !valid_entry(entry)) {
                return decode_failure(Error::MalformedProfile,
                                      "Entry field encoding is invalid");
            }
            if (!ids.insert(entry.id).second) {
                return decode_failure(Error::MalformedProfile,
                                      "Profile contains duplicate IDs");
            }
            entry.enabled = fields[5] == "1";
            entry.writable = fields[6] == "1";
            profile.entries.push_back(std::move(entry));
        } else if (fields[0] == "S") {
            saw_selection = true;
            if (fields.size() != 2U ||
                profile.selected_ids.size() >= max_entries) {
                return decode_failure(Error::MalformedProfile,
                                      "Selection record is invalid");
            }
            std::string id;
            if (!decode_field(fields[1], id) || id.empty() ||
                !selected.insert(id).second) {
                return decode_failure(Error::MalformedProfile,
                                      "Selection ID is invalid");
            }
            profile.selected_ids.push_back(std::move(id));
        } else {
            return decode_failure(Error::MalformedProfile,
                                  "Unknown profile record");
        }
    }

    for (const std::string& id : profile.selected_ids) {
        if (ids.count(id) == 0U) {
            return decode_failure(Error::MalformedProfile,
                                  "Selection refers to an unknown ID");
        }
    }
    return {{}, std::move(profile)};
}

Status Registry::load_profile(Profile profile) {
    if (profile.entries.size() > max_entries) {
        return failure(Error::CapacityExceeded, "Entry limit reached");
    }

    std::set<std::string> ids;
    for (const Entry& entry : profile.entries) {
        if (!valid_entry(entry)) {
            return failure(Error::InvalidArgument, "Invalid profile entry");
        }
        if (!ids.insert(entry.id).second) {
            return failure(Error::DuplicateId, "Profile contains duplicate IDs");
        }
    }

    std::set<std::string> selected;
    for (const std::string& id : profile.selected_ids) {
        if (ids.count(id) == 0U) {
            return failure(Error::NotFound,
                           "Profile selection contains an unknown ID");
        }
        if (!selected.insert(id).second) {
            return failure(Error::InvalidArgument,
                           "Profile selection contains duplicate IDs");
        }
    }

    std::vector<std::string> normalized_selection;
    normalized_selection.reserve(selected.size());
    for (const Entry& entry : profile.entries) {
        if (selected.count(entry.id) != 0U) {
            normalized_selection.push_back(entry.id);
        }
    }

    entries_ = std::move(profile.entries);
    selected_ids_ = std::move(normalized_selection);
    clear_history();
    announce(AccessibilityAction::ProfileLoaded, entries_.size(),
             "Programmer profile loaded");
    return {};
}

}  // namespace lumen::proginter
