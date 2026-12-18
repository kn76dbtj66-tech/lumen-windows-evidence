#include "lumen/convplan/convplan.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

using namespace lumen::convplan;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                      \
    do {                                                                       \
        ++checks;                                                              \
        if (!(expression)) {                                                   \
            ++failures;                                                        \
            std::cerr << "FAIL line " << __LINE__ << ": " << #expression      \
                      << '\n';                                                 \
        }                                                                      \
    } while (false)

LedgerRow make_row(std::string id, double weight, Status status,
                   Platform platform, bool depth,
                   std::vector<std::string> tags = {}) {
    LedgerRow result;
    result.id = std::move(id);
    result.weight = weight;
    result.status = status;
    result.platform = platform;
    result.depth_complete = depth;
    result.ai_hooks = {true, true, true, true, true, true};
    result.perf_budget = {true, true, true};
    result.tags = std::move(tags);
    return result;
}

SuiteResult make_suite(std::string id, Platform platform, bool passed,
                      std::vector<std::string> checks_run = {}) {
    return {std::move(id), platform, passed, std::move(checks_run)};
}

const Conversion* find_conversion(const ConversionReport& report,
                                  std::string_view id) {
    for (const Conversion& conversion : report.rows) {
        if (conversion.row_id == id) return &conversion;
    }
    return nullptr;
}

} // namespace

int main() {
    Registry conversions;
    CHECK(conversions.add_row(make_row(
        "candidate", 2.0, Status::partial, Platform::windows_target, true)));
    CHECK(conversions.add_row(make_row(
        "blocked", 1.0, Status::blocked, Platform::windows_target, true)));
    CHECK(conversions.add_row(make_row(
        "planned", 1.0, Status::planned, Platform::windows_target, true)));

    LedgerRow no_depth =
        make_row("no-depth", 1.0, Status::implemented,
                 Platform::windows_target, false);
    CHECK(conversions.add_row(no_depth));

    LedgerRow no_ai =
        make_row("no-ai", 1.0, Status::partial,
                 Platform::windows_target, true);
    no_ai.ai_hooks.teach = false;
    CHECK(conversions.add_row(no_ai));

    LedgerRow no_perf =
        make_row("no-perf", 1.0, Status::implemented,
                 Platform::windows_target, true);
    no_perf.perf_budget.benchmark = false;
    CHECK(conversions.add_row(no_perf));

    CHECK(conversions.add_row(make_row(
        "old-linux", 2.0, Status::verified, Platform::posix_target, true)));
    CHECK(conversions.add_row(make_row(
        "already-windows", 1.0, Status::verified,
        Platform::windows_target, true)));

    CHECK(conversions.add_suite(make_suite(
        "candidate", Platform::windows_target, true, {"build"})));
    CHECK(conversions.add_suite(make_suite(
        "blocked", Platform::windows_target, true)));
    CHECK(conversions.add_suite(make_suite(
        "planned", Platform::windows_target, true)));
    CHECK(conversions.add_suite(make_suite(
        "no-depth", Platform::windows_target, true)));
    CHECK(conversions.add_suite(make_suite(
        "no-ai", Platform::windows_target, true)));
    CHECK(conversions.add_suite(make_suite(
        "no-perf", Platform::windows_target, true)));
    CHECK(conversions.add_suite(make_suite(
        "old-linux", Platform::windows_target, true)));
    CHECK(conversions.add_suite(make_suite(
        "already-windows", Platform::windows_target, true)));

    const ConversionReport report = conversions.evaluate_windows_conversion();
    CHECK(report.rows.size() == 8U);
    CHECK((std::abs(report.points_gained - 2.5) < 1e-9));
    CHECK(find_conversion(report, "candidate") != nullptr);
    CHECK(find_conversion(report, "candidate")->converted);
    CHECK(find_conversion(report, "blocked") != nullptr);
    CHECK(!find_conversion(report, "blocked")->converted);
    CHECK(find_conversion(report, "planned") != nullptr);
    CHECK(!find_conversion(report, "planned")->converted);
    CHECK(find_conversion(report, "no-depth") != nullptr);
    CHECK(!find_conversion(report, "no-depth")->converted);
    CHECK(find_conversion(report, "no-ai") != nullptr);
    CHECK(!find_conversion(report, "no-ai")->converted);
    CHECK(find_conversion(report, "no-perf") != nullptr);
    CHECK(!find_conversion(report, "no-perf")->converted);
    CHECK(find_conversion(report, "old-linux") != nullptr);
    CHECK(find_conversion(report, "old-linux")->converted);
    CHECK(find_conversion(report, "old-linux")->platform ==
          Platform::windows_target);
    CHECK(find_conversion(report, "already-windows") != nullptr);
    CHECK(!find_conversion(report, "already-windows")->converted);
    CHECK((std::abs(report.points_before - 3.75) < 1e-9));
    CHECK((std::abs(report.points_after - 6.25) < 1e-9));

    Registry left;
    Registry right;
    LedgerRow shared = make_row(
        "shared", 1.0, Status::partial, Platform::docs, true, {"same"});
    LedgerRow replacement = shared;
    replacement.weight = 2.0;
    CHECK(left.add_row(shared));
    CHECK(right.add_row(replacement));
    CHECK(left.add_suite(make_suite("shared", Platform::windows_target,
                                    true, {"old"})));
    CHECK(right.add_suite(make_suite("shared", Platform::windows_target,
                                     true, {"new"})));
    CHECK(right.add_template({"merge-check", {"new"}}));
    left.merge(right);
    CHECK(left.row("shared").has_value());
    CHECK((left.row("shared")->weight == 2.0));
    CHECK(left.evaluate_template("merge-check", "shared",
                                 Platform::windows_target) ==
          TemplateResult::passed);

    Registry templates;
    CHECK(templates.add_template({"strict", {"audit", "compile"}}));
    CHECK(templates.evaluate_template("strict", "absent",
                                       Platform::windows_target) ==
          TemplateResult::missing);
    CHECK(templates.add_suite(make_suite(
        "present", Platform::windows_target, true, {"compile"})));
    CHECK(templates.evaluate_template("strict", "present",
                                      Platform::windows_target) ==
          TemplateResult::failed);
    CHECK(templates.add_suite(make_suite(
        "complete", Platform::windows_target, true, {"audit", "compile"})));
    CHECK(templates.evaluate_template("strict", "complete",
                                      Platform::windows_target) ==
          TemplateResult::passed);
    CHECK(templates.add_suite(make_suite(
        "failed-suite", Platform::windows_target, false,
        {"audit", "compile"})));
    CHECK(templates.evaluate_template("strict", "failed-suite",
                                      Platform::windows_target) ==
          TemplateResult::failed);

    Registry searchable;
    CHECK(searchable.add_row(make_row(
        "doc-z", 3.0, Status::partial, Platform::docs, true, {"needle"})));
    CHECK(searchable.add_row(make_row(
        "doc-a", 3.0, Status::partial, Platform::docs, true, {"needle"})));
    CHECK(searchable.add_row(make_row(
        "doc-b", 4.0, Status::partial, Platform::docs, true, {"other"})));
    CHECK(searchable.add_row(make_row(
        "doc-verified", 9.0, Status::verified, Platform::docs, true,
        {"needle"})));

    Query query;
    query.text = "NEEDLE";
    query.status = Status::partial;
    query.platform = Platform::docs;
    const auto sorted =
        searchable.search(query, SortField::weight, true);
    CHECK(sorted.size() == 2U);
    CHECK(sorted[0].id == "doc-a");
    CHECK(sorted[1].id == "doc-z");
    CHECK(searchable.add_preset(
        {"descending", query, SortField::weight, true}));
    const auto preset_rows = searchable.search_preset("descending");
    CHECK(preset_rows.size() == 2U);
    CHECK(preset_rows[0].id == "doc-a");
    CHECK(preset_rows[1].id == "doc-z");

    Registry canonical;
    CHECK(canonical.add_row(make_row(
        "row\"one", 2.5, Status::partial, Platform::posix_target, true,
        {"zeta", "alpha"})));
    const std::string expected =
        R"JSON({"version":1,"rows":[{"id":"row\"one","weight":2.5,"status":"partial","platform":"linux","depth_complete":true,"ai_hooks":{"read":true,"suggest":true,"preview":true,"apply":true,"teach":true,"explain":true},"perf_budget":{"numeric":true,"benchmark":true,"regression_gate":true},"tags":["alpha","zeta"]}],"suites":[],"presets":[],"templates":[]})JSON";
    CHECK(canonical.encode() == expected);
    const auto canonical_decoded = Registry::decode(expected);
    CHECK(canonical_decoded.has_value());
    if (canonical_decoded) {
        CHECK(canonical_decoded->encode() == expected);
        CHECK((canonical_decoded->row("row\"one")->tags ==
               std::vector<std::string>{"alpha", "zeta"}));
    }

    Registry full;
    CHECK(full.add_row(make_row(
        "full", 3.25, Status::implemented, Platform::multi_target, true,
        {"z", "a"})));
    CHECK(full.add_suite(make_suite(
        "full", Platform::windows_target, true, {"second", "first"})));
    CHECK(full.add_preset({"p", query, SortField::status, false}));
    CHECK(full.add_template({"t", {"second", "first"}}));
    const std::string encoded = full.encode();
    const auto decoded = Registry::decode(encoded);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->encode() == encoded);
        CHECK(decoded->evaluate_template("t", "full",
                                         Platform::windows_target) ==
              TemplateResult::passed);
    }
    CHECK(!Registry::decode("{").has_value());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
    } else {
        std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks
                  << '\n';
    }
    return failures == 0 ? 0 : 1;
}
