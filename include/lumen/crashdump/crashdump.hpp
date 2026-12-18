#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::crashdump {

// This models synthetic reports; it does not collect or parse operating-system dumps.
struct StackFrame {
    std::string module;
    std::uint64_t offset{};
    std::string symbol;
};

struct Thread {
    std::uint64_t id{};
    std::string name;
    std::vector<StackFrame> frames;
};

struct ExceptionInfo {
    std::string type;
    std::string code;
    std::string message;
};

struct Report {
    std::string id;
    std::string timestamp_utc;
    std::string process;
    ExceptionInfo exception;
    std::vector<Thread> threads;
    std::vector<std::string> last_logs;
};

struct Symbol {
    std::string module;
    std::uint64_t start_offset{};
    std::uint64_t end_offset{}; // Exclusive.
    std::string name;
};

using SymbolTable = std::vector<Symbol>;

enum class Cause {
    Unknown,
    NullDereference,
    OutOfBounds,
    UseAfterFree,
    StackOverflow,
    OutOfMemory,
    DivideByZero,
    AssertionFailure,
    AccessViolation
};

struct Classification {
    Cause cause{Cause::Unknown};
    double confidence{};
    std::vector<std::string> evidence;
};

struct PrivacyOptions {
    bool redact_paths{true};
    bool redact_emails{true};
    bool redact_ipv4{true};
    std::vector<std::string> sensitive_values;
};

// Resolves matching module-relative offsets using only the supplied local symbols.
Report symbolicate(Report report, const SymbolTable& symbols);
Classification classify(const Report& report);
std::string fingerprint(const Report& report);
Report redact(const Report& report, const PrivacyOptions& options = {});
std::string export_json(const Report& report, const PrivacyOptions& options = {});
std::string to_string(Cause cause);

} // namespace lumen::crashdump
