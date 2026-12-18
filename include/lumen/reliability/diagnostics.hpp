#pragma once
// Diagnostics bundle export: one .zip an operator can attach to a bug report.
//
// Contents: manifest.json (versions, platform, timestamps, checksums),
// config.json (REDACTED — secret-looking keys never leave the machine),
// log.txt (tail), watchdog.txt, journal-summary.txt, show-info.txt
// (path/size/checksum only, never the show itself unless explicitly added
// via extraFiles), checksums.txt (crc32 of every other entry), README.txt.
// ZIP is written with stored (uncompressed) entries by own code — readable
// by any unzip, no dependency. verifyBundle re-reads and checks every CRC.
#include "lumen/reliability/common.hpp"

namespace lumen::reliability {

struct DiagnosticsInput {
    std::string appVersion = "unknown";
    std::string buildInfo;
    std::string showPath; // stat'ed + checksummed, content NOT included
    std::map<std::string, std::string> config;      // redacted on export
    std::vector<std::string> logLines;              // tail kept (maxLogLines)
    std::size_t maxLogLines = 500;
    std::string watchdogSummary;
    std::string journalSummary;
    std::map<std::string, std::string> extraFiles;  // name -> content, verbatim
};

struct BundleResult {
    bool ok = false;
    std::string error;
    std::string path;
    std::vector<std::string> entries;
    std::int64_t size = 0;
};

BundleResult exportDiagnosticsBundle(const std::string& zipPath,
                                     const DiagnosticsInput& input,
                                     std::int64_t tsMs);
// Re-reads a bundle: entry list + CRC verification of every stored entry.
BundleResult verifyDiagnosticsBundle(const std::string& zipPath);
std::string platformName(); // "linux" / "windows" / "macos" / "unknown"

} // namespace lumen::reliability
