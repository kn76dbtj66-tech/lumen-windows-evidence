#include "lumen/paper2/export.hpp"

#include "lumen/paperwork/export.hpp"
#include <filesystem>
#include <set>

namespace lumen::paper2 {
namespace {

std::string renderReport(const paperwork::Report& report, ExportFormat format) {
    switch (format) {
        case ExportFormat::Csv: return paperwork::reportToCsv(report);
        case ExportFormat::Html: return paperwork::reportToHtml(report);
        case ExportFormat::Text: return paperwork::reportToText(report);
        case ExportFormat::Json:
        case ExportFormat::Svg: return {};  // handled by the model itself
    }
    return {};
}

} // namespace

std::size_t ExportBundle::totalBytes() const {
    std::size_t total = 0;
    for (const auto& d : documents) total += d.bytes();
    return total;
}

const ExportDocument* ExportBundle::find(const std::string& filename) const {
    for (const auto& d : documents)
        if (d.filename == filename) return &d;
    return nullptr;
}

std::string ExportBundle::manifestJson() const {
    std::string s = "{\n  \"document\": \"lumen-paperwork-bundle\",\n  \"header\": {";
    bool first = true;
    for (const auto& [label, value] : header.titleBlock()) {
        s += first ? "\n" : ",\n";
        first = false;
        s += "    " + jsonEscape(label) + ": " + jsonEscape(value);
    }
    s += first ? "},\n" : "\n  },\n";
    s += "  \"totalBytes\": " + std::to_string(totalBytes()) + ",\n  \"files\": [";
    for (std::size_t i = 0; i < documents.size(); ++i) {
        const ExportDocument& d = documents[i];
        s += i ? ",\n" : "\n";
        s += "    {\"file\": " + jsonEscape(d.filename) +
             ", \"kind\": " + jsonEscape(d.kind) +
             ", \"format\": " + jsonEscape(toString(d.format)) +
             ", \"mime\": " + jsonEscape(mimeType(d.format)) +
             ", \"bytes\": " + std::to_string(d.bytes()) +
             ", \"fnv1a64\": " + jsonEscape(d.checksum()) + "}";
    }
    s += documents.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return s;
}

ExportBundle buildExportBundle(const LightingPlot* plot,
                               const PatchSheetModel* patchSheet,
                               const std::vector<CueSheetModel>& cueSheets,
                               ExportBundleOptions options) {
    ExportBundle bundle;
    if (plot) bundle.header = plot->header;
    else if (patchSheet) bundle.header = patchSheet->header;
    else if (!cueSheets.empty()) bundle.header = cueSheets.front().header;

    std::set<std::string> usedNames;
    auto add = [&](std::string kind, ExportFormat format, std::string content,
                   const DocumentHeader& header) {
        if (content.empty()) return;
        std::string filename = suggestedFilename(header, kind, format);
        if (usedNames.count(filename)) {  // de-duplicate: name-2.ext, name-3.ext...
            const std::string ext = "." + std::string(fileExtension(format));
            const std::string stem = filename.substr(0, filename.size() - ext.size());
            int n = 2;
            while (usedNames.count(stem + "-" + std::to_string(n) + ext)) ++n;
            filename = stem + "-" + std::to_string(n) + ext;
        }
        usedNames.insert(filename);
        bundle.documents.push_back(
            ExportDocument{std::move(kind), format, filename, std::move(content)});
    };

    if (plot) {
        for (ExportFormat format : options.plotFormats) {
            std::string content = format == ExportFormat::Svg
                                      ? plot->toSvg(options.plotWidthMm, options.plotHeightMm)
                                      : renderReport(plot->toReport(), format);
            add("Lighting Plot", format, std::move(content), plot->header);
        }
    }
    if (patchSheet) {
        for (ExportFormat format : options.patchFormats) {
            std::string content = format == ExportFormat::Json
                                      ? patchSheet->toJson()
                                      : renderReport(patchSheet->toReport(), format);
            add("Patch Sheet", format, std::move(content), patchSheet->header);
        }
    }
    for (const auto& cueSheet : cueSheets) {
        const std::string kind =
            "Cue Sheet Seq " + std::to_string(cueSheet.sequenceId);
        for (ExportFormat format : options.cueFormats) {
            std::string content;
            if (format == ExportFormat::Json) content = cueSheet.toJson();
            else if (format == ExportFormat::Text) content = cueSheet.callerScript();
            else content = renderReport(cueSheet.toReport(), format);
            add(kind, format, std::move(content), cueSheet.header);
        }
    }
    return bundle;
}

bool writeExportBundle(const std::string& directory, const ExportBundle& bundle,
                       std::string* error) {
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec) {
        if (error) *error = "cannot create directory " + directory + ": " + ec.message();
        return false;
    }
    std::size_t written = 0;
    for (const auto& doc : bundle.documents) {
        std::string fileError;
        const std::string path =
            (std::filesystem::path(directory) / doc.filename).string();
        if (!paperwork::writeTextFile(path, doc.content, &fileError)) {
            if (error)
                *error = fileError + " (" + std::to_string(written) + " file(s) written)";
            return false;
        }
        ++written;
    }
    std::string fileError;
    const std::string manifestPath =
        (std::filesystem::path(directory) / "manifest.json").string();
    if (!paperwork::writeTextFile(manifestPath, bundle.manifestJson(), &fileError)) {
        if (error) *error = fileError;
        return false;
    }
    return true;
}

} // namespace lumen::paper2
