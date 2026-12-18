#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::convplan {

enum class Status { planned, partial, implemented, verified, blocked };
enum class Platform { posix_target, windows_target, multi_target, docs };
enum class SortField { id, weight, status, platform };
enum class TemplateResult { missing, failed, passed };

struct AiHooks {
    bool read = false;
    bool suggest = false;
    bool preview = false;
    bool apply = false;
    bool teach = false;
    bool explain = false;
};

struct PerfBudget {
    bool numeric = false;
    bool benchmark = false;
    bool regression_gate = false;
};

struct LedgerRow {
    std::string id;
    double weight = 0.0;
    Status status = Status::planned;
    Platform platform = Platform::docs;
    bool depth_complete = false;
    AiHooks ai_hooks;
    PerfBudget perf_budget;
    std::vector<std::string> tags;
};

struct SuiteResult {
    std::string row_id;
    Platform platform = Platform::docs;
    bool passed = false;
    std::vector<std::string> checks;
};

struct Query {
    std::string text;
    std::optional<Status> status;
    std::optional<Platform> platform;
    std::optional<bool> depth_complete;
    std::optional<bool> ai_complete;
    std::optional<bool> perf_complete;
};

struct Preset {
    std::string id;
    Query query;
    SortField sort = SortField::id;
    bool descending = false;
};

struct SuiteTemplate {
    std::string id;
    std::vector<std::string> required_checks;
};

struct Conversion {
    std::string row_id;
    bool converted = false;
    Status status = Status::planned;
    Platform platform = Platform::docs;
    double points_before = 0.0;
    double points_after = 0.0;
};

struct ConversionReport {
    std::vector<Conversion> rows;
    double points_before = 0.0;
    double points_after = 0.0;
    double points_gained = 0.0;
};

double row_points(const LedgerRow& row,
                  Platform target = Platform::windows_target);

class Registry {
public:
    bool add_row(LedgerRow row);
    bool add_suite(SuiteResult suite);
    bool add_preset(Preset preset);
    bool add_template(SuiteTemplate suite_template);
    bool erase_row(std::string_view id);

    std::optional<LedgerRow> row(std::string_view id) const;
    const std::map<std::string, LedgerRow, std::less<>>& rows() const noexcept;

    std::vector<LedgerRow> search(
        const Query& query = {},
        SortField sort = SortField::id,
        bool descending = false) const;
    std::vector<LedgerRow> search_preset(std::string_view preset_id) const;

    TemplateResult evaluate_template(std::string_view template_id,
                                     std::string_view row_id,
                                     Platform platform) const;
    ConversionReport evaluate_windows_conversion() const;

    void merge(const Registry& other);
    std::string encode() const;
    static std::optional<Registry> decode(std::string_view input);

private:
    using SuiteKey = std::pair<std::string, Platform>;

    std::map<std::string, LedgerRow, std::less<>> rows_;
    std::map<SuiteKey, SuiteResult> suites_;
    std::map<std::string, Preset, std::less<>> presets_;
    std::map<std::string, SuiteTemplate, std::less<>> templates_;
};

} // namespace lumen::convplan
