#include "lumen/autoconf/autoconf.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <system_error>
#include <utility>

namespace lumen::autoconf {
namespace {

struct Edit {
    std::size_t start{0};
    std::size_t end{0};
    std::vector<std::string> replacement;
};

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t start = 0;

    while (start < text.size()) {
        const std::size_t newline = text.find('\n', start);
        if (newline == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, newline - start + 1));
        start = newline + 1;
    }

    return lines;
}

std::string join_lines(const std::vector<std::string>& lines) {
    std::string result;
    for (const std::string& line : lines) {
        result += line;
    }
    return result;
}

Edit find_edit(
    const std::vector<std::string>& base,
    const std::vector<std::string>& target) {
    std::size_t prefix = 0;
    while (prefix < base.size() && prefix < target.size() &&
           base[prefix] == target[prefix]) {
        ++prefix;
    }

    std::size_t suffix = 0;
    while (suffix < base.size() - prefix &&
           suffix < target.size() - prefix &&
           base[base.size() - suffix - 1] ==
               target[target.size() - suffix - 1]) {
        ++suffix;
    }

    Edit edit;
    edit.start = prefix;
    edit.end = base.size() - suffix;
    edit.replacement.insert(
        edit.replacement.end(),
        target.begin() + static_cast<std::ptrdiff_t>(prefix),
        target.end() - static_cast<std::ptrdiff_t>(suffix));
    return edit;
}

bool same_edit(const Edit& left, const Edit& right) {
    return left.start == right.start && left.end == right.end &&
           left.replacement == right.replacement;
}

bool edits_conflict(const Edit& left, const Edit& right) {
    const bool left_insertion = left.start == left.end;
    const bool right_insertion = right.start == right.end;

    if (left_insertion && right_insertion) {
        return left.start == right.start &&
               left.replacement != right.replacement;
    }
    if (left_insertion) {
        return left.start > right.start && left.start < right.end;
    }
    if (right_insertion) {
        return right.start > left.start && right.start < left.end;
    }
    return std::max(left.start, right.start) <
           std::min(left.end, right.end);
}

bool merge_content(
    const Snapshot& baseline,
    const Snapshot& mine,
    const Snapshot& theirs,
    Snapshot& result) {
    if (same_content(mine, theirs)) {
        result = mine;
        return true;
    }
    if (same_content(mine, baseline)) {
        result = theirs;
        return true;
    }
    if (same_content(theirs, baseline)) {
        result = mine;
        return true;
    }
    if (!baseline.exists || !mine.exists || !theirs.exists) {
        return false;
    }

    const std::vector<std::string> base_lines = split_lines(baseline.content);
    const Edit mine_edit = find_edit(base_lines, split_lines(mine.content));
    const Edit theirs_edit = find_edit(base_lines, split_lines(theirs.content));

    if (edits_conflict(mine_edit, theirs_edit)) {
        return false;
    }

    std::vector<Edit> edits{mine_edit};
    if (!same_edit(mine_edit, theirs_edit)) {
        edits.push_back(theirs_edit);
    }
    std::sort(edits.begin(), edits.end(),
              [](const Edit& left, const Edit& right) {
                  if (left.start != right.start) {
                      return left.start < right.start;
                  }
                  return left.end < right.end;
              });

    std::vector<std::string> merged;
    std::size_t cursor = 0;
    for (const Edit& edit : edits) {
        if (edit.start < cursor || edit.end < edit.start ||
            edit.end > base_lines.size()) {
            return false;
        }

        merged.insert(
            merged.end(),
            base_lines.begin() + static_cast<std::ptrdiff_t>(cursor),
            base_lines.begin() + static_cast<std::ptrdiff_t>(edit.start));
        merged.insert(
            merged.end(), edit.replacement.begin(), edit.replacement.end());
        cursor = edit.end;
    }
    merged.insert(
        merged.end(),
        base_lines.begin() + static_cast<std::ptrdiff_t>(cursor),
        base_lines.end());

    result = Snapshot{true, join_lines(merged), {}};
    return true;
}

char hex_digit(unsigned int value) {
    return "0123456789abcdef"[value & 0x0fU];
}

std::string to_hex(std::string_view value) {
    std::string result;
    result.reserve(value.size() * 2);
    for (const unsigned char byte : value) {
        result.push_back(hex_digit(static_cast<unsigned int>(byte >> 4U)));
        result.push_back(hex_digit(static_cast<unsigned int>(byte)));
    }
    return result;
}

int from_hex_digit(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

std::optional<std::string> from_hex(std::string_view value) {
    if (value.size() % 2 != 0) {
        return std::nullopt;
    }

    std::string result;
    result.reserve(value.size() / 2);
    for (std::size_t index = 0; index < value.size(); index += 2) {
        const int high = from_hex_digit(value[index]);
        const int low = from_hex_digit(value[index + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
    }
    return result;
}

std::string encode_snapshot(const Snapshot& snapshot) {
    if (!snapshot.exists) {
        return "0";
    }
    return "1," + to_hex(snapshot.content) + "," +
           to_hex(snapshot.revision);
}

std::optional<Snapshot> decode_snapshot(std::string_view encoded) {
    if (encoded == "0") {
        return Snapshot{false, {}, {}};
    }
    if (encoded.size() < 2 || encoded[0] != '1' || encoded[1] != ',') {
        return std::nullopt;
    }

    const std::size_t separator = encoded.find(',', 2);
    if (separator == std::string_view::npos) {
        return std::nullopt;
    }

    const auto content = from_hex(encoded.substr(2, separator - 2));
    const auto revision = from_hex(encoded.substr(separator + 1));
    if (!content || !revision) {
        return std::nullopt;
    }
    return Snapshot{true, *content, *revision};
}

std::vector<std::string_view> split_fields(std::string_view value) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;

    while (start <= value.size()) {
        const std::size_t separator = value.find('\t', start);
        if (separator == std::string_view::npos) {
            fields.push_back(value.substr(start));
            break;
        }
        fields.push_back(value.substr(start, separator - start));
        start = separator + 1;
    }
    return fields;
}

template <typename Integer>
bool parse_integer(std::string_view value, Integer& result) {
    if (value.empty()) {
        return false;
    }
    const char* const begin = value.data();
    const char* const end = value.data() + value.size();
    const auto parsed = std::from_chars(begin, end, result);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool valid_conflict_kind(ConflictKind kind) {
    switch (kind) {
        case ConflictKind::NoConflict:
        case ConflictKind::LocalOnly:
        case ConflictKind::ExternalOnly:
        case ConflictKind::Converged:
        case ConflictKind::ContentConflict:
        case ConflictKind::DeleteModifyConflict:
        case ConflictKind::CreationConflict:
            return true;
    }
    return false;
}

bool valid_strategy(ResolutionStrategy strategy) {
    switch (strategy) {
        case ResolutionStrategy::KeepMine:
        case ResolutionStrategy::KeepTheirs:
        case ResolutionStrategy::Merge:
        case ResolutionStrategy::Backup:
            return true;
    }
    return false;
}

bool valid_record(const ConflictRecord& record) {
    return record.version == 1 && !record.document_id.empty() &&
           valid_conflict_kind(record.classification) &&
           valid_strategy(record.strategy) &&
           record.classification ==
               classify_conflict(record.baseline, record.mine, record.theirs);
}

}  // namespace

bool same_content(const Snapshot& left, const Snapshot& right) {
    if (left.exists != right.exists) {
        return false;
    }
    return !left.exists || left.content == right.content;
}

ExternalChangeKind detect_external_change(
    const std::optional<Snapshot>& baseline,
    const std::optional<Snapshot>& observed) {
    if (!baseline) {
        return ExternalChangeKind::UnknownBaseline;
    }
    if (!observed) {
        return ExternalChangeKind::UnknownObserved;
    }
    if (baseline->exists != observed->exists) {
        return observed->exists ? ExternalChangeKind::Created
                                : ExternalChangeKind::Deleted;
    }
    if (!baseline->exists) {
        return ExternalChangeKind::Unchanged;
    }
    if (baseline->content != observed->content) {
        return ExternalChangeKind::ContentChanged;
    }
    if (baseline->revision != observed->revision) {
        return ExternalChangeKind::MetadataChanged;
    }
    return ExternalChangeKind::Unchanged;
}

ConflictKind classify_conflict(
    const Snapshot& baseline,
    const Snapshot& mine,
    const Snapshot& theirs) {
    const bool mine_changed = !same_content(baseline, mine);
    const bool theirs_changed = !same_content(baseline, theirs);

    if (!mine_changed && !theirs_changed) {
        return ConflictKind::NoConflict;
    }
    if (mine_changed && !theirs_changed) {
        return ConflictKind::LocalOnly;
    }
    if (!mine_changed && theirs_changed) {
        return ConflictKind::ExternalOnly;
    }
    if (same_content(mine, theirs)) {
        return ConflictKind::Converged;
    }
    if (!baseline.exists) {
        return ConflictKind::CreationConflict;
    }
    if (!mine.exists || !theirs.exists) {
        return ConflictKind::DeleteModifyConflict;
    }
    return ConflictKind::ContentConflict;
}

Resolution resolve_conflict(
    const Snapshot& baseline,
    const Snapshot& mine,
    const Snapshot& theirs,
    ResolutionStrategy strategy) {
    Resolution result;

    switch (strategy) {
        case ResolutionStrategy::KeepMine:
            result.applied = true;
            result.selected = mine;
            return result;
        case ResolutionStrategy::KeepTheirs:
            result.applied = true;
            result.selected = theirs;
            return result;
        case ResolutionStrategy::Backup:
            // Preserve the local copy as a backup, then select the external copy.
            result.applied = true;
            result.selected = theirs;
            result.backup = mine;
            return result;
        case ResolutionStrategy::Merge:
            if (merge_content(baseline, mine, theirs, result.selected)) {
                result.applied = true;
                return result;
            }
            result.error = "three-way merge could not resolve the changes";
            return result;
    }

    result.error = "unknown resolution strategy";
    return result;
}

std::optional<std::string> encode_conflict_record(
    const ConflictRecord& record) {
    if (!valid_record(record)) {
        return std::nullopt;
    }

    return "LAC\t" + std::to_string(record.version) + "\t" +
           to_hex(record.document_id) + "\t" +
           std::to_string(static_cast<unsigned int>(record.classification)) +
           "\t" +
           std::to_string(static_cast<unsigned int>(record.strategy)) + "\t" +
           encode_snapshot(record.baseline) + "\t" +
           encode_snapshot(record.mine) + "\t" +
           encode_snapshot(record.theirs);
}

std::optional<ConflictRecord> decode_conflict_record(
    std::string_view encoded) {
    const std::vector<std::string_view> fields = split_fields(encoded);
    if (fields.size() != 8 || fields[0] != "LAC") {
        return std::nullopt;
    }

    ConflictRecord record;
    unsigned int version = 0;
    unsigned int classification = 0;
    unsigned int strategy = 0;

    if (!parse_integer(fields[1], version) ||
        !parse_integer(fields[3], classification) ||
        !parse_integer(fields[4], strategy)) {
        return std::nullopt;
    }

    const auto document_id = from_hex(fields[2]);
    const auto baseline = decode_snapshot(fields[5]);
    const auto mine = decode_snapshot(fields[6]);
    const auto theirs = decode_snapshot(fields[7]);
    if (!document_id || !baseline || !mine || !theirs) {
        return std::nullopt;
    }

    record.version = version;
    record.document_id = *document_id;
    record.classification = static_cast<ConflictKind>(classification);
    record.strategy = static_cast<ResolutionStrategy>(strategy);
    record.baseline = *baseline;
    record.mine = *mine;
    record.theirs = *theirs;

    if (!valid_record(record)) {
        return std::nullopt;
    }
    return record;
}

std::optional<std::uint64_t> AutosaveJournal::append(
    std::string document_id,
    Snapshot snapshot) {
    if (document_id.empty() || next_sequence_ == 0) {
        return std::nullopt;
    }

    const std::uint64_t sequence = next_sequence_;
    if (sequence == std::numeric_limits<std::uint64_t>::max()) {
        next_sequence_ = 0;
    } else {
        ++next_sequence_;
    }

    entries_.push_back(
        JournalEntry{sequence, std::move(document_id), std::move(snapshot)});
    return sequence;
}

std::optional<JournalEntry> AutosaveJournal::latest(
    std::string_view document_id) const {
    for (auto entry = entries_.rbegin(); entry != entries_.rend(); ++entry) {
        if (entry->document_id == document_id) {
            return *entry;
        }
    }
    return std::nullopt;
}

std::size_t AutosaveJournal::erase_document(std::string_view document_id) {
    const std::size_t old_size = entries_.size();
    std::erase_if(entries_, [document_id](const JournalEntry& entry) {
        return entry.document_id == document_id;
    });
    return old_size - entries_.size();
}

void AutosaveJournal::clear() {
    entries_.clear();
}

std::size_t AutosaveJournal::size() const {
    return entries_.size();
}

const std::vector<JournalEntry>& AutosaveJournal::entries() const {
    return entries_;
}

}  // namespace lumen::autoconf
