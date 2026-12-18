#include "lumen/reliability/diagnostics.hpp"

#include <algorithm>

namespace lumen::reliability {
namespace {

void put16(std::string& b, std::uint16_t v) {
    b.push_back(static_cast<char>(v & 0xFF));
    b.push_back(static_cast<char>(v >> 8));
}
void put32(std::string& b, std::uint32_t v) {
    put16(b, static_cast<std::uint16_t>(v & 0xFFFF));
    put16(b, static_cast<std::uint16_t>(v >> 16));
}
std::uint16_t get16(const std::string& b, std::size_t at) {
    return static_cast<std::uint16_t>(
        static_cast<unsigned char>(b[at]) |
        (static_cast<unsigned char>(b[at + 1]) << 8));
}
std::uint32_t get32(const std::string& b, std::size_t at) {
    return get16(b, at) | (static_cast<std::uint32_t>(get16(b, at + 2)) << 16);
}

// Stored-entry ZIP (no compression): universally readable, zero deps.
std::string buildZip(const std::vector<std::pair<std::string, std::string>>& files) {
    std::string out;
    struct Central { std::string name; std::uint32_t crc, size, offset; };
    std::vector<Central> centrals;
    for (const auto& [name, data] : files) {
        const auto crc = crc32(data);
        centrals.push_back({name, crc, static_cast<std::uint32_t>(data.size()),
                            static_cast<std::uint32_t>(out.size())});
        put32(out, 0x04034b50); put16(out, 20); put16(out, 0);
        put16(out, 0); /* stored */ put16(out, 0); put16(out, 0);
        put32(out, crc);
        put32(out, static_cast<std::uint32_t>(data.size()));
        put32(out, static_cast<std::uint32_t>(data.size()));
        put16(out, static_cast<std::uint16_t>(name.size())); put16(out, 0);
        out += name;
        out += data;
    }
    const auto cdOffset = static_cast<std::uint32_t>(out.size());
    for (const auto& c : centrals) {
        put32(out, 0x02014b50); put16(out, 20); put16(out, 20); put16(out, 0);
        put16(out, 0); put16(out, 0); put16(out, 0);
        put32(out, c.crc); put32(out, c.size); put32(out, c.size);
        put16(out, static_cast<std::uint16_t>(c.name.size()));
        put16(out, 0); put16(out, 0); put16(out, 0); put16(out, 0);
        put32(out, 0); put32(out, c.offset);
        out += c.name;
    }
    put32(out, 0x06054b50); put16(out, 0); put16(out, 0);
    put16(out, static_cast<std::uint16_t>(centrals.size()));
    put16(out, static_cast<std::uint16_t>(centrals.size()));
    put32(out, static_cast<std::uint32_t>(out.size()) - cdOffset);
    put32(out, cdOffset);
    put16(out, 0);
    return out;
}

std::string jsonObject(const std::map<std::string, std::string>& kv) {
    std::string out = "{\n";
    bool first = true;
    for (const auto& [k, v] : kv) {
        out += std::string(first ? "" : ",\n") + "  " + jsonEscape(k) + ": " +
               jsonEscape(v);
        first = false;
    }
    return out + "\n}\n";
}

} // namespace

std::string platformName() {
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}

BundleResult exportDiagnosticsBundle(const std::string& zipPath,
                                     const DiagnosticsInput& input,
                                     std::int64_t tsMs) {
    BundleResult r;
    r.path = zipPath;

    std::string showInfo = "show: (none)\n";
    std::string showChecksum;
    if (!input.showPath.empty()) {
        std::string content;
        if (readFile(input.showPath, content)) {
            showChecksum = hex64(fnv1a64(content));
            showInfo = "show: " + input.showPath +
                       "\nsize: " + std::to_string(content.size()) +
                       "\nfnv1a64: " + showChecksum +
                       "\n(content not included; add via extraFiles if wanted)\n";
        } else {
            showInfo = "show: " + input.showPath + "\n(unreadable/missing)\n";
        }
    }

    const std::size_t tailStart =
        input.logLines.size() > input.maxLogLines
            ? input.logLines.size() - input.maxLogLines : 0;
    std::string log;
    for (std::size_t i = tailStart; i < input.logLines.size(); ++i)
        log += input.logLines[i] + "\n";
    if (log.empty()) log = "(no log lines)\n";

    std::map<std::string, std::string> manifest = {
        {"app", "LUMEN"},
        {"appVersion", input.appVersion},
        {"buildInfo", input.buildInfo},
        {"platform", platformName()},
        {"exportedAtMs", std::to_string(tsMs)},
        {"showPath", input.showPath},
        {"showFnv1a64", showChecksum},
        {"logLinesIncluded",
         std::to_string(input.logLines.size() - tailStart)},
        {"note", "config secrets redacted; show content not included"},
    };

    std::vector<std::pair<std::string, std::string>> files = {
        {"README.txt",
         "LUMEN diagnostics bundle\nAttach this file to your bug report.\n"
         "It contains no passwords/tokens (config is redacted) and does not\n"
         "contain your show file, only its size and checksum.\n"},
        {"manifest.json", jsonObject(manifest)},
        {"config.json", jsonObject(redactConfig(input.config))},
        {"log.txt", log},
        {"watchdog.txt", input.watchdogSummary.empty()
                             ? "(no watchdog summary)\n" : input.watchdogSummary},
        {"journal-summary.txt", input.journalSummary.empty()
                                    ? "(no journal summary)\n" : input.journalSummary},
        {"show-info.txt", showInfo},
    };
    for (const auto& [name, content] : input.extraFiles)
        files.emplace_back(name, content);

    std::string checksums;
    for (const auto& [name, data] : files)
        checksums += hex32(crc32(data)) + "  " + name + "\n";
    files.emplace_back("checksums.txt", checksums);

    const std::string zip = buildZip(files);
    if (auto rr = atomicWriteFile(zipPath, zip); !rr) {
        r.error = rr.error;
        return r;
    }
    r.ok = true;
    r.size = static_cast<std::int64_t>(zip.size());
    for (const auto& [name, data] : files) (void)data, r.entries.push_back(name);
    return r;
}

BundleResult verifyDiagnosticsBundle(const std::string& zipPath) {
    BundleResult r;
    r.path = zipPath;
    std::string zip;
    if (auto rr = readFile(zipPath, zip); !rr) { r.error = rr.error; return r; }
    r.size = static_cast<std::int64_t>(zip.size());
    std::size_t pos = 0;
    while (pos + 30 <= zip.size() && get32(zip, pos) == 0x04034b50) {
        const std::uint32_t crc = get32(zip, pos + 14);
        const std::uint32_t size = get32(zip, pos + 18);
        const std::uint16_t nameLen = get16(zip, pos + 26);
        const std::uint16_t extraLen = get16(zip, pos + 28);
        const std::size_t dataAt = pos + 30 + nameLen + extraLen;
        if (dataAt + size > zip.size()) {
            r.error = "truncated entry at offset " + std::to_string(pos);
            return r;
        }
        const std::string name = zip.substr(pos + 30, nameLen);
        const std::string data = zip.substr(dataAt, size);
        if (crc32(data) != crc) {
            r.error = "CRC mismatch in entry " + name;
            return r;
        }
        r.entries.push_back(name);
        pos = dataAt + size;
    }
    if (r.entries.empty()) {
        r.error = "no entries found (not a diagnostics bundle?)";
        return r;
    }
    r.ok = true;
    return r;
}

} // namespace lumen::reliability
