#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::logview {

enum class Level {
    Trace,
    Debug,
    Info,
    Warning,
    Error,
    Critical
};

using StringMap = std::map<std::string, std::string>;

struct Entry {
    std::uint64_t sequence = 0;
    std::int64_t timestamp_ms = 0;
    Level level = Level::Info;
    std::string module;
    std::string message;
    StringMap fields;
};

struct Filter {
    std::vector<Level> levels;
    std::optional<Level> at_least;
    std::optional<std::int64_t> since_ms;
    std::optional<std::int64_t> until_ms;
    std::string module_contains;
    std::string search;
};

class Store {
public:
    explicit Store(std::size_t capacity = 1000);

    void set_clock(std::int64_t timestamp_ms) noexcept;
    bool advance_clock(std::int64_t delta_ms) noexcept;
    [[nodiscard]] std::int64_t now_ms() const noexcept;

    std::uint64_t log(Level level, std::string module, std::string message,
                      StringMap fields = {});
    std::uint64_t log_at(std::int64_t timestamp_ms, Level level,
                         std::string module, std::string message,
                         StringMap fields = {});

    [[nodiscard]] std::vector<Entry> snapshot(const Filter& filter = {}) const;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept;
    [[nodiscard]] std::uint64_t dropped_count() const noexcept;

private:
    std::deque<Entry> entries_;
    std::size_t capacity_;
    std::uint64_t next_sequence_ = 1;
    std::uint64_t dropped_count_ = 0;
    std::int64_t clock_ms_ = 0;
};

struct Manifest {
    std::int64_t generated_at_ms = 0;
    StringMap versions;
    StringMap config_summary;
    std::string logs_checksum;
    std::string manifest_checksum;
};

struct SupportBundle {
    Manifest manifest;
    std::vector<Entry> logs;
};

[[nodiscard]] std::string level_name(Level level);
[[nodiscard]] std::string redact_text(std::string_view text);
[[nodiscard]] std::string redact_field_value(std::string_view key,
                                             std::string_view value);

[[nodiscard]] SupportBundle make_support_bundle(
    const Store& store, StringMap versions = {},
    StringMap config_summary = {}, const Filter& filter = {});

[[nodiscard]] std::string export_json(const SupportBundle& bundle);
[[nodiscard]] std::string export_text(const SupportBundle& bundle);

} // namespace lumen::logview
