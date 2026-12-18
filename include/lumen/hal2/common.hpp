#pragma once
// LUMEN hal2 -- depth layer over lumen::hal (foundation checkpoint).
//
// Scope:
//   * adapter profiles        (profiles.hpp)
//   * universe routing matrix (routing.hpp)
//   * diagnostics timeline    (timeline.hpp)
//
// SAFETY (AGENTS.md S39 / SAFETY.md): mock/planning only. Nothing in hal2
// opens a device, a socket or a serial port, and nothing here can enable
// output. Profiles describe intended settings, the routing matrix produces
// an advisory failover plan, and the timeline only records what the HAL
// already reported. Execution stays with hal::AdapterRegistry, where output
// is default OFF and enabling is an explicit per-adapter user action.
#include <string>
#include <vector>

namespace lumen::hal2 {

enum class Severity { Info, Warning, Error };
[[nodiscard]] const char* severityName(Severity s);

// One validation/planning finding. `code` is the stable machine-readable
// identifier (UI localizes by code); `message` is human-readable English.
struct Issue {
    Severity severity = Severity::Error;
    std::string code;
    std::string message;
    std::string context;  // adapter id, profile id, "U3", ... (may be empty)
    bool operator==(const Issue&) const = default;
};

[[nodiscard]] bool hasErrors(const std::vector<Issue>& issues);
[[nodiscard]] std::vector<Issue> onlySeverity(const std::vector<Issue>& issues, Severity s);

// Small text helpers shared by the hal2 modules (serialization, search).
[[nodiscard]] std::string trim(const std::string& s);
[[nodiscard]] std::string toLower(std::string s);
[[nodiscard]] bool containsNoCase(const std::string& haystack, const std::string& needle);
[[nodiscard]] std::vector<std::string> split(const std::string& s, char delim);
[[nodiscard]] std::string join(const std::vector<std::string>& parts, const std::string& sep);
// Profile/adapter ids: lowercase letters, digits, '-' and '_', 1..64 chars.
[[nodiscard]] bool isValidId(const std::string& id);

}  // namespace lumen::hal2
