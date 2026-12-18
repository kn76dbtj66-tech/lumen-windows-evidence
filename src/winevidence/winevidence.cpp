#include "lumen/winevidence/winevidence.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace lumen::winevidence {
namespace {

const char* kind_token(ItemKind kind) noexcept {
    switch (kind) {
    case ItemKind::Build:
        return "build";
    case ItemKind::Installer:
        return "installer";
    case ItemKind::Smoke:
        return "smoke";
    case ItemKind::Hardware:
        return "hardware";
    }
    return nullptr;
}

const char* status_token(ItemStatus status) noexcept {
    switch (status) {
    case ItemStatus::Pending:
        return "pending";
    case ItemStatus::Passed:
        return "passed";
    case ItemStatus::Failed:
        return "failed";
    case ItemStatus::Blocked:
        return "blocked";
    case ItemStatus::NotApplicable:
        return "not_applicable";
    }
    return nullptr;
}

bool parse_kind(std::string_view token, ItemKind& out) noexcept {
    if (token == "build") {
        out = ItemKind::Build;
    } else if (token == "installer") {
        out = ItemKind::Installer;
    } else if (token == "smoke") {
        out = ItemKind::Smoke;
    } else if (token == "hardware") {
        out = ItemKind::Hardware;
    } else {
        return false;
    }
    return true;
}

bool parse_status(std::string_view token, ItemStatus& out) noexcept {
    if (token == "pending") {
        out = ItemStatus::Pending;
    } else if (token == "passed") {
        out = ItemStatus::Passed;
    } else if (token == "failed") {
        out = ItemStatus::Failed;
    } else if (token == "blocked") {
        out = ItemStatus::Blocked;
    } else if (token == "not_applicable") {
        out = ItemStatus::NotApplicable;
    } else {
        return false;
    }
    return true;
}

bool has_provenance(const EvidenceRecord& evidence) noexcept {
    return !evidence.who.empty() && !evidence.when_utc.empty() &&
           !evidence.build_hash.empty();
}

bool has_complete_evidence(const ChecklistItem& item) noexcept {
    return item.status == ItemStatus::Passed && item.evidence.has_value() &&
           has_provenance(*item.evidence);
}

bool is_safe_byte(unsigned char byte) noexcept {
    return (byte >= 'A' && byte <= 'Z') ||
           (byte >= 'a' && byte <= 'z') ||
           (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' ||
           byte == '.' || byte == '~';
}

std::string encode_text(std::string_view text) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    result.reserve(text.size());

    for (const char character : text) {
        const auto byte = static_cast<unsigned char>(character);
        if (is_safe_byte(byte)) {
            result.push_back(character);
        } else {
            result.push_back('%');
            result.push_back(hex[byte >> 4U]);
            result.push_back(hex[byte & 0x0FU]);
        }
    }
    return result;
}

int hex_value(unsigned char byte) noexcept {
    if (byte >= '0' && byte <= '9') {
        return static_cast<int>(byte - '0');
    }
    if (byte >= 'A' && byte <= 'F') {
        return static_cast<int>(byte - 'A') + 10;
    }
    if (byte >= 'a' && byte <= 'f') {
        return static_cast<int>(byte - 'a') + 10;
    }
    return -1;
}

bool decode_text(std::string_view encoded, std::string& out) {
    std::string decoded;
    decoded.reserve(encoded.size());

    for (std::size_t index = 0; index < encoded.size(); ++index) {
        const auto byte = static_cast<unsigned char>(encoded[index]);
        if (byte == '%') {
            if (index + 2 >= encoded.size() + 1) /* coordinator fix: percent-escape at end */ {
                return false;
            }
            const int high = hex_value(
                static_cast<unsigned char>(encoded[index + 1]));
            const int low = hex_value(
                static_cast<unsigned char>(encoded[index + 2]));
            if (high < 0 || low < 0) {
                return false;
            }
            const auto decoded_byte = static_cast<unsigned char>(
                (static_cast<unsigned>(high) << 4U) |
                static_cast<unsigned>(low));
            decoded.push_back(static_cast<char>(decoded_byte));
            index += 2;
        } else {
            if (!is_safe_byte(byte)) {
                return false;
            }
            decoded.push_back(static_cast<char>(byte));
        }
    }

    out = std::move(decoded);
    return true;
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;

    while (true) {
        const std::size_t separator = line.find('\t', start);
        if (separator == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, separator - start));
        start = separator + 1;
    }

    return fields;
}

bool parse_flag(std::string_view field, bool& out) noexcept {
    if (field == "0") {
        out = false;
        return true;
    }
    if (field == "1") {
        out = true;
        return true;
    }
    return false;
}

std::string item_error(std::size_t index, std::string_view message) {
    return "item " + std::to_string(index) + ": " + std::string(message);
}

} // namespace

std::vector<std::string> validate(const Checklist& checklist) {
    std::vector<std::string> errors;

    if (checklist.id.empty()) {
        errors.emplace_back("checklist id is empty");
    }
    if (checklist.title.empty()) {
        errors.emplace_back("checklist title is empty");
    }

    std::unordered_set<std::string> seen_ids;
    for (std::size_t index = 0; index < checklist.items.size(); ++index) {
        const ChecklistItem& item = checklist.items[index];

        if (item.id.empty()) {
            errors.push_back(item_error(index, "id is empty"));
        } else if (!seen_ids.insert(item.id).second) {
            errors.push_back(item_error(index, "id is duplicated"));
        }
        if (item.description.empty()) {
            errors.push_back(item_error(index, "description is empty"));
        }
        if (kind_token(item.kind) == nullptr) {
            errors.push_back(item_error(index, "kind is invalid"));
        }
        if (status_token(item.status) == nullptr) {
            errors.push_back(item_error(index, "status is invalid"));
        }
        if (item.evidence.has_value() && !has_provenance(*item.evidence)) {
            errors.push_back(item_error(
                index, "evidence requires who, when_utc, and build_hash"));
        }
    }

    return errors;
}

Completeness score(const Checklist& checklist) noexcept {
    Completeness result;
    for (const ChecklistItem& item : checklist.items) {
        if (!item.required) {
            continue;
        }
        ++result.total_required;
        if (has_complete_evidence(item)) {
            ++result.completed_required;
        }
    }

    if (result.total_required != 0) {
        result.percent = static_cast<unsigned>(
            (result.completed_required * 100U) / result.total_required);
    }
    return result;
}

std::vector<Blocker> blockers(const Checklist& checklist) {
    std::vector<Blocker> result;

    for (const ChecklistItem& item : checklist.items) {
        if (!item.required || has_complete_evidence(item)) {
            continue;
        }

        std::string reason;
        switch (item.status) {
        case ItemStatus::Pending:
            reason = "required evidence item is pending";
            break;
        case ItemStatus::Passed:
            reason = item.evidence.has_value()
                         ? "passed item has incomplete provenance"
                         : "passed item has no provenance record";
            break;
        case ItemStatus::Failed:
            reason = "required evidence item failed";
            break;
        case ItemStatus::Blocked:
            reason = "required evidence item is blocked";
            break;
        case ItemStatus::NotApplicable:
            reason = "required evidence item is marked not applicable";
            break;
        default:
            reason = "required evidence item has an invalid status";
            break;
        }
        result.push_back(Blocker{item.id, std::move(reason)});
    }

    return result;
}

std::string encode(const Checklist& checklist) {
    if (!validate(checklist).empty()) {
        throw std::invalid_argument("cannot encode an invalid checklist");
    }

    std::string result = "LWE1\nC\t";
    result += encode_text(checklist.id);
    result.push_back('\t');
    result += encode_text(checklist.title);
    result.push_back('\n');

    for (const ChecklistItem& item : checklist.items) {
        result += "I\t";
        result += encode_text(item.id);
        result.push_back('\t');
        result += kind_token(item.kind);
        result.push_back('\t');
        result += status_token(item.status);
        result.push_back('\t');
        result += item.required ? "1" : "0";
        result.push_back('\t');
        result += encode_text(item.description);
        result.push_back('\t');
        result += item.evidence.has_value() ? "1" : "0";
        result.push_back('\t');

        if (item.evidence.has_value()) {
            result += encode_text(item.evidence->who);
            result.push_back('\t');
            result += encode_text(item.evidence->when_utc);
            result.push_back('\t');
            result += encode_text(item.evidence->build_hash);
            result.push_back('\t');
            result += encode_text(item.evidence->artifact_ref);
        } else {
            result += "\t\t\t"; // coordinator fix: 11 fields
        }
        result.push_back('\n');
    }

    return result;
}

bool decode(std::string_view encoded, Checklist& out, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    const auto fail = [error](const char* message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };

    if (encoded.empty() || encoded.back() != '\n') {
        return fail("encoding must end with a newline");
    }

    const std::size_t magic_end = encoded.find('\n');
    if (magic_end == std::string_view::npos ||
        encoded.substr(0, magic_end) != "LWE1") {
        return fail("unsupported encoding header");
    }

    std::size_t cursor = magic_end + 1;
    const std::size_t checklist_end = encoded.find('\n', cursor);
    if (checklist_end == std::string_view::npos) {
        return fail("missing checklist record");
    }

    const std::vector<std::string_view> checklist_fields =
        split_tabs(encoded.substr(cursor, checklist_end - cursor));
    if (checklist_fields.size() != 3 || checklist_fields[0] != "C") {
        return fail("invalid checklist record");
    }

    Checklist candidate;
    if (!decode_text(checklist_fields[1], candidate.id) ||
        !decode_text(checklist_fields[2], candidate.title)) {
        return fail("invalid checklist text");
    }
    cursor = checklist_end + 1;

    while (cursor < encoded.size()) {
        const std::size_t line_end = encoded.find('\n', cursor);
        if (line_end == std::string_view::npos) {
            return fail("unterminated item record");
        }

        const std::vector<std::string_view> fields =
            split_tabs(encoded.substr(cursor, line_end - cursor));
        if (fields.size() != 11 || fields[0] != "I") {
            return fail("invalid item record");
        }

        ChecklistItem item;
        bool required = false;
        bool has_evidence = false;
        if (!decode_text(fields[1], item.id) ||
            !parse_kind(fields[2], item.kind) ||
            !parse_status(fields[3], item.status) ||
            !parse_flag(fields[4], required) ||
            !decode_text(fields[5], item.description) ||
            !parse_flag(fields[6], has_evidence)) {
            return fail("invalid item fields");
        }
        item.required = required;

        if (has_evidence) {
            EvidenceRecord evidence;
            if (!decode_text(fields[7], evidence.who) ||
                !decode_text(fields[8], evidence.when_utc) ||
                !decode_text(fields[9], evidence.build_hash) ||
                !decode_text(fields[10], evidence.artifact_ref)) {
                return fail("invalid evidence text");
            }
            item.evidence = std::move(evidence);
        } else if (!fields[7].empty() || !fields[8].empty() ||
                   !fields[9].empty() || !fields[10].empty()) {
            return fail("evidence fields present without evidence flag");
        }

        candidate.items.push_back(std::move(item));
        cursor = line_end + 1;
    }

    if (!validate(candidate).empty()) {
        return fail("decoded checklist is invalid");
    }
    if (encode(candidate) != encoded) {
        return fail("encoding is not canonical");
    }

    out = std::move(candidate);
    return true;
}

} // namespace lumen::winevidence
