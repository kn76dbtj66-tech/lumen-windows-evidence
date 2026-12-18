#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace lumen::midisurf {

enum class EventType {
    note_on,
    note_off,
    control_change,
    program_change,
    pitch_bend,
    aftertouch,
    channel_pressure,
    sysex,
    realtime_clock,
    realtime_start,
    realtime_stop
};

struct Event {
    EventType type{EventType::control_change};
    std::uint8_t channel{0};
    std::uint8_t number{0};
    std::int32_t value{0};
    std::vector<std::uint8_t> bytes;
    std::uint64_t timestamp{0};
};

enum class ParserErrorCode {
    invalid_status,
    invalid_data,
    sysex_overflow
};

struct ParserError {
    ParserErrorCode code{ParserErrorCode::invalid_data};
    std::uint8_t byte{0};
    std::uint64_t timestamp{0};
};

struct ParserStats {
    std::uint64_t bytes{0};
    std::uint64_t events{0};
    std::uint64_t errors{0};
    std::uint64_t realtime_bytes{0};
    std::uint64_t ignored_realtime_bytes{0};
    std::uint64_t sysex_messages{0};
    std::uint64_t sysex_overflows{0};
};

struct FeedResult {
    std::vector<Event> events;
    std::vector<ParserError> errors;
};

class Parser {
public:
    explicit Parser(std::size_t sysex_cap = 256, bool collect_sysex = true);

    FeedResult feed(std::span<const std::uint8_t> bytes, std::uint64_t now);
    void reset();
    const ParserStats& stats() const noexcept;

private:
    void process_status(std::uint8_t byte, std::uint64_t now, FeedResult& out);
    void process_data(std::uint8_t byte, std::uint64_t now, FeedResult& out);
    void start_sysex(std::uint64_t now, FeedResult& out);
    void append_sysex(std::uint8_t byte, std::uint64_t now, FeedResult& out);
    void finish_sysex(std::uint64_t now, FeedResult& out);
    void abort_sysex(std::uint8_t byte, std::uint64_t now, FeedResult& out);
    void emit_error(ParserErrorCode code, std::uint8_t byte, std::uint64_t now,
                    FeedResult& out);
    void emit_message(std::uint64_t now, FeedResult& out);

    std::size_t sysex_cap_;
    bool collect_sysex_;
    bool sysex_active_{false};
    bool sysex_overflow_{false};
    std::vector<std::uint8_t> sysex_;
    std::uint8_t running_status_{0};
    std::uint8_t pending_status_{0};
    std::array<std::uint8_t, 2> data_{};
    std::size_t data_count_{0};
    std::size_t data_needed_{0};
    ParserStats stats_;
};

using TargetId = std::variant<int, std::string>;

enum class ControlType { cc, note };
enum class MappingMode { absolute, relative };
enum class RelativeEncoding { signed_bit, twos_complement };
enum class NoteBehavior { momentary, toggle };
enum class ValueCurve { linear, exponential };
enum class FeedbackKind { motor_fader, led };

enum class MapError {
    none,
    duplicate_id,
    not_found,
    invalid_channel,
    invalid_number,
    invalid_range,
    invalid_exponent,
    invalid_target,
    invalid_mode,
    invalid_value,
    invalid_bank,
    invalid_event,
    learn_busy
};

struct Binding {
    int id{0};
    int channel{0};
    ControlType control{ControlType::cc};
    int number{0};
    TargetId target{std::string{}};
    MappingMode mode{MappingMode::absolute};
    RelativeEncoding relative_encoding{RelativeEncoding::signed_bit};
    NoteBehavior note_behavior{NoteBehavior::momentary};
    ValueCurve curve{ValueCurve::linear};
    double exponent{2.0};
    double minimum{0.0};
    double maximum{1.0};
    bool pickup{false};
};

struct Change {
    TargetId target;
    double old_value{0.0};
    double new_value{0.0};
    int binding_id{0};
};

struct ApplyError {
    MapError code{MapError::none};
    int binding_id{-1};
};

struct ApplyResult {
    std::vector<Change> changes;
    std::vector<ApplyError> errors;
    std::vector<int> learned_binding_ids;
};

struct Feedback {
    int binding_id{0};
    int channel{0};
    int number{0};
    FeedbackKind kind{FeedbackKind::motor_fader};
    int value{0};
    TargetId target;
};

struct SurfaceStats {
    std::uint64_t events_seen{0};
    std::uint64_t bindings_matched{0};
    std::uint64_t target_changes{0};
    std::uint64_t pickup_waits{0};
    std::uint64_t learned_bindings{0};
    std::uint64_t errors{0};
};

class Surface {
public:
    MapError add_binding(const Binding& binding);
    MapError remove_binding(int id);
    MapError set_target(const TargetId& target, double value);
    MapError begin_learn(const Binding& binding_template);
    void cancel_learn() noexcept;

    MapError set_bank_offset(int offset);
    MapError set_page(int page, int page_size);

    ApplyResult apply(std::span<const Event> events);

    std::optional<double> target_value(const TargetId& target) const;
    std::optional<Feedback> feedback_for(int binding_id) const;
    std::vector<Feedback> feedback() const;

    const std::map<int, Binding>& bindings() const noexcept;
    const std::map<TargetId, double>& values() const noexcept;
    const SurfaceStats& stats() const noexcept;
    int bank_offset() const noexcept;

private:
    struct BindingState {
        bool toggle_on{false};
        bool picked_up{false};
        std::optional<double> previous_input;
    };

    MapError validate_binding(const Binding& binding, bool learning) const;
    void process_event(const Event& event, ApplyResult& out,
                       std::map<TargetId, Change>& changes);
    void write_value(const Binding& binding, double value,
                     std::map<TargetId, Change>& changes);
    void record_error(ApplyResult& out, MapError code, int binding_id = -1);
    double absolute_value(const Binding& binding, int raw) const;
    double feedback_input(const Binding& binding, double value) const;

    std::map<int, Binding> bindings_;
    std::map<int, BindingState> states_;
    std::map<TargetId, double> values_;
    std::optional<Binding> learn_template_;
    SurfaceStats stats_;
    int bank_offset_{0};
};

}  // namespace lumen::midisurf
