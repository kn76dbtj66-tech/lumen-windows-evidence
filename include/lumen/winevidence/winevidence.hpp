#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::winevidence {

// Data model only. A Passed status records caller-provided evidence; this
// library performs no Windows checks and makes no claim that a run occurred.
enum class ItemKind {
    Build,
    Installer,
    Smoke,
    Hardware
};

enum class ItemStatus {
    Pending,
    Passed,
    Failed,
    Blocked,
    NotApplicable
};

struct EvidenceRecord {
    std::string who;
    std::string when_utc;
    std::string build_hash;
    std::string artifact_ref;

    bool operator==(const EvidenceRecord&) const = default;
};

struct ChecklistItem {
    std::string id;
    ItemKind kind{ItemKind::Build};
    std::string description;
    bool required{true};
    ItemStatus status{ItemStatus::Pending};
    std::optional<EvidenceRecord> evidence;

    bool operator==(const ChecklistItem&) const = default;
};

struct Checklist {
    std::string id;
    std::string title;
    std::vector<ChecklistItem> items;

    bool operator==(const Checklist&) const = default;
};

struct Completeness {
    std::size_t completed_required{0};
    std::size_t total_required{0};
    unsigned percent{0};

    bool operator==(const Completeness&) const = default;
};

struct Blocker {
    std::string item_id;
    std::string reason;

    bool operator==(const Blocker&) const = default;
};

// Percentage is integer-truncated; a checklist with no required items scores 0%.
Completeness score(const Checklist& checklist) noexcept;

// Returns required items that are not passed with complete provenance.
std::vector<Blocker> blockers(const Checklist& checklist);

// Returns validation errors in checklist order.
std::vector<std::string> validate(const Checklist& checklist);

// Deterministic LWE1 text encoding. Throws std::invalid_argument for invalid data.
std::string encode(const Checklist& checklist);

// Decodes transactionally: on failure, out is left unchanged.
bool decode(std::string_view encoded, Checklist& out, std::string* error = nullptr);

} // namespace lumen::winevidence
