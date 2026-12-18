#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::proginter {

struct Entry {
    std::string id;
    std::string label;
    std::string value;
    std::string category;
    bool enabled{true};
    bool writable{true};

    bool operator==(const Entry&) const = default;
};

enum class Error {
    None,
    InvalidArgument,
    DuplicateId,
    NotFound,
    EmptySelection,
    ReadOnly,
    Disabled,
    CapacityExceeded,
    NoHistory,
    MalformedProfile,
    UnsupportedVersion
};

struct Status {
    Error error{Error::None};
    std::string message;

    explicit operator bool() const noexcept { return error == Error::None; }
};

enum class BatchKind {
    SetValue,
    ClearValue
};

struct BatchOperation {
    BatchKind kind{BatchKind::SetValue};
    std::string value;
};

struct SearchFilter {
    std::string query;
    std::string category;
    bool selected_only{false};
    bool include_disabled{true};
};

enum class AccessibilityAction {
    EntryAdded,
    EntryRemoved,
    SelectionChanged,
    ValuesChanged,
    Undone,
    Redone,
    ProfileLoaded
};

struct AccessibilityEvent {
    AccessibilityAction action{AccessibilityAction::ValuesChanged};
    std::size_t target_count{0};
    std::string message;
};

using AccessibilityHook = std::function<void(const AccessibilityEvent&)>;

struct Profile {
    std::vector<Entry> entries;
    std::vector<std::string> selected_ids;
};

struct DecodeResult {
    Status status;
    Profile profile;
};

class Registry {
public:
    static constexpr std::size_t max_entries = 1024;
    static constexpr std::size_t max_field_bytes = 256;
    static constexpr std::size_t max_profile_bytes = 4 * 1024 * 1024;

    Status add(Entry entry);
    Status remove(std::string_view id);

    const Entry* find(std::string_view id) const noexcept;
    const std::vector<Entry>& entries() const noexcept { return entries_; }

    Status set_selection(const std::vector<std::string>& ids);
    Status select(std::string_view id, bool selected = true);
    void clear_selection();
    const std::vector<std::string>& selection() const noexcept {
        return selected_ids_;
    }

    Status apply_selected(const BatchOperation& operation);
    Status apply_batch(const std::vector<std::string>& ids,
                       const BatchOperation& operation);
    Status undo();
    Status redo();

    std::vector<Entry> search(const SearchFilter& filter = {}) const;
    std::string accessible_name(std::string_view id) const;

    void set_accessibility_hook(AccessibilityHook hook);

    std::string encode_profile() const;
    static DecodeResult decode_profile(std::string_view encoded);
    Status load_profile(Profile profile);

private:
    static constexpr std::size_t history_limit = 64;

    void announce(AccessibilityAction action, std::size_t count,
                  std::string message) const noexcept;
    void clear_history() noexcept;

    std::vector<Entry> entries_;
    std::vector<std::string> selected_ids_;
    std::vector<std::vector<Entry>> undo_;
    std::vector<std::vector<Entry>> redo_;
    AccessibilityHook accessibility_hook_;
};

}  // namespace lumen::proginter
