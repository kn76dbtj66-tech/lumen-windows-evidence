#include "lumen/histdiff/histdiff.hpp"

#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace lumen::histdiff {
namespace {

void write_u64(std::string& output, std::uint64_t value)
{
    for (unsigned int index = 0; index < 8U; ++index) {
        const unsigned int shift = (7U - index) * 8U;
        output.push_back(static_cast<char>((value >> shift) & 0xffU));
    }
}

void write_string(std::string& output, const std::string& value)
{
    write_u64(output, static_cast<std::uint64_t>(value.size()));
    output.append(value.data(), value.size());
}

class Reader {
public:
    explicit Reader(std::string_view bytes)
        : bytes_(bytes)
    {
    }

    std::size_t remaining() const
    {
        return bytes_.size() - position_;
    }

    bool read_u64(std::uint64_t& value)
    {
        if (remaining() < 8U) {
            return false;
        }

        value = 0;
        for (unsigned int index = 0; index < 8U; ++index) {
            const auto byte =
                static_cast<unsigned char>(bytes_[position_++]);
            value = (value << 8U) | static_cast<std::uint64_t>(byte);
        }
        return true;
    }

    bool read_byte(unsigned char& value)
    {
        if (remaining() < 1U) {
            return false;
        }
        value = static_cast<unsigned char>(bytes_[position_++]);
        return true;
    }

    bool read_string(std::string& value)
    {
        std::uint64_t length = 0;
        if (!read_u64(length) ||
            length > static_cast<std::uint64_t>(remaining())) {
            return false;
        }

        const auto size = static_cast<std::size_t>(length);
        value.assign(bytes_.data() + position_, size);
        position_ += size;
        return true;
    }

    bool at_end() const
    {
        return position_ == bytes_.size();
    }

private:
    std::string_view bytes_;
    std::size_t position_ = 0;
};

void set_error(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::optional<std::string> value_for(
    const State& state,
    const std::string& key)
{
    const auto found = state.find(key);
    if (found == state.end()) {
        return std::nullopt;
    }
    return found->second;
}

} // namespace

std::string History::add(std::string name, State state)
{
    if (next_sequence_ == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("history sequence exhausted");
    }

    Snapshot snapshot;
    snapshot.sequence = next_sequence_++;
    snapshot.id = "s" + std::to_string(snapshot.sequence);
    snapshot.name = std::move(name);
    snapshot.parent = cursor_;
    snapshot.state = std::move(state);

    const std::string id = snapshot.id;
    entries_.push_back(std::move(snapshot));
    cursor_ = id;
    return id;
}

bool History::undo()
{
    if (!cursor_) {
        return false;
    }

    const Snapshot* snapshot = find(*cursor_);
    if (snapshot == nullptr || !snapshot->parent) {
        return false;
    }

    cursor_ = snapshot->parent;
    return true;
}

bool History::redo(std::string_view child_id)
{
    if (!cursor_) {
        return false;
    }

    const Snapshot* chosen = nullptr;
    for (const Snapshot& snapshot : entries_) {
        if (!snapshot.parent || *snapshot.parent != *cursor_) {
            continue;
        }

        if (child_id.empty()) {
            chosen = &snapshot;
        } else if (snapshot.id == child_id) {
            chosen = &snapshot;
            break;
        }
    }

    if (chosen == nullptr) {
        return false;
    }

    cursor_ = chosen->id;
    return true;
}

const Snapshot* History::find(std::string_view id) const
{
    for (const Snapshot& snapshot : entries_) {
        if (snapshot.id == id) {
            return &snapshot;
        }
    }
    return nullptr;
}

const Snapshot* History::current() const
{
    if (!cursor_) {
        return nullptr;
    }
    return find(*cursor_);
}

const std::vector<Snapshot>& History::snapshots() const
{
    return entries_;
}

std::optional<Diff> History::diff(
    std::string_view from_id,
    std::string_view to_id) const
{
    const Snapshot* from = find(from_id);
    const Snapshot* to = find(to_id);
    if (from == nullptr || to == nullptr) {
        return std::nullopt;
    }

    Diff result;
    for (const auto& [key, after] : to->state) {
        const auto before = from->state.find(key);
        if (before == from->state.end()) {
            result.added.emplace(key, after);
        } else if (before->second != after) {
            result.changed.emplace(
                key,
                Change{before->second, after});
        }
    }

    for (const auto& [key, before] : from->state) {
        if (to->state.find(key) == to->state.end()) {
            result.removed.emplace(key, before);
        }
    }

    return result;
}

bool History::is_branch(std::string_view id) const
{
    const Snapshot* snapshot = find(id);
    if (snapshot == nullptr || !snapshot->parent) {
        return false;
    }

    std::size_t sibling_count = 0;
    for (const Snapshot& candidate : entries_) {
        if (candidate.parent == snapshot->parent) {
            ++sibling_count;
            if (sibling_count > 1U) {
                return true;
            }
        }
    }
    return false;
}

bool History::last_add_was_branch() const
{
    return !entries_.empty() && is_branch(entries_.back().id);
}

std::optional<RestorePlan> History::plan_restore(
    std::string_view source_id,
    std::string_view target_id,
    const std::vector<std::string>& keys) const
{
    const Snapshot* source = find(source_id);
    const Snapshot* target = find(target_id);
    if (source == nullptr || target == nullptr) {
        return std::nullopt;
    }

    RestorePlan plan;
    plan.source_id = source->id;
    plan.target_id = target->id;

    const std::set<std::string> selected(keys.begin(), keys.end());
    for (const std::string& key : selected) {
        const auto before = value_for(source->state, key);
        const auto after = value_for(target->state, key);
        if (before != after) {
            plan.changes.push_back(RestoreChange{key, before, after});
        }
    }

    return plan;
}

std::optional<RestorePlan> History::plan_restore(
    std::string_view target_id,
    const std::vector<std::string>& keys) const
{
    if (!cursor_) {
        return std::nullopt;
    }
    return plan_restore(*cursor_, target_id, keys);
}

bool History::apply_restore(const RestorePlan& plan, State& state) const
{
    const Snapshot* source = find(plan.source_id);
    const Snapshot* target = find(plan.target_id);
    if (source == nullptr || target == nullptr) {
        return false;
    }

    std::set<std::string> seen;
    for (const RestoreChange& change : plan.changes) {
        if (!seen.insert(change.key).second ||
            change.before == change.after ||
            change.before != value_for(source->state, change.key) ||
            change.after != value_for(target->state, change.key) ||
            change.before != value_for(state, change.key)) {
            return false;
        }
    }

    State updated = state;
    for (const RestoreChange& change : plan.changes) {
        if (change.after) {
            updated[change.key] = *change.after;
        } else {
            updated.erase(change.key);
        }
    }

    state.swap(updated);
    return true;
}

std::string History::encode() const
{
    std::string output;
    output.append("LHD1", 4);
    write_u64(output, next_sequence_);
    write_u64(output, static_cast<std::uint64_t>(entries_.size()));

    for (const Snapshot& snapshot : entries_) {
        write_u64(output, snapshot.sequence);
        write_string(output, snapshot.id);
        write_string(output, snapshot.name);
        output.push_back(
            static_cast<char>(snapshot.parent.has_value() ? 1 : 0));
        if (snapshot.parent) {
            write_string(output, *snapshot.parent);
        }

        write_u64(output, static_cast<std::uint64_t>(snapshot.state.size()));
        for (const auto& [key, value] : snapshot.state) {
            write_string(output, key);
            write_string(output, value);
        }
    }

    output.push_back(static_cast<char>(cursor_.has_value() ? 1 : 0));
    if (cursor_) {
        write_string(output, *cursor_);
    }
    return output;
}

bool History::decode_into(
    std::string_view bytes,
    History& out,
    std::string* error)
{
    set_error(error, {});
    if (bytes.size() < 4U || bytes.substr(0, 4) != "LHD1") {
        set_error(error, "invalid history header");
        return false;
    }

    Reader reader(bytes.substr(4));
    std::uint64_t next_sequence = 0;
    std::uint64_t entry_count = 0;
    if (!reader.read_u64(next_sequence) ||
        !reader.read_u64(entry_count) ||
        next_sequence == 0) {
        set_error(error, "truncated history header");
        return false;
    }

    if (entry_count >
        static_cast<std::uint64_t>(reader.remaining() / 33U)) {
        set_error(error, "invalid snapshot count");
        return false;
    }

    History parsed;
    parsed.next_sequence_ = next_sequence;
    std::set<std::string> ids;
    std::uint64_t previous_sequence = 0;

    for (std::uint64_t index = 0; index < entry_count; ++index) {
        Snapshot snapshot;
        std::uint64_t state_count = 0;
        unsigned char has_parent = 0;

        if (!reader.read_u64(snapshot.sequence) ||
            !reader.read_string(snapshot.id) ||
            !reader.read_string(snapshot.name) ||
            !reader.read_byte(has_parent)) {
            set_error(error, "truncated snapshot");
            return false;
        }

        if (snapshot.sequence == 0 ||
            snapshot.sequence <= previous_sequence ||
            snapshot.sequence >= next_sequence ||
            snapshot.id != "s" + std::to_string(snapshot.sequence) ||
            ids.find(snapshot.id) != ids.end() ||
            has_parent > 1U) {
            set_error(error, "invalid snapshot metadata");
            return false;
        }

        if (has_parent == 1U) {
            std::string parent;
            if (!reader.read_string(parent) || ids.find(parent) == ids.end()) {
                set_error(error, "invalid snapshot parent");
                return false;
            }
            snapshot.parent = std::move(parent);
        }

        if (!reader.read_u64(state_count) ||
            state_count >
                static_cast<std::uint64_t>(reader.remaining() / 16U)) {
            set_error(error, "invalid snapshot state count");
            return false;
        }

        std::string previous_key;
        bool have_previous_key = false;
        for (std::uint64_t state_index = 0;
             state_index < state_count;
             ++state_index) {
            std::string key;
            std::string value;
            if (!reader.read_string(key) || !reader.read_string(value)) {
                set_error(error, "truncated snapshot state");
                return false;
            }
            if (have_previous_key && key <= previous_key) {
                set_error(error, "snapshot state is not canonical");
                return false;
            }
            previous_key = key;
            have_previous_key = true;
            snapshot.state.emplace(std::move(key), std::move(value));
        }

        previous_sequence = snapshot.sequence;
        ids.insert(snapshot.id);
        parsed.entries_.push_back(std::move(snapshot));
    }

    unsigned char has_cursor = 0;
    if (!reader.read_byte(has_cursor) || has_cursor > 1U) {
        set_error(error, "invalid cursor");
        return false;
    }

    if (has_cursor == 1U) {
        std::string cursor;
        if (!reader.read_string(cursor) || ids.find(cursor) == ids.end()) {
            set_error(error, "unknown cursor");
            return false;
        }
        parsed.cursor_ = std::move(cursor);
    } else if (entry_count != 0) {
        set_error(error, "history snapshots require a cursor");
        return false;
    }

    if (!reader.at_end()) {
        set_error(error, "trailing history data");
        return false;
    }

    out = std::move(parsed);
    return true;
}

std::optional<History> decode(std::string_view bytes, std::string* error)
{
    History history;
    if (!History::decode_into(bytes, history, error)) {
        return std::nullopt;
    }
    return std::optional<History>(std::move(history));
}

} // namespace lumen::histdiff
