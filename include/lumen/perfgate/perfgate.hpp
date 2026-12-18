#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::perfgate {

enum class FixtureScale : std::uint16_t {
    s24 = 24,
    s100 = 100,
    s250 = 250,
    s500 = 500,
    s1000 = 1000
};

inline constexpr std::array<FixtureScale, 5> fixture_scales{
    FixtureScale::s24, FixtureScale::s100, FixtureScale::s250,
    FixtureScale::s500, FixtureScale::s1000
};

constexpr std::uint16_t fixture_size(FixtureScale scale) noexcept {
    return static_cast<std::uint16_t>(scale);
}

struct Metrics {
    double frame_ms{};
    std::uint64_t allocations{};
    double latency_ms{};

    bool operator==(const Metrics&) const = default;
};

struct BudgetPoint {
    FixtureScale scale{FixtureScale::s24};
    Metrics budget{};
    std::optional<Metrics> measured{};

    bool operator==(const BudgetPoint&) const = default;
};

struct BudgetRecord {
    std::string id;
    std::string name;
    std::string category;
    std::vector<std::string> tags;
    std::vector<BudgetPoint> points;

    bool operator==(const BudgetRecord&) const = default;
};

enum class GateStatus {
    pass,
    missing_budget,
    missing_measurement,
    over_budget,
    invalid_record
};

struct GateResult {
    bool passed{};
    GateStatus status{GateStatus::missing_budget};
};

GateResult evaluate(const BudgetRecord& record, FixtureScale scale);

struct BudgetPreset {
    std::string name;
    std::vector<BudgetPoint> points;
};

std::optional<BudgetPreset> preset(std::string_view name);
BudgetRecord make_template(std::string id, std::string name);
bool apply_preset(BudgetRecord& record, const BudgetPreset& selected);

class Registry {
public:
    using Storage = std::map<std::string, BudgetRecord, std::less<>>;

    bool upsert(BudgetRecord record);
    bool merge(const BudgetRecord& record);
    bool erase(std::string_view id);
    const BudgetRecord* find(std::string_view id) const noexcept;
    const Storage& records() const noexcept;

private:
    Storage records_;
};

enum class SortKey {
    id,
    name,
    category
};

struct SearchFilter {
    std::string text;
    std::string category;
    std::optional<FixtureScale> scale;
    std::optional<bool> passing;
};

std::vector<BudgetRecord> sorted_records(const Registry& registry,
                                         SortKey key = SortKey::id);
std::vector<BudgetRecord> filter_records(const Registry& registry,
                                         const SearchFilter& filter = {});
std::vector<BudgetRecord> search(const Registry& registry, std::string_view text);

std::optional<std::string> encode(const BudgetRecord& record);
std::optional<BudgetRecord> decode(std::string_view text);
std::optional<std::string> export_registry(const Registry& registry);

enum class ImportMode {
    merge,
    replace
};

bool import_registry(std::string_view text, Registry& registry,
                     ImportMode mode = ImportMode::merge);

} // namespace lumen::perfgate
