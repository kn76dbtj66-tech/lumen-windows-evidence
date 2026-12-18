#ifndef LUMEN_HISTDIFF_HISTDIFF_HPP
#define LUMEN_HISTDIFF_HISTDIFF_HPP

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::histdiff {

using State = std::map<std::string, std::string>;

struct Snapshot {
    std::string id;
    std::string name;
    std::uint64_t sequence = 0;
    std::optional<std::string> parent;
    State state;
};

struct Change {
    std::string before;
    std::string after;
};

struct Diff {
    State added;
    State removed;
    std::map<std::string, Change> changed;
};

struct RestoreChange {
    std::string key;
    std::optional<std::string> before;
    std::optional<std::string> after;
};

struct RestorePlan {
    std::string source_id;
    std::string target_id;
    std::vector<RestoreChange> changes;
};

class History {
public:
    History() = default;

    // Adds a snapshot whose parent is the current history point.
    // IDs are stable and generated as s1, s2, ... in insertion order.
    std::string add(std::string name, State state);

    bool undo();
    bool redo(std::string_view child_id = {});

    const Snapshot* find(std::string_view id) const;
    const Snapshot* current() const;
    const std::vector<Snapshot>& snapshots() const;

    std::optional<Diff> diff(
        std::string_view from_id,
        std::string_view to_id) const;

    // A snapshot is a branch when it shares its parent with another snapshot.
    bool is_branch(std::string_view id) const;
    bool last_add_was_branch() const;

    // Plans changes for the requested keys, preserving their input values in
    // source_id and taking their output values from target_id.
    std::optional<RestorePlan> plan_restore(
        std::string_view source_id,
        std::string_view target_id,
        const std::vector<std::string>& keys) const;

    // Plans a selective restore from the current point to target_id.
    std::optional<RestorePlan> plan_restore(
        std::string_view target_id,
        const std::vector<std::string>& keys) const;

    // Applies a plan only if its snapshot references and current key values
    // still match. The state is unchanged if validation fails.
    bool apply_restore(const RestorePlan& plan, State& state) const;

    std::string encode() const;

    // Decodes into out only on success.
    static bool decode_into(
        std::string_view bytes,
        History& out,
        std::string* error = nullptr);

private:
    std::vector<Snapshot> entries_;
    std::optional<std::string> cursor_;
    std::uint64_t next_sequence_ = 1;
};

// Binary, deterministic history encoding. Returns nullopt for invalid input.
std::optional<History> decode(
    std::string_view bytes,
    std::string* error = nullptr);

} // namespace lumen::histdiff

#endif
