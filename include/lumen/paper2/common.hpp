#pragma once
// LUMEN paper2 -- depth layer over lumen::paperwork export models.
//
// paperwork/ renders generic string Tables to CSV/HTML/text and paginates
// them. paper2 adds the typed, show-semantic models a lighting department
// actually exports and checks before printing:
//   * plot.hpp        lighting plot (placements, symbols, legend, SVG)
//   * patch_sheet.hpp typed patch rows, column schema, groups, universe
//                     occupancy/fragmentation, structured issues, JSON
//   * cue_sheet.hpp   typed cue rows, triggers, act/scene groups, standby
//                     caller script, structured issues, JSON
//   * export.hpp      one deterministic export bundle + manifest/checksums
//
// Pure C++20, no Qt. Rendering reuses paperwork::Report/Table and its
// CSV/HTML/text exporters so every format shows the same numbers.
// Demo mode only: documents describe the virtual rig, nothing here can
// enable physical DMX/network output.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::paper2 {

// Title block shared by every exported document.
struct DocumentHeader {
    std::string showName;
    std::string venue;
    std::string designer;
    std::string drawnBy;
    std::string date;              // free text, e.g. "2026-12-17" (caller owns clock)
    std::string revision = "A";
    std::string sheetNumber;       // e.g. "LX-101"
    std::string notes;
    // Non-empty fields as label/value pairs, in title-block order.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> titleBlock() const;
};

// Structured diagnostic. paperwork::Report::warnings are plain strings;
// paper2 keeps severity + a stable machine code + the offending fixture/cue
// so the UI can jump to the problem and tests can assert on codes.
enum class Severity { Info, Warning, Error };
[[nodiscard]] const char* toString(Severity s);

struct Issue {
    Severity severity = Severity::Warning;
    std::string code;              // stable, e.g. "patch.overlap"
    std::string message;           // human-readable, English
    int fixtureId = 0;             // 0 = not fixture-specific
    std::optional<double> cueNumber;
    [[nodiscard]] std::string toString() const;  // "[error] patch.overlap: ..."
};

[[nodiscard]] int countSeverity(const std::vector<Issue>& issues, Severity s);
[[nodiscard]] bool hasCode(const std::vector<Issue>& issues, std::string_view code);

enum class ExportFormat { Csv, Html, Text, Json, Svg };
[[nodiscard]] const char* toString(ExportFormat f);       // "CSV", "HTML", ...
[[nodiscard]] const char* fileExtension(ExportFormat f);  // "csv", "html", ...
[[nodiscard]] const char* mimeType(ExportFormat f);

// Filesystem-safe stem: ASCII letters/digits kept, runs of anything else
// collapse to one '-', edges trimmed; empty result becomes "document".
[[nodiscard]] std::string sanitizeFilename(std::string_view name);
// "<Show>_<Kind>_Rev-<rev>.<ext>", sanitized; show/rev omitted when empty.
[[nodiscard]] std::string suggestedFilename(const DocumentHeader& header,
                                            std::string_view documentKind,
                                            ExportFormat format);
// "A"->"B", "Z"->"AA", "AZ"->"BA", "1"->"2", ""->"A", other text unchanged.
[[nodiscard]] std::string nextRevision(std::string_view revision);

// Number formatting shared by models/JSON: fixed decimals, trailing zeros
// and a trailing dot trimmed ("3.50"->"3.5", "3.00"->"3"). -0 prints "0".
[[nodiscard]] std::string formatNumber(double value, int maxDecimals = 2);
// Cue numbers: "5", "5.5", "5.25" (never "5.0").
[[nodiscard]] std::string formatCueNumber(double number);

[[nodiscard]] std::string jsonEscape(std::string_view text);  // quoted JSON string
[[nodiscard]] bool containsIgnoreCase(std::string_view haystack, std::string_view needle);

// FNV-1a 64-bit, hex (16 chars). Change detection for export manifests;
// explicitly NOT a cryptographic hash.
[[nodiscard]] std::uint64_t fnv1a64(std::string_view data);
[[nodiscard]] std::string checksumHex(std::string_view data);

} // namespace lumen::paper2
