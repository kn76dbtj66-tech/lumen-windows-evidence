#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::macrorec {

struct CommandIntent {
    std::uint64_t timestamp_ms{};
    std::string command;
    std::string payload;
};

class SafetyFilter {
public:
    static bool accepts(const CommandIntent& intent);
    static bool validate(const CommandIntent& intent,
                         std::string* error = nullptr);
};

struct PlaybackEvent {
    std::size_t loop_index{};
    std::size_t step_index{};
    std::uint64_t at_ms{};
    CommandIntent intent;
};

class Macro {
public:
    bool record(std::uint64_t timestamp_ms,
                std::string command,
                std::string payload = {},
                std::string* error = nullptr);

    bool insert(std::size_t index,
                CommandIntent intent,
                std::string* error = nullptr);
    bool erase(std::size_t index, std::string* error = nullptr);
    bool reorder(std::size_t from,
                 std::size_t to,
                 std::string* error = nullptr);
    bool retime(std::size_t index,
                std::uint64_t timestamp_ms,
                std::string* error = nullptr);

    const std::vector<CommandIntent>& steps() const noexcept;
    std::size_t size() const noexcept;
    bool empty() const noexcept;

    // Each loop starts one millisecond after the last scheduled event.
    // Backward timestamp changes introduced by edits produce zero delay.
    std::vector<PlaybackEvent> playback_plan(std::size_t loop_count) const;

    std::string encode() const;
    static bool decode(std::string_view encoded,
                       Macro& output,
                       std::string* error = nullptr);

private:
    std::vector<CommandIntent> steps_;
};

}  // namespace lumen::macrorec
