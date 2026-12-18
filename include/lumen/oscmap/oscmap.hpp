#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace lumen::oscmap {

enum class ActionKind { fader, go, blackout, preset };
enum class Curve { linear, smoothstep, exponential };

using OscAtom = std::variant<std::int32_t, float, std::string, bool>;

struct OscMessage {
    std::string address;
    std::vector<OscAtom> arguments;
};

struct Action {
    ActionKind kind{ActionKind::fader};
    std::string target;
    std::uint32_t index{0};
};

struct ValueScale {
    double input_min{0.0};
    double input_max{1.0};
    double output_min{0.0};
    double output_max{1.0};
    Curve curve{Curve::linear};
    double exponent{2.0};
    bool clamp{true};
};

struct Mapping {
    std::string id;
    std::string address_pattern;
    Action action;
    std::optional<std::size_t> argument_index{0};
    ValueScale scale;
    bool enabled{true};
};

struct Status {
    bool ok{false};
    std::string error;

    explicit operator bool() const noexcept { return ok; }
};

struct ActionIntent {
    std::string mapping_id;
    Action action;
    double value{1.0};
};

struct DispatchResult {
    bool valid_message{true};
    std::string error;
    std::vector<ActionIntent> actions;
    std::vector<std::string> conflicts;
    std::vector<std::string> rejected;
};

struct Conflict {
    std::string first_id;
    std::string second_id;
};

bool address_matches(std::string_view pattern, std::string_view address);
std::optional<double> scale_value(const ValueScale& scale, double value) noexcept;

class MappingTable {
public:
    Status add(Mapping mapping);
    Status remove(std::string_view id);

    const std::vector<Mapping>& mappings() const noexcept { return mappings_; }
    DispatchResult process(const OscMessage& message) const;

    // Reports enabled mappings with identical patterns. Runtime dispatch also
    // detects any wildcard overlap for the address being processed.
    std::vector<Conflict> find_conflicts() const;

    Status begin_learn(Mapping mapping_template);
    Status learn_next(const OscMessage& message);
    void cancel_learn() noexcept;
    bool learning() const noexcept { return learning_.has_value(); }

    std::string encode() const;
    static Status decode(std::string_view data, MappingTable& output);

private:
    std::vector<Mapping> mappings_;
    std::optional<Mapping> learning_;
};

} // namespace lumen::oscmap
