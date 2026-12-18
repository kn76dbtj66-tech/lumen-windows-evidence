#include "lumen/patchinter/patchinter.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace lumen::patchinter {
namespace {

void assignError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool isSafeEncodedByte(unsigned char value) {
    return (value >= 'a' && value <= 'z') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') ||
           value == ' ' || value == '-' || value == '_' || value == '.';
}

char asciiFold(char value) {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value - 'A' + 'a');
    }
    return value;
}

bool containsAsciiFold(std::string_view text, std::string_view query) {
    if (query.empty()) {
        return true;
    }
    if (query.size() > text.size()) {
        return false;
    }

    const std::size_t lastStart = text.size() - query.size();
    for (std::size_t start = 0; start <= lastStart; ++start) {
        bool matches = true;
        for (std::size_t offset = 0; offset < query.size(); ++offset) {
            if (asciiFold(text[start + offset]) != asciiFold(query[offset])) {
                matches = false;
                break;
            }
        }
        if (matches) {
            return true;
        }
    }
    return false;
}

bool validateEntryImpl(const PatchEntry& entry, std::string* error) {
    if (entry.id.empty()) {
        assignError(error, "Patch entry id must not be empty.");
        return false;
    }
    if (entry.label.empty()) {
        assignError(error, "Patch entry label must not be empty.");
        return false;
    }
    if (entry.universe == 0) {
        assignError(error, "Universe must be at least 1.");
        return false;
    }
    if (entry.address == 0 || entry.address > 512) {
        assignError(error, "Address must be between 1 and 512.");
        return false;
    }
    if (entry.channels == 0 || entry.channels > 512) {
        assignError(error, "Channel count must be between 1 and 512.");
        return false;
    }

    const std::uint32_t end =
        static_cast<std::uint32_t>(entry.address) +
        static_cast<std::uint32_t>(entry.channels) - 1U;
    if (end > 512U) {
        assignError(error, "Patch range must fit within one universe.");
        return false;
    }
    return true;
}

bool validateEntries(const std::vector<PatchEntry>& entries, std::string* error) {
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (!validateEntryImpl(entries[i], error)) {
            return false;
        }

        const std::uint32_t startI = entries[i].address;
        const std::uint32_t endI =
            startI + static_cast<std::uint32_t>(entries[i].channels) - 1U;

        for (std::size_t j = 0; j < i; ++j) {
            if (entries[i].id == entries[j].id) {
                assignError(error, "Patch entry ids must be unique.");
                return false;
            }
            if (entries[i].universe != entries[j].universe) {
                continue;
            }

            const std::uint32_t startJ = entries[j].address;
            const std::uint32_t endJ =
                startJ + static_cast<std::uint32_t>(entries[j].channels) - 1U;
            if (startI <= endJ && startJ <= endI) {
                assignError(error, "Patch ranges must not overlap within a universe.");
                return false;
            }
        }
    }
    return true;
}

std::string encodeField(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    result.reserve(value.size());

    for (const char byte : value) {
        const auto unsignedByte = static_cast<unsigned char>(byte);
        if (isSafeEncodedByte(unsignedByte)) {
            result.push_back(byte);
        } else {
            result.push_back('%');
            result.push_back(hex[(unsignedByte >> 4U) & 0x0FU]);
            result.push_back(hex[unsignedByte & 0x0FU]);
        }
    }
    return result;
}

int hexValue(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return -1;
}

bool decodeField(std::string_view encoded, std::string& decoded) {
    decoded.clear();
    decoded.reserve(encoded.size());

    for (std::size_t i = 0; i < encoded.size(); ++i) {
        const auto byte = static_cast<unsigned char>(encoded[i]);
        if (encoded[i] != '%') {
            if (!isSafeEncodedByte(byte)) {
                return false;
            }
            decoded.push_back(encoded[i]);
            continue;
        }

        if (i + 2 >= encoded.size()) {
            return false;
        }
        const int high = hexValue(encoded[i + 1]);
        const int low = hexValue(encoded[i + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        decoded.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return true;
}

std::vector<std::string_view> splitFields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;

    while (true) {
        const std::size_t end = line.find('\t', start);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

std::vector<std::string_view> splitLines(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;

    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

bool parseUnsigned(std::string_view text, std::uint32_t maximum, std::uint32_t& value) {
    if (text.empty()) {
        return false;
    }

    std::uint32_t parsed = 0;
    const char* const begin = text.data();
    const char* const end = begin + text.size();
    const auto result = std::from_chars(begin, end, parsed, 10);
    if (result.ec != std::errc{} || result.ptr != end || parsed > maximum) {
        return false;
    }
    value = parsed;
    return true;
}

std::size_t findEntryIndex(
    const std::vector<PatchEntry>& entries,
    std::string_view id) {
    const auto found = std::lower_bound(
        entries.begin(),
        entries.end(),
        id,
        [](const PatchEntry& entry, std::string_view key) {
            return std::string_view(entry.id) < key;
        });

    if (found == entries.end() || std::string_view(found->id) != id) {
        return entries.size();
    }
    return static_cast<std::size_t>(found - entries.begin());
}

} // namespace

bool validatePatchEntry(const PatchEntry& entry, std::string* error) {
    const bool valid = validateEntryImpl(entry, error);
    if (valid) {
        assignError(error, std::string{});
    }
    return valid;
}

bool validatePatchProfile(const PatchProfile& profile, std::string* error) {
    if (profile.name.empty()) {
        assignError(error, "Profile name must not be empty.");
        return false;
    }
    if (!validateEntries(profile.entries, error)) {
        return false;
    }
    assignError(error, std::string{});
    return true;
}

std::string encodeProfile(const PatchProfile& profile, std::string* error) {
    if (!validatePatchProfile(profile, error)) {
        return {};
    }

    std::string encoded = "LUMEN_PATCH_PROFILE\t1\nP\t";
    encoded += encodeField(profile.name);
    encoded.push_back('\n');

    for (const PatchEntry& entry : profile.entries) {
        encoded += "E\t";
        encoded += encodeField(entry.id);
        encoded.push_back('\t');
        encoded += encodeField(entry.label);
        encoded.push_back('\t');
        encoded += encodeField(entry.fixtureProfile);
        encoded.push_back('\t');
        encoded += std::to_string(entry.universe);
        encoded.push_back('\t');
        encoded += std::to_string(entry.address);
        encoded.push_back('\t');
        encoded += std::to_string(entry.channels);
        encoded.push_back('\t');
        encoded.push_back(entry.enabled ? '1' : '0');
        encoded.push_back('\n');
    }

    assignError(error, std::string{});
    return encoded;
}

std::optional<PatchProfile> decodeProfile(
    std::string_view encoded,
    std::string* error) {
    const auto fail = [error](std::string message) -> std::optional<PatchProfile> {
        assignError(error, std::move(message));
        return std::nullopt;
    };

    const std::vector<std::string_view> lines = splitLines(encoded);
    if (lines.size() < 2 || lines[0] != "LUMEN_PATCH_PROFILE\t1") {
        return fail("Unsupported or malformed patch profile header.");
    }

    const std::vector<std::string_view> profileFields = splitFields(lines[1]);
    std::string profileName;
    if (profileFields.size() != 2 || profileFields[0] != "P" ||
        !decodeField(profileFields[1], profileName) || profileName.empty()) {
        return fail("Malformed patch profile name.");
    }

    PatchProfile profile;
    profile.name = std::move(profileName);

    for (std::size_t i = 2; i < lines.size(); ++i) {
        const std::vector<std::string_view> fields = splitFields(lines[i]);
        if (fields.size() != 8 || fields[0] != "E") {
            return fail("Malformed patch entry record.");
        }

        PatchEntry entry;
        if (!decodeField(fields[1], entry.id) ||
            !decodeField(fields[2], entry.label) ||
            !decodeField(fields[3], entry.fixtureProfile)) {
            return fail("Malformed escaped patch entry text.");
        }

        std::uint32_t address = 0;
        std::uint32_t channels = 0;
        if (!parseUnsigned(fields[4], UINT32_MAX, entry.universe) ||
            !parseUnsigned(fields[5], 512U, address) ||
            !parseUnsigned(fields[6], 512U, channels) ||
            (fields[7] != "0" && fields[7] != "1")) {
            return fail("Malformed numeric patch entry field.");
        }

        entry.address = static_cast<std::uint16_t>(address);
        entry.channels = static_cast<std::uint16_t>(channels);
        entry.enabled = fields[7] == "1";
        profile.entries.push_back(std::move(entry));
    }

    if (!validatePatchProfile(profile, error)) {
        return std::nullopt;
    }
    assignError(error, std::string{});
    return profile;
}

PatchInteractionRegistry::PatchInteractionRegistry(AccessibilityHook hook)
    : accessibilityHook_(std::move(hook)) {}

void PatchInteractionRegistry::setAccessibilityHook(AccessibilityHook hook) {
    accessibilityHook_ = std::move(hook);
}

bool PatchInteractionRegistry::add(PatchEntry entry, std::string* error) {
    std::vector<PatchEntry> candidate = entries_;
    candidate.push_back(std::move(entry));
    if (!validateEntries(candidate, error)) {
        return false;
    }

    std::sort(candidate.begin(), candidate.end(), [](const PatchEntry& left, const PatchEntry& right) {
        return left.id < right.id;
    });
    const std::string addedId = candidate[
        findEntryIndex(candidate, candidate.back().id)].id;
    entries_.swap(candidate);

    assignError(error, std::string{});
    emitEvent(AccessibilityEventKind::EntryAdded, addedId, "Patch entry added.");
    return true;
}

bool PatchInteractionRegistry::remove(std::string_view id, std::string* error) {
    const std::size_t index = findEntryIndex(entries_, id);
    if (index == entries_.size()) {
        assignError(error, "Patch entry was not found.");
        return false;
    }

    const std::string removedId = entries_[index].id;
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(index));

    const bool selectionChanged = selected_.erase(removedId) != 0;
    const bool focusChanged = focusedId_ && *focusedId_ == removedId;
    if (focusChanged) {
        focusedId_.reset();
    }

    assignError(error, std::string{});
    emitEvent(AccessibilityEventKind::EntryRemoved, removedId, "Patch entry removed.");
    if (selectionChanged) {
        emitEvent(
            AccessibilityEventKind::SelectionChanged,
            removedId,
            std::to_string(selected_.size()) + " patch entries selected.");
    }
    if (focusChanged) {
        emitEvent(AccessibilityEventKind::FocusChanged, {}, "Patch focus cleared.");
    }
    return true;
}

bool PatchInteractionRegistry::removeSelection() {
    if (selected_.empty()) {
        return false;
    }

    const std::size_t removedCount = selected_.size();
    const bool focusChanged =
        focusedId_ && selected_.find(*focusedId_) != selected_.end();

    entries_.erase(
        std::remove_if(
            entries_.begin(),
            entries_.end(),
            [this](const PatchEntry& entry) {
                return selected_.find(entry.id) != selected_.end();
            }),
        entries_.end());

    selected_.clear();
    if (focusChanged) {
        focusedId_.reset();
    }

    emitEvent(
        AccessibilityEventKind::EntryRemoved,
        {},
        "Removed " + std::to_string(removedCount) + " patch entries.");
    emitEvent(
        AccessibilityEventKind::SelectionChanged,
        {},
        "0 patch entries selected.");
    if (focusChanged) {
        emitEvent(AccessibilityEventKind::FocusChanged, {}, "Patch focus cleared.");
    }
    return true;
}

bool PatchInteractionRegistry::setFilter(PatchFilter filter) {
    if (filter_ == filter) {
        return false;
    }
    filter_ = std::move(filter);

    if (focusedId_) {
        const std::size_t index = findEntryIndex(entries_, *focusedId_);
        if (index == entries_.size() || !isVisible(entries_[index])) {
            focusedId_.reset();
            emitEvent(AccessibilityEventKind::FocusChanged, {}, "Patch focus cleared.");
        }
    }

    emitEvent(
        AccessibilityEventKind::FilterChanged,
        {},
        "Patch filter updated. " + std::to_string(visibleCount()) + " entries visible.");
    return true;
}

const PatchFilter& PatchInteractionRegistry::filter() const {
    return filter_;
}

std::vector<PatchEntry> PatchInteractionRegistry::entries() const {
    return entries_;
}

std::vector<PatchEntry> PatchInteractionRegistry::visibleEntries() const {
    std::vector<PatchEntry> visible;
    for (const PatchEntry& entry : entries_) {
        if (isVisible(entry)) {
            visible.push_back(entry);
        }
    }
    return visible;
}

std::size_t PatchInteractionRegistry::visibleCount() const {
    std::size_t count = 0;
    for (const PatchEntry& entry : entries_) {
        if (isVisible(entry)) {
            ++count;
        }
    }
    return count;
}

std::optional<PatchEntry> PatchInteractionRegistry::entry(std::string_view id) const {
    const std::size_t index = findEntryIndex(entries_, id);
    if (index == entries_.size()) {
        return std::nullopt;
    }
    return entries_[index];
}

bool PatchInteractionRegistry::focus(std::string_view id) {
    const std::size_t index = findEntryIndex(entries_, id);
    if (index == entries_.size() || !isVisible(entries_[index])) {
        return false;
    }
    if (focusedId_ && *focusedId_ == id) {
        return true;
    }

    focusedId_ = std::string(id);
    emitEvent(
        AccessibilityEventKind::FocusChanged,
        *focusedId_,
        "Focused patch entry: " + entries_[index].label + ".");
    return true;
}

bool PatchInteractionRegistry::focusNext() {
    const std::vector<PatchEntry> visible = visibleEntries();
    if (visible.empty()) {
        return false;
    }

    std::size_t target = 0;
    if (focusedId_) {
        const auto found = std::find_if(
            visible.begin(),
            visible.end(),
            [this](const PatchEntry& entry) {
                return entry.id == *focusedId_;
            });
        if (found != visible.end()) {
            target = (static_cast<std::size_t>(found - visible.begin()) + 1U) %
                     visible.size();
        }
    }
    return focus(visible[target].id);
}

bool PatchInteractionRegistry::focusPrevious() {
    const std::vector<PatchEntry> visible = visibleEntries();
    if (visible.empty()) {
        return false;
    }

    std::size_t target = visible.size() - 1U;
    if (focusedId_) {
        const auto found = std::find_if(
            visible.begin(),
            visible.end(),
            [this](const PatchEntry& entry) {
                return entry.id == *focusedId_;
            });
        if (found != visible.end()) {
            const std::size_t current =
                static_cast<std::size_t>(found - visible.begin());
            target = current == 0 ? visible.size() - 1U : current - 1U;
        }
    }
    return focus(visible[target].id);
}

std::optional<std::string> PatchInteractionRegistry::focusedEntryId() const {
    return focusedId_;
}

bool PatchInteractionRegistry::setSelected(std::string_view id, bool selected) {
    const std::size_t index = findEntryIndex(entries_, id);
    if (index == entries_.size()) {
        return false;
    }
    if (selected && !isVisible(entries_[index])) {
        return false;
    }

    const std::string key(id);
    bool changed = false;
    if (selected) {
        changed = selected_.insert(key).second;
    } else {
        changed = selected_.erase(key) != 0;
    }
    if (changed) {
        emitEvent(
            AccessibilityEventKind::SelectionChanged,
            key,
            std::to_string(selected_.size()) + " patch entries selected.");
    }
    return changed;
}

bool PatchInteractionRegistry::toggleFocusedSelection() {
    if (!focusedId_) {
        return false;
    }
    const std::string id = *focusedId_;
    const bool selected = selected_.find(id) != selected_.end();
    if (selected) {
        return setSelected(id, false);
    }
    return setSelected(id, true);
}

bool PatchInteractionRegistry::selectAllVisible() {
    bool changed = false;
    for (const PatchEntry& entry : entries_) {
        if (isVisible(entry)) {
            changed = selected_.insert(entry.id).second || changed;
        }
    }
    if (changed) {
        emitEvent(
            AccessibilityEventKind::SelectionChanged,
            {},
            std::to_string(selected_.size()) + " patch entries selected.");
    }
    return changed;
}

void PatchInteractionRegistry::clearSelection() {
    if (selected_.empty()) {
        return;
    }
    selected_.clear();
    emitEvent(
        AccessibilityEventKind::SelectionChanged,
        {},
        "0 patch entries selected.");
}

bool PatchInteractionRegistry::isSelected(std::string_view id) const {
    return selected_.find(std::string(id)) != selected_.end();
}

std::vector<std::string> PatchInteractionRegistry::selectedIds() const {
    return {selected_.begin(), selected_.end()};
}

bool PatchInteractionRegistry::applyBatch(
    const std::vector<PatchChange>& changes,
    std::string* error) {
    if (changes.empty()) {
        assignError(error, "Batch must contain at least one patch change.");
        return false;
    }

    std::vector<PatchEntry> candidate = entries_;
    std::set<std::string, std::less<>> changedIds;

    for (const PatchChange& change : changes) {
        if (!change.edit.universe && !change.edit.address &&
            !change.edit.channels && !change.edit.enabled) {
            assignError(error, "Each patch change must set at least one field.");
            return false;
        }
        if (!changedIds.insert(change.id).second) {
            assignError(error, "A patch entry may appear only once in a batch.");
            return false;
        }

        const std::size_t index = findEntryIndex(candidate, change.id);
        if (index == candidate.size()) {
            assignError(error, "Patch entry in batch was not found.");
            return false;
        }

        PatchEntry& entry = candidate[index];
        if (change.edit.universe) {
            entry.universe = *change.edit.universe;
        }
        if (change.edit.address) {
            entry.address = *change.edit.address;
        }
        if (change.edit.channels) {
            entry.channels = *change.edit.channels;
        }
        if (change.edit.enabled) {
            entry.enabled = *change.edit.enabled;
        }
    }

    if (!validateEntries(candidate, error)) {
        return false;
    }

    entries_.swap(candidate);
    assignError(error, std::string{});
    emitEvent(
        AccessibilityEventKind::BatchApplied,
        {},
        "Updated " + std::to_string(changes.size()) + " patch entries.");
    return true;
}

bool PatchInteractionRegistry::applySelection(
    const PatchEdit& edit,
    std::string* error) {
    if (selected_.empty()) {
        assignError(error, "No patch entries are selected.");
        return false;
    }

    std::vector<PatchChange> changes;
    changes.reserve(selected_.size());
    for (const std::string& id : selected_) {
        changes.push_back(PatchChange{id, edit});
    }
    return applyBatch(changes, error);
}

PatchProfile PatchInteractionRegistry::exportProfile(std::string name) const {
    return PatchProfile{std::move(name), entries_};
}

bool PatchInteractionRegistry::loadProfile(
    const PatchProfile& profile,
    std::string* error) {
    if (!validatePatchProfile(profile, error)) {
        return false;
    }

    std::vector<PatchEntry> candidate = profile.entries;
    std::sort(candidate.begin(), candidate.end(), [](const PatchEntry& left, const PatchEntry& right) {
        return left.id < right.id;
    });

    const bool selectionChanged = !selected_.empty();
    const bool focusChanged = focusedId_.has_value();
    entries_.swap(candidate);
    selected_.clear();
    focusedId_.reset();

    assignError(error, std::string{});
    emitEvent(AccessibilityEventKind::ProfileLoaded, {}, "Patch profile loaded.");
    if (selectionChanged) {
        emitEvent(
            AccessibilityEventKind::SelectionChanged,
            {},
            "0 patch entries selected.");
    }
    if (focusChanged) {
        emitEvent(AccessibilityEventKind::FocusChanged, {}, "Patch focus cleared.");
    }
    return true;
}

AccessibilitySnapshot PatchInteractionRegistry::accessibility() const {
    AccessibilitySnapshot snapshot;
    snapshot.focusedEntryId = focusedId_;
    snapshot.selectedCount = selected_.size();
    snapshot.visibleCount = visibleCount();
    snapshot.summary =
        std::to_string(snapshot.visibleCount) + " patch entries visible; " +
        std::to_string(snapshot.selectedCount) + " selected.";

    if (focusedId_) {
        const std::size_t index = findEntryIndex(entries_, *focusedId_);
        if (index != entries_.size()) {
            snapshot.summary += " Focused: " + entries_[index].label + ".";
        }
    }

    if (snapshot.visibleCount != 0) {
        snapshot.availableActions.push_back(AccessibilityAction::FocusPrevious);
        snapshot.availableActions.push_back(AccessibilityAction::FocusNext);
        snapshot.availableActions.push_back(AccessibilityAction::SelectAllVisible);
    }
    if (focusedId_) {
        snapshot.availableActions.push_back(
            AccessibilityAction::ToggleFocusedSelection);
    }
    if (!selected_.empty()) {
        snapshot.availableActions.push_back(AccessibilityAction::ClearSelection);
    }
    return snapshot;
}

bool PatchInteractionRegistry::isVisible(const PatchEntry& entry) const {
    if (filter_.universe && entry.universe != *filter_.universe) {
        return false;
    }
    if (filter_.enabled && entry.enabled != *filter_.enabled) {
        return false;
    }
    if (filter_.text.empty()) {
        return true;
    }

    return containsAsciiFold(entry.id, filter_.text) ||
           containsAsciiFold(entry.label, filter_.text) ||
           containsAsciiFold(entry.fixtureProfile, filter_.text);
}

void PatchInteractionRegistry::emitEvent(
    AccessibilityEventKind kind,
    std::string entryId,
    std::string message) const {
    if (!accessibilityHook_) {
        return;
    }

    accessibilityHook_(AccessibilityEvent{
        kind,
        std::move(entryId),
        std::move(message),
        selected_.size(),
        visibleCount()});
}

} // namespace lumen::patchinter
