// CSV / HTML / plain-text paperwork exporters. See export.hpp.
#include "lumen/paperwork/export.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lumen::paperwork {
namespace {

// API paths are UTF-8; std::filesystem::path(std::string) would decode
// them with the ANSI code page on Windows and mangle non-ASCII names.
std::filesystem::path utf8Path(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
}  // namespace

// ---------------------------------------------------------------------------
// CSV
// ---------------------------------------------------------------------------
std::string escapeCsvField(std::string_view field, const CsvOptions& options) {
    std::string value(field);
    // Spreadsheet formula injection guard: a cell an operator typed as
    // "=SUM(...)" in a fixture name must stay text when opened in Excel.
    if (options.guardFormulas && !value.empty() &&
        (value[0] == '=' || value[0] == '+' || value[0] == '-' ||
         value[0] == '@' || value[0] == '\t' || value[0] == '\r'))
        value.insert(value.begin(), '\'');
    const bool needsQuotes =
        value.find(options.delimiter) != std::string::npos ||
        value.find('"') != std::string::npos ||
        value.find('\n') != std::string::npos ||
        value.find('\r') != std::string::npos;
    if (!needsQuotes) return value;
    std::string out = "\"";
    for (char c : value) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    out += '"';
    return out;
}

namespace {

void appendCsvRow(std::string& out, const std::vector<std::string>& cells,
                  const CsvOptions& options) {
    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (i) out += options.delimiter;
        out += escapeCsvField(cells[i], options);
    }
    out += options.lineEnding;
}

} // namespace

std::string tableToCsv(const Table& table, const CsvOptions& options) {
    std::string out;
    if (options.bom) out += "\xEF\xBB\xBF";
    appendCsvRow(out, table.columns, options);
    for (const auto& row : table.rows) appendCsvRow(out, row, options);
    return out;
}

std::string reportToCsv(const Report& report, const CsvOptions& options) {
    std::string out;
    if (options.bom) out += "\xEF\xBB\xBF";
    appendCsvRow(out, {report.title}, options);
    if (!report.subtitle.empty()) appendCsvRow(out, {report.subtitle}, options);
    for (const auto& [label, value] : report.meta)
        appendCsvRow(out, {label, value}, options);
    for (const auto& table : report.tables) {
        out += options.lineEnding;
        if (!table.title.empty()) appendCsvRow(out, {table.title}, options);
        appendCsvRow(out, table.columns, options);
        for (const auto& row : table.rows) appendCsvRow(out, row, options);
        if (!table.footnote.empty()) appendCsvRow(out, {table.footnote}, options);
    }
    if (!report.warnings.empty()) {
        out += options.lineEnding;
        appendCsvRow(out, {"Warnings"}, options);
        for (const auto& w : report.warnings) appendCsvRow(out, {w}, options);
    }
    if (!report.notes.empty()) {
        out += options.lineEnding;
        appendCsvRow(out, {"Notes"}, options);
        for (const auto& n : report.notes) appendCsvRow(out, {n}, options);
    }
    return out;
}

// ---------------------------------------------------------------------------
// HTML
// ---------------------------------------------------------------------------
std::string escapeHtml(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&#39;"; break;
        default: out += c;
        }
    }
    return out;
}

std::string reportToHtml(const Report& report, const HtmlOptions& options) {
    const PageSetup& page = options.page;
    std::ostringstream html;
    html << "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
         << "<title>" << escapeHtml(report.title);
    if (!report.showName.empty()) html << " — " << escapeHtml(report.showName);
    html << "</title>\n<style>\n"
         << cssPageRule(page) << "\n"
         << "body { font-family: -apple-system, 'Segoe UI', Roboto, Helvetica, "
            "Arial, sans-serif; color: #16181f; margin: 0; font-size: "
         << page.fontPt << "pt; }\n"
         << "h1 { font-size: 16pt; margin: 0 0 2mm; }\n"
         << "h2 { font-size: 11pt; margin: 6mm 0 2mm; }\n"
         << ".subtitle { color: #555; margin-bottom: 3mm; }\n"
         << "table.meta { border-collapse: collapse; margin-bottom: 4mm; }\n"
         << "table.meta td { padding: 0.6mm 4mm 0.6mm 0; }\n"
         << "table.meta td:first-child { font-weight: 600; color: #444; }\n"
         << "table.data { border-collapse: collapse; width: 100%; }\n"
         << "table.data th, table.data td { border: 0.2mm solid #c9ccd6; "
            "padding: 1mm 1.6mm; text-align: left; vertical-align: top; }\n"
         << "table.data thead { display: table-header-group; }\n"
         << "table.data tr { page-break-inside: avoid; }\n";
    if (options.darkHeader)
        html << "table.data th { background: #2b2e3d; color: #fff; "
                "-webkit-print-color-adjust: exact; print-color-adjust: exact; }\n";
    else
        html << "table.data th { background: #e8eaf2; }\n";
    html << "table.data tbody tr:nth-child(even) { background: #f4f5f9; "
            "-webkit-print-color-adjust: exact; print-color-adjust: exact; }\n"
         << ".footnote, .notes { color: #555; font-size: 8.5pt; margin-top: 2mm; }\n"
         << ".warnings { border: 0.3mm solid #d97706; background: #fff7e8; "
            "padding: 3mm 4mm; margin-top: 5mm; "
            "-webkit-print-color-adjust: exact; print-color-adjust: exact; }\n"
         << ".warnings h2 { margin-top: 0; color: #92400e; }\n"
         << ".page-break { page-break-before: always; }\n"
         << "@media print { body { margin: 0; } }\n"
         << "</style>\n</head>\n<body>\n";

    html << "<h1>" << escapeHtml(report.title) << "</h1>\n";
    if (!report.subtitle.empty())
        html << "<div class=\"subtitle\">" << escapeHtml(report.subtitle)
             << "</div>\n";
    if (!report.meta.empty()) {
        html << "<table class=\"meta\">\n";
        for (const auto& [label, value] : report.meta)
            html << "<tr><td>" << escapeHtml(label) << "</td><td>"
                 << escapeHtml(value) << "</td></tr>\n";
        html << "</table>\n";
    }

    for (std::size_t ti = 0; ti < report.tables.size(); ++ti) {
        const Table& table = report.tables[ti];
        const bool breakBefore = options.pageBreakBetweenTables && ti > 0;
        if (!table.title.empty())
            html << "<h2" << (breakBefore ? " class=\"page-break\"" : "") << ">"
                 << escapeHtml(table.title) << "</h2>\n";
        html << "<table class=\"data"
             << (breakBefore && table.title.empty() ? " page-break" : "")
             << "\">\n<thead><tr>";
        // Column widths from the print layout model (percentages of page).
        const TableLayout layout = layoutTable(table, page);
        for (std::size_t c = 0; c < table.columns.size(); ++c) {
            html << "<th";
            if (layout.ok && layout.printableWidthMm > 0 &&
                c < layout.columnWidthsMm.size()) {
                char buf[64];
                std::snprintf(buf, sizeof buf, " style=\"width:%.1f%%\"",
                              100.0 * layout.columnWidthsMm[c] /
                                  layout.printableWidthMm);
                html << buf;
            }
            html << ">" << escapeHtml(table.columns[c]) << "</th>";
        }
        html << "</tr></thead>\n<tbody>\n";
        for (const auto& row : table.rows) {
            html << "<tr>";
            for (std::size_t c = 0; c < table.columns.size(); ++c)
                html << "<td>"
                     << escapeHtml(c < row.size() ? row[c] : std::string{})
                     << "</td>";
            html << "</tr>\n";
        }
        html << "</tbody>\n</table>\n";
        if (!table.footnote.empty())
            html << "<div class=\"footnote\">" << escapeHtml(table.footnote)
                 << "</div>\n";
    }

    if (!report.warnings.empty()) {
        html << "<div class=\"warnings\"><h2>Warnings</h2><ul>\n";
        for (const auto& w : report.warnings)
            html << "<li>" << escapeHtml(w) << "</li>\n";
        html << "</ul></div>\n";
    }
    if (!report.notes.empty()) {
        html << "<div class=\"notes\">";
        for (const auto& n : report.notes) html << escapeHtml(n) << "<br>\n";
        html << "</div>\n";
    }
    html << "</body>\n</html>\n";
    return html.str();
}

// ---------------------------------------------------------------------------
// Plain text
// ---------------------------------------------------------------------------
namespace {

std::string truncateCell(const std::string& cell, std::size_t maxWidth) {
    // Work on bytes but never split a UTF-8 sequence at the cut point.
    std::string flat = cell;
    std::replace(flat.begin(), flat.end(), '\n', ' ');
    std::replace(flat.begin(), flat.end(), '\t', ' ');
    if (flat.size() <= maxWidth) return flat;
    std::size_t cut = maxWidth > 1 ? maxWidth - 1 : 0;
    while (cut > 0 && (static_cast<unsigned char>(flat[cut]) & 0xC0) == 0x80)
        --cut;
    return flat.substr(0, cut) + "…";
}

} // namespace

std::string reportToText(const Report& report, const TextOptions& options) {
    std::ostringstream out;
    out << report.title << "\n";
    if (!report.subtitle.empty()) out << report.subtitle << "\n";
    for (const auto& [label, value] : report.meta)
        out << label << ": " << value << "\n";

    for (const auto& table : report.tables) {
        out << "\n";
        if (!table.title.empty()) out << table.title << "\n";
        const std::size_t cols = table.columns.size();
        std::vector<std::size_t> widths(cols, 0);
        for (std::size_t c = 0; c < cols; ++c)
            widths[c] = std::min(options.maxColumnWidth, table.columns[c].size());
        for (const auto& row : table.rows)
            for (std::size_t c = 0; c < cols && c < row.size(); ++c)
                widths[c] = std::max(
                    widths[c],
                    std::min(options.maxColumnWidth, row[c].size()));

        auto emitRow = [&](const std::vector<std::string>& cells) {
            for (std::size_t c = 0; c < cols; ++c) {
                if (c) out << " | ";
                std::string cell = truncateCell(c < cells.size() ? cells[c] : "",
                                                widths[c]);
                out << cell;
                if (cell.size() < widths[c])
                    out << std::string(widths[c] - cell.size(), ' ');
            }
            out << "\n";
        };
        emitRow(table.columns);
        for (std::size_t c = 0; c < cols; ++c) {
            if (c) out << "-+-";
            out << std::string(widths[c], '-');
        }
        out << "\n";
        for (const auto& row : table.rows) emitRow(row);
        if (!table.footnote.empty()) out << table.footnote << "\n";
    }
    if (!report.warnings.empty()) {
        out << "\nWarnings:\n";
        for (const auto& w : report.warnings) out << "  ! " << w << "\n";
    }
    if (!report.notes.empty()) {
        out << "\nNotes:\n";
        for (const auto& n : report.notes) out << "  " << n << "\n";
    }
    return out.str();
}

bool writeTextFile(const std::string& path, const std::string& content,
                   std::string* error) {
    std::ofstream file(utf8Path(path), std::ios::binary | std::ios::trunc);
    if (!file) {
        if (error) *error = "Cannot open '" + path + "' for writing";
        return false;
    }
    file << content;
    if (!file) {
        if (error) *error = "Failed writing '" + path + "'";
        return false;
    }
    return true;
}

} // namespace lumen::paperwork
