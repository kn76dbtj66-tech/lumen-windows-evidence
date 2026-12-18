#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::macrobust {

inline constexpr std::uint16_t kFormatVersion = 1;
inline constexpr std::size_t kMaxMacros = 256;
inline constexpr std::size_t kMaxTriggers = 1024;
inline constexpr std::size_t kMaxSchedules = 1024;
inline constexpr std::size_t kMaxStepsPerMacro = 128;
inline constexpr std::size_t kMaxProfileBytes = 1U << 20;

enum class TriggerKind : std::uint8_t {
    manual,
    event,
    interval
};

enum class RecordKind : std::uint8_t {
    profile,
    macro,
    trigger,
    schedule
};

enum class ErrorCode : std::uint8_t {
    invalid_profile,
    unsupported_version,
    truncated_input,
    malformed_record,
    invalid_escape,
    invalid_field,
    invalid_identifier,
    duplicate_id,
    missing_reference,
    invalid_macro,
    invalid_trigger,
    invalid_schedule,
    schedule_overlap,
    limit_exceeded
};

enum class RecoveryAction : std::uint8_t {
    reject_profile,
    skip_record,
    disable_record
};

struct Macro {
    std::string id;
    std::string name;
    bool enabled = true;
    std::vector<std::string> steps;
};

struct Trigger {
    std::string id;
    std::string macro_id;
    TriggerKind kind = TriggerKind::manual;
    std::string event;
    std::uint32_t interval_ms = 0;
    bool enabled = true;
};

struct Schedule {
    std::string id;
    std::string trigger_id;
    std::uint8_t days_mask = 0; // Bit 0 is Monday; bit 6 is Sunday.
    std::uint16_t start_minute = 0;
    std::uint16_t end_minute = 0;
    bool enabled = true;
};

struct Profile {
    std::uint16_t version = kFormatVersion;
    std::vector<Macro> macros;
    std::vector<Trigger> triggers;
    std::vector<Schedule> schedules;
};

struct Issue {
    ErrorCode code = ErrorCode::invalid_profile;
    RecordKind record_kind = RecordKind::profile;
    std::size_t record_index = 0;
    std::string field;
    std::string message;
};

struct EncodeResult {
    std::string text;
    std::vector<Issue> issues;
    bool ok = false;
};

struct DecodeResult {
    Profile profile;
    std::vector<Issue> issues;
    bool ok = false;
};

std::vector<Issue> validate(const Profile& profile);
RecoveryAction recovery_policy(ErrorCode code);
EncodeResult encode(const Profile& profile);
DecodeResult decode(std::string_view text);

} // namespace lumen::macrobust
