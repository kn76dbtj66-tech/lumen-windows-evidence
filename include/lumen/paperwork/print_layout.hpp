#pragma once
// Print layout model: paper sizes, margins, column-width allocation and
// pagination for paperwork tables. Pure computation — the HTML exporter
// turns this into @page CSS, a future PDF/QPrinter path can consume the
// same page ranges directly.
#include "lumen/paperwork/paperwork.hpp"
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace lumen::paperwork {

enum class Paper { A5, A4, A3, Letter, Legal };

struct PaperSize {
    double widthMm = 210.0;
    double heightMm = 297.0;
};
[[nodiscard]] PaperSize paperSizeMm(Paper paper);
[[nodiscard]] const char* paperName(Paper paper);   // "A4", "Letter", ...

struct PageSetup {
    Paper paper = Paper::A4;
    bool landscape = false;
    double marginTopMm = 12.0;
    double marginBottomMm = 12.0;
    double marginLeftMm = 12.0;
    double marginRightMm = 12.0;
    double fontPt = 9.0;
    double headerMm = 10.0;   // reserved for report title block on page 1
    double footerMm = 8.0;    // reserved for page number footer
    bool repeatHeaderRow = true;

    [[nodiscard]] PaperSize pageMm() const;          // orientation applied
    [[nodiscard]] double printableWidthMm() const;
    [[nodiscard]] double printableHeightMm() const; // minus margins/header/footer
    [[nodiscard]] double rowHeightMm() const;       // from fontPt
    // Empty string when usable, else a human-readable problem.
    [[nodiscard]] std::string validate() const;
};

struct TableLayout {
    bool ok = false;
    std::string error;
    double printableWidthMm = 0.0;
    double printableHeightMm = 0.0;
    double rowHeightMm = 0.0;
    int rowsPerPage = 0;                       // data rows, header excluded
    double scale = 1.0;                        // <1 when columns had to shrink
    std::vector<double> columnWidthsMm;        // sums to printable width
    int pageCount = 0;                         // 0 for an empty table? no: 1
    // [begin, end) data-row ranges, one per page; covers every row once.
    std::vector<std::pair<std::size_t, std::size_t>> pageRowRanges;
};

[[nodiscard]] TableLayout layoutTable(const Table& table, const PageSetup& setup);

struct ReportPage {
    int pageNumber = 1;          // 1-based, across the whole report
    std::size_t tableIndex = 0;
    std::size_t rowBegin = 0;    // [rowBegin, rowEnd) within that table
    std::size_t rowEnd = 0;
    bool firstPageOfTable = true;
};

struct PaginatedReport {
    bool ok = false;
    std::string error;
    std::vector<ReportPage> pages;
    std::vector<TableLayout> tableLayouts;   // parallel to Report::tables
    [[nodiscard]] int totalPages() const { return static_cast<int>(pages.size()); }
};

// Each table starts on a fresh page (standard paperwork behaviour).
[[nodiscard]] PaginatedReport paginateReport(const Report& report,
                                             const PageSetup& setup = {});

// CSS @page rule for the setup, e.g.
// "@page { size: A4 landscape; margin: 12mm 12mm 12mm 12mm; }"
[[nodiscard]] std::string cssPageRule(const PageSetup& setup);

} // namespace lumen::paperwork
