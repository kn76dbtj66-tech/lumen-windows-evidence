// Print layout model. See print_layout.hpp.
#include "lumen/paperwork/print_layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::paperwork {

PaperSize paperSizeMm(Paper paper) {
    switch (paper) {
    case Paper::A5: return {148.0, 210.0};
    case Paper::A4: return {210.0, 297.0};
    case Paper::A3: return {297.0, 420.0};
    case Paper::Letter: return {215.9, 279.4};
    case Paper::Legal: return {215.9, 355.6};
    }
    return {210.0, 297.0};
}

const char* paperName(Paper paper) {
    switch (paper) {
    case Paper::A5: return "A5";
    case Paper::A4: return "A4";
    case Paper::A3: return "A3";
    case Paper::Letter: return "Letter";
    case Paper::Legal: return "Legal";
    }
    return "A4";
}

PaperSize PageSetup::pageMm() const {
    PaperSize s = paperSizeMm(paper);
    if (landscape) std::swap(s.widthMm, s.heightMm);
    return s;
}

double PageSetup::printableWidthMm() const {
    return pageMm().widthMm - marginLeftMm - marginRightMm;
}

double PageSetup::printableHeightMm() const {
    return pageMm().heightMm - marginTopMm - marginBottomMm - headerMm - footerMm;
}

double PageSetup::rowHeightMm() const {
    // 1pt = 0.3528mm; 1.35 line spacing + 1.2mm cell padding.
    return fontPt * 0.3528 * 1.35 + 1.2;
}

std::string PageSetup::validate() const {
    if (marginTopMm < 0 || marginBottomMm < 0 || marginLeftMm < 0 ||
        marginRightMm < 0)
        return "Margins must not be negative";
    if (fontPt < 5.0 || fontPt > 24.0)
        return "Font size must be between 5pt and 24pt";
    if (printableWidthMm() < 40.0)
        return "Printable width under 40mm — reduce side margins";
    if (printableHeightMm() < 30.0)
        return "Printable height under 30mm — reduce margins/header/footer";
    return {};
}

TableLayout layoutTable(const Table& table, const PageSetup& setup) {
    TableLayout out;
    if (const std::string problem = setup.validate(); !problem.empty()) {
        out.error = problem;
        return out;
    }
    out.printableWidthMm = setup.printableWidthMm();
    out.printableHeightMm = setup.printableHeightMm();
    out.rowHeightMm = setup.rowHeightMm();

    // One header row is reserved on every page when repeating (and on the
    // first page regardless).
    const double bodyMm = out.printableHeightMm - out.rowHeightMm;
    out.rowsPerPage = static_cast<int>(std::floor(bodyMm / out.rowHeightMm));
    if (out.rowsPerPage < 1) {
        out.error = "No room for even one data row at this font size";
        return out;
    }

    // Column widths: explicit weights win, else estimate from content
    // (longest cell, capped) so wide text columns get room.
    const std::size_t cols = table.columns.size();
    std::vector<double> weights(cols, 1.0);
    if (table.columnWeights.size() == cols) {
        weights = table.columnWeights;
    } else {
        for (std::size_t c = 0; c < cols; ++c) {
            std::size_t longest = table.columns[c].size();
            for (const auto& row : table.rows)
                if (c < row.size()) longest = std::max(longest, row[c].size());
            weights[c] = static_cast<double>(std::clamp<std::size_t>(longest, 4, 40));
        }
    }
    double weightSum = 0.0;
    for (double& w : weights) { w = std::max(w, 0.1); weightSum += w; }

    // Natural width: ~0.22mm per character-unit at 9pt, scaled by font.
    // scale < 1 tells the renderer text will be tight / wrapping.
    const double charMm = 0.22 * (setup.fontPt / 9.0) * 10.0;  // per weight unit
    const double naturalMm = weightSum * charMm;
    out.scale = naturalMm > 0 ? std::min(1.0, out.printableWidthMm / naturalMm) : 1.0;

    out.columnWidthsMm.resize(cols);
    for (std::size_t c = 0; c < cols; ++c)
        out.columnWidthsMm[c] = out.printableWidthMm * weights[c] / weightSum;

    const std::size_t rows = table.rows.size();
    if (rows == 0) {
        out.pageRowRanges.push_back({0, 0});
    } else {
        for (std::size_t begin = 0; begin < rows;
             begin += static_cast<std::size_t>(out.rowsPerPage)) {
            const std::size_t end =
                std::min(rows, begin + static_cast<std::size_t>(out.rowsPerPage));
            out.pageRowRanges.push_back({begin, end});
        }
    }
    out.pageCount = static_cast<int>(out.pageRowRanges.size());
    out.ok = true;
    return out;
}

PaginatedReport paginateReport(const Report& report, const PageSetup& setup) {
    PaginatedReport out;
    if (const std::string problem = setup.validate(); !problem.empty()) {
        out.error = problem;
        return out;
    }
    int page = 1;
    for (std::size_t i = 0; i < report.tables.size(); ++i) {
        TableLayout layout = layoutTable(report.tables[i], setup);
        if (!layout.ok) {
            out.error = layout.error;
            out.tableLayouts.clear();
            out.pages.clear();
            return out;
        }
        bool first = true;
        for (const auto& [begin, end] : layout.pageRowRanges) {
            out.pages.push_back({page++, i, begin, end, first});
            first = false;
        }
        out.tableLayouts.push_back(std::move(layout));
    }
    if (out.pages.empty())  // report with no tables still prints one page
        out.pages.push_back({1, 0, 0, 0, true});
    out.ok = true;
    return out;
}

std::string cssPageRule(const PageSetup& setup) {
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "@page { size: %s%s; margin: %.1fmm %.1fmm %.1fmm %.1fmm; }",
                  paperName(setup.paper), setup.landscape ? " landscape" : "",
                  setup.marginTopMm, setup.marginRightMm, setup.marginBottomMm,
                  setup.marginLeftMm);
    return buf;
}

} // namespace lumen::paperwork
