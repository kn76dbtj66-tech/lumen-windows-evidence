#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::macevidence {

inline constexpr std::size_t kItemCount = 9;
inline constexpr bool kModelOnly = true;

// Pass is caller-entered bookkeeping. This model does not run macOS tools,
// authenticate evidence, or establish that a macOS assessment took place.
enum class ItemId : std::uint8_t {
    BundleStructure = 0,
    BundleMetadata,
    ArchitectureCoverage,
    CodeSigning,
    HardenedRuntime,
    Entitlements,
    NotarizationSubmission,
    TicketStapling,
    GatekeeperAssessment
};

inline constexpr std::array<ItemId, kItemCount> kItems{
    ItemId::BundleStructure,
    ItemId::BundleMetadata,
    ItemId::ArchitectureCoverage,
    ItemId::CodeSigning,
    ItemId::HardenedRuntime,
    ItemId::Entitlements,
    ItemId::NotarizationSubmission,
    ItemId::TicketStapling,
    ItemId::GatekeeperAssessment
};

enum class Assessment : std::uint8_t {
    NotAssessed = 0,
    Pass,
    Fail,
    Blocked
};

enum class EvidenceSource : std::uint8_t {
    RepositoryFile = 0,
    BuildLog,
    SigningToolOutput,
    NotarizationRecord,
    GatekeeperLog,
    ManualRecord
};

// Caller-supplied provenance metadata; recorded_at is optional and caller-supplied.
struct EvidenceProvenance {
    EvidenceSource source = EvidenceSource::RepositoryFile;
    std::string reference;
    std::string sha256;
    std::string recorded_at;

    friend bool operator==(const EvidenceProvenance&,
                           const EvidenceProvenance&) = default;
};

struct ItemRecord {
    Assessment assessment = Assessment::NotAssessed;
    std::string blocker;
    std::optional<EvidenceProvenance> evidence;

    friend bool operator==(const ItemRecord&, const ItemRecord&) = default;
};

struct Report {
    std::array<ItemRecord, kItemCount> items{};

    friend bool operator==(const Report&, const Report&) = default;
};

struct Completion {
    std::size_t completed = 0;
    std::size_t total = kItemCount;
    unsigned percent = 0;

    friend bool operator==(const Completion&, const Completion&) = default;
};

struct BlockingGap {
    ItemId item = ItemId::BundleStructure;
    std::string reason;

    friend bool operator==(const BlockingGap&, const BlockingGap&) = default;
};

std::string_view item_key(ItemId id) noexcept;
std::string_view item_label(ItemId id) noexcept;

ItemRecord* find(Report& report, ItemId id) noexcept;
const ItemRecord* find(const Report& report, ItemId id) noexcept;

bool is_complete(const ItemRecord& record) noexcept;
Completion completion(const Report& report) noexcept;
std::vector<BlockingGap> blockers(const Report& report);

bool validate(const Report& report, std::string* error = nullptr);

// Canonical line-oriented format, versioned as MACEVIDENCE 1.
std::optional<std::string> encode(const Report& report,
                                  std::string* error = nullptr);
std::optional<Report> decode(std::string_view encoded,
                             std::string* error = nullptr);

} // namespace lumen::macevidence
