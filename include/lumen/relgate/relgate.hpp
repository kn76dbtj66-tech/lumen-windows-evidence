#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::relgate {

enum class Criterion {
    Build,
    Run,
    DepthComplete,
    AiHooks,
    Performance,
    Installer,
    SafetyDemoOff,
    DatasetProvenance,
    Documentation
};

const std::array<Criterion, 9>& required_criteria() noexcept;
std::string_view criterion_name(Criterion criterion) noexcept;
std::optional<Criterion> criterion_from_name(std::string_view name) noexcept;

struct CriterionRecord {
    Criterion criterion{};
    bool passed{};
    std::string evidence;

    bool operator==(const CriterionRecord&) const = default;
};

struct ReleaseRecord {
    std::string id;
    std::string name;
    std::string version;
    std::string notes;
    std::vector<std::string> tags;
    std::vector<CriterionRecord> criteria;

    bool operator==(const ReleaseRecord&) const = default;
};

struct GateEvaluation {
    bool ready{};
    std::size_t passed{};
    std::vector<Criterion> missing;
    std::vector<Criterion> failed;
    std::vector<Criterion> missing_evidence;
    std::vector<Criterion> duplicate;
    std::size_t invalid_records{};
};

GateEvaluation evaluate(const ReleaseRecord& record);
ReleaseRecord make_template(std::string id, std::string name, std::string version);
std::vector<std::string> preset_names();
std::optional<ReleaseRecord> make_preset(std::string_view preset_name);

std::string encode(const ReleaseRecord& record);
std::optional<ReleaseRecord> decode(std::string_view text,
                                    std::string* error = nullptr);

enum class ImportMode {
    Merge,
    Replace
};

enum class SortField {
    Id,
    Name,
    Version,
    Readiness
};

struct SearchFilter {
    std::string text;
    std::string tag;
    std::optional<Criterion> criterion;
    std::optional<bool> ready;
    SortField sort_by{SortField::Id};
    bool descending{};
};

class Registry {
public:
    bool add(ReleaseRecord record);
    bool upsert(ReleaseRecord record);
    bool erase(std::string_view id);
    const ReleaseRecord* find(std::string_view id) const;
    std::size_t size() const noexcept;
    bool empty() const noexcept;
    void clear();

    GateEvaluation evaluate(std::string_view id) const;
    std::vector<ReleaseRecord> search(SearchFilter filter = {}) const;
    bool merge_from(const Registry& other);

    std::string export_text() const;
    bool import_text(std::string_view text,
                     ImportMode mode = ImportMode::Merge,
                     std::string* error = nullptr);

private:
    std::map<std::string, ReleaseRecord, std::less<>> records_;
};

} // namespace lumen::relgate
