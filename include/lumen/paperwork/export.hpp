#pragma once
// Paperwork exporters: CSV (RFC 4180), standalone print-ready HTML and
// fixed-width plain text. All offline, no external resources; HTML carries
// its own CSS including the @page rule from the print layout model.
#include "lumen/paperwork/paperwork.hpp"
#include "lumen/paperwork/print_layout.hpp"
#include <string>
#include <string_view>

namespace lumen::paperwork {

// ---------------------------------------------------------------------------
// CSV
// ---------------------------------------------------------------------------
struct CsvOptions {
    char delimiter = ',';        // ';' for locales where Excel expects it
    bool bom = false;            // UTF-8 BOM so Excel opens accents correctly
    bool guardFormulas = true;   // prefix cells starting = + - @ with '
    std::string lineEnding = "\r\n";   // RFC 4180
};

[[nodiscard]] std::string escapeCsvField(std::string_view field,
                                         const CsvOptions& options = {});
[[nodiscard]] std::string tableToCsv(const Table& table,
                                     const CsvOptions& options = {});
// Whole report: title/meta block, then each table under its own heading row,
// warnings last. Sections separated by a blank line.
[[nodiscard]] std::string reportToCsv(const Report& report,
                                      const CsvOptions& options = {});

// ---------------------------------------------------------------------------
// HTML (single self-contained file, print stylesheet included)
// ---------------------------------------------------------------------------
struct HtmlOptions {
    PageSetup page;
    bool darkHeader = true;      // Photon indigo header row (prints as grey
                                 // when the printer drops backgrounds)
    bool pageBreakBetweenTables = true;
};

[[nodiscard]] std::string escapeHtml(std::string_view text);
[[nodiscard]] std::string reportToHtml(const Report& report,
                                       const HtmlOptions& options = {});

// ---------------------------------------------------------------------------
// Plain text (fixed-width, for terminals / show notes / email)
// ---------------------------------------------------------------------------
struct TextOptions {
    std::size_t maxColumnWidth = 28;   // longer cells are truncated with …
};

[[nodiscard]] std::string reportToText(const Report& report,
                                       const TextOptions& options = {});

// Write UTF-8 text to a file (truncates). Returns false + message on error.
bool writeTextFile(const std::string& path, const std::string& content,
                   std::string* error = nullptr);

} // namespace lumen::paperwork
