#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::patchinter {

struct PatchEntry {
    std::string id;
    std::string label;
    std::string fixtureProfile;
    std::uint32_t universe = 1;
    std::uint16_t address = 1;
    std::uint16_t channels = 1;
    bool enabled = true;

    bool operator==(const PatchEntry&) const = default;
};

struct PatchProfile {
    std::string name;
    std::vector<PatchEntry> entries;

    bool operator==(const PatchProfile&) const = default;
};

struct PatchFilter {
    std::string text;
    std::optional<std::uint32_t> universe;
    std::optional<bool> enabled;

    bool operator==(const PatchFilter&) const = default;
};

struct PatchEdit {
    std::optional<std::uint32_t> universe;
    std::optional<std::uint16_t> address;
    std::optional<std::uint16_t> channels;
    std::optional<bool> enabled;
};

struct PatchChange {
    std::string id;
    PatchEdit edit;
};

enum class AccessibilityAction : std::uint8_t {
    FocusPrevious,
    FocusNext,
    ToggleFocusedSelection,
    SelectAllVisible,
    ClearSelection
};

enum class AccessibilityEventKind : std::uint8_t {
    EntryAdded,
    EntryRemoved,
    FocusChanged,
    SelectionChanged,
    FilterChanged,
    BatchApplied,
    ProfileLoaded
};

struct AccessibilityEvent {
    AccessibilityEventKind kind;
    std::string entryId;
    std::string message;
    std::size_t selectedCount = 0;
    std::size_t visibleCount = 0;
};

using AccessibilityHook = std::function<void(const AccessibilityEvent&)>;

struct AccessibilitySnapshot {
    std::optional<std::string> focusedEntryId;
    std::size_t selectedCount = 0;
    std::size_t visibleCount = 0;
    std::string summary;
    std::vector<AccessibilityAction> availableActions;
};

bool validatePatchEntry(const PatchEntry& entry, std::string* error = nullptr);
bool validatePatchProfile(const PatchProfile& profile, std::string* error = nullptr);

std::string encodeProfile(const PatchProfile& profile, std::string* error = nullptr);
std::optional<PatchProfile> decodeProfile(
    std::string_view encoded,
    std::string* error = nullptr);

class PatchInteractionRegistry {
public:
    explicit PatchInteractionRegistry(AccessibilityHook hook = {});

    void setAccessibilityHook(AccessibilityHook hook);

    bool add(PatchEntry entry, std::string* error = nullptr);
    bool remove(std::string_view id, std::string* error = nullptr);
    bool removeSelection();

    bool setFilter(PatchFilter filter);
    const PatchFilter& filter() const;

    std::vector<PatchEntry> entries() const;
    std::vector<PatchEntry> visibleEntries() const;
    std::size_t visibleCount() const;
    std::optional<PatchEntry> entry(std::string_view id) const;

    bool focus(std::string_view id);
    bool focusNext();
    bool focusPrevious();
    std::optional<std::string> focusedEntryId() const;

    bool setSelected(std::string_view id, bool selected);
    bool toggleFocusedSelection();
    bool selectAllVisible();
    void clearSelection();
    bool isSelected(std::string_view id) const;
    std::vector<std::string> selectedIds() const;

    bool applyBatch(const std::vector<PatchChange>& changes, std::string* error = nullptr);
    bool applySelection(const PatchEdit& edit, std::string* error = nullptr);

    PatchProfile exportProfile(std::string name) const;
    bool loadProfile(const PatchProfile& profile, std::string* error = nullptr);

    AccessibilitySnapshot accessibility() const;

private:
    bool isVisible(const PatchEntry& entry) const;
    void emitEvent(
        AccessibilityEventKind kind,
        std::string entryId,
        std::string message) const;

    std::vector<PatchEntry> entries_;
    std::set<std::string, std::less<>> selected_;
    std::optional<std::string> focusedId_;
    PatchFilter filter_;
    AccessibilityHook accessibilityHook_;
};

} // namespace lumen::patchinter
