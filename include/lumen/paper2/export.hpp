#pragma once
// Export bundle: renders plot + patch sheet + cue sheets into a set of
// named documents (CSV/HTML/text/JSON/SVG) with a JSON manifest carrying
// byte counts and FNV-1a checksums, so a re-export after a rig change is
// diffable. Filenames are deterministic and de-duplicated within the bundle.
#include "lumen/paper2/common.hpp"
#include "lumen/paper2/cue_sheet.hpp"
#include "lumen/paper2/patch_sheet.hpp"
#include "lumen/paper2/plot.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace lumen::paper2 {

struct ExportDocument {
    std::string kind;        // "Lighting Plot", "Patch Sheet", "Cue Sheet Seq 1"
    ExportFormat format = ExportFormat::Csv;
    std::string filename;
    std::string content;
    [[nodiscard]] std::size_t bytes() const { return content.size(); }
    [[nodiscard]] std::string checksum() const { return checksumHex(content); }
};

struct ExportBundleOptions {
    std::vector<ExportFormat> plotFormats = {ExportFormat::Svg, ExportFormat::Csv};
    std::vector<ExportFormat> patchFormats = {ExportFormat::Csv, ExportFormat::Html,
                                              ExportFormat::Json};
    // Text = DSM caller script for cue sheets.
    std::vector<ExportFormat> cueFormats = {ExportFormat::Csv, ExportFormat::Html,
                                            ExportFormat::Json, ExportFormat::Text};
    double plotWidthMm = 420.0;   // A3 landscape default
    double plotHeightMm = 297.0;
};

struct ExportBundle {
    DocumentHeader header;
    std::vector<ExportDocument> documents;
    [[nodiscard]] std::size_t totalBytes() const;
    [[nodiscard]] const ExportDocument* find(const std::string& filename) const;
    // Manifest JSON: header, per-document kind/format/bytes/checksum.
    [[nodiscard]] std::string manifestJson() const;
};

// Any of plot/patch may be null to skip that document family.
[[nodiscard]] ExportBundle buildExportBundle(
    const LightingPlot* plot, const PatchSheetModel* patchSheet,
    const std::vector<CueSheetModel>& cueSheets,
    ExportBundleOptions options = {});

// Writes every document plus "manifest.json" into `directory` (created if
// needed). Returns false + message on the first failure; files already
// written stay written (reported in the message count).
bool writeExportBundle(const std::string& directory, const ExportBundle& bundle,
                       std::string* error = nullptr);

} // namespace lumen::paper2
