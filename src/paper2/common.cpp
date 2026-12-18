#include "lumen/paper2/common.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace lumen::paper2 {

std::vector<std::pair<std::string, std::string>> DocumentHeader::titleBlock() const {
    std::vector<std::pair<std::string, std::string>> out;
    auto add = [&](const char* label, const std::string& v) {
        if (!v.empty()) out.emplace_back(label, v);
    };
    add("Show", showName);
    add("Venue", venue);
    add("Lighting designer", designer);
    add("Drawn by", drawnBy);
    add("Date", date);
    add("Revision", revision);
    add("Sheet", sheetNumber);
    add("Notes", notes);
    return out;
}

const char* toString(Severity s) {
    switch (s) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Error: return "error";
    }
    return "warning";
}

std::string Issue::toString() const {
    std::string out = "[";
    out += paper2::toString(severity);
    out += "] " + code + ": " + message;
    return out;
}

int countSeverity(const std::vector<Issue>& issues, Severity s) {
    int n = 0;
    for (const auto& i : issues) if (i.severity == s) ++n;
    return n;
}

bool hasCode(const std::vector<Issue>& issues, std::string_view code) {
    return std::any_of(issues.begin(), issues.end(),
                       [&](const Issue& i) { return i.code == code; });
}

const char* toString(ExportFormat f) {
    switch (f) {
        case ExportFormat::Csv: return "CSV";
        case ExportFormat::Html: return "HTML";
        case ExportFormat::Text: return "Text";
        case ExportFormat::Json: return "JSON";
        case ExportFormat::Svg: return "SVG";
    }
    return "Text";
}

const char* fileExtension(ExportFormat f) {
    switch (f) {
        case ExportFormat::Csv: return "csv";
        case ExportFormat::Html: return "html";
        case ExportFormat::Text: return "txt";
        case ExportFormat::Json: return "json";
        case ExportFormat::Svg: return "svg";
    }
    return "txt";
}

const char* mimeType(ExportFormat f) {
    switch (f) {
        case ExportFormat::Csv: return "text/csv";
        case ExportFormat::Html: return "text/html";
        case ExportFormat::Text: return "text/plain";
        case ExportFormat::Json: return "application/json";
        case ExportFormat::Svg: return "image/svg+xml";
    }
    return "text/plain";
}

std::string sanitizeFilename(std::string_view name) {
    std::string out;
    bool lastDash = true;  // also trims leading separators
    for (unsigned char c : name) {
        if (std::isalnum(c) && c < 128) {
            out.push_back(static_cast<char>(c));
            lastDash = false;
        } else if (!lastDash) {
            out.push_back('-');
            lastDash = true;
        }
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "document" : out;
}

std::string suggestedFilename(const DocumentHeader& header,
                              std::string_view documentKind, ExportFormat format) {
    std::string stem;
    if (!header.showName.empty()) stem += sanitizeFilename(header.showName) + "_";
    stem += sanitizeFilename(documentKind);
    if (!header.revision.empty()) stem += "_Rev-" + sanitizeFilename(header.revision);
    return stem + "." + fileExtension(format);
}

std::string nextRevision(std::string_view revision) {
    if (revision.empty()) return "A";
    const bool allLetters = std::all_of(revision.begin(), revision.end(), [](unsigned char c) {
        return c >= 'A' && c <= 'Z';
    });
    if (allLetters) {
        std::string out(revision);
        int i = static_cast<int>(out.size()) - 1;
        for (; i >= 0; --i) {
            if (out[static_cast<std::size_t>(i)] < 'Z') {
                ++out[static_cast<std::size_t>(i)];
                return out;
            }
            out[static_cast<std::size_t>(i)] = 'A';
        }
        return "A" + out;  // Z -> AA, ZZ -> AAA
    }
    const bool allDigits = std::all_of(revision.begin(), revision.end(), [](unsigned char c) {
        return std::isdigit(c) != 0;
    });
    if (allDigits) {
        long long n = 0;
        for (char c : revision) n = n * 10 + (c - '0');
        return std::to_string(n + 1);
    }
    return std::string(revision);
}

std::string formatNumber(double value, int maxDecimals) {
    if (!std::isfinite(value)) return "0";
    if (maxDecimals < 0) maxDecimals = 0;
    if (maxDecimals > 6) maxDecimals = 6;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", maxDecimals, value);
    std::string out(buf);
    if (out.find('.') != std::string::npos) {
        while (!out.empty() && out.back() == '0') out.pop_back();
        if (!out.empty() && out.back() == '.') out.pop_back();
    }
    if (out == "-0" || out.empty()) out = "0";
    return out;
}

std::string formatCueNumber(double number) { return formatNumber(number, 3); }

std::string jsonEscape(std::string_view text) {
    std::string out = "\"";
    for (unsigned char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out += '"';
    return out;
}

bool containsIgnoreCase(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    if (needle.size() > haystack.size()) return false;
    auto lower = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (lower(static_cast<unsigned char>(haystack[i + j])) !=
                lower(static_cast<unsigned char>(needle[j]))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

std::uint64_t fnv1a64(std::string_view data) {
    std::uint64_t hash = 14695981039346656037ull;
    for (unsigned char c : data) {
        hash ^= c;
        hash *= 1099511628211ull;
    }
    return hash;
}

std::string checksumHex(std::string_view data) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx",
                  static_cast<unsigned long long>(fnv1a64(data)));
    return buf;
}

} // namespace lumen::paper2
