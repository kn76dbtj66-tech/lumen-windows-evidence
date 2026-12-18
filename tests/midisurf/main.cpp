#include "lumen/midisurf/midisurf.hpp"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <vector>

using namespace lumen::midisurf;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                        \
    do {                                                                         \
        ++checks;                                                                \
        if (!(expression)) {                                                     \
            ++failures;                                                          \
            std::cerr << "FAIL line " << __LINE__ << ": " << #expression << '\n'; \
        }                                                                        \
    } while (false)

FeedResult send(Parser& parser, std::initializer_list<std::uint8_t> bytes,
                std::uint64_t now = 1) {
    const std::vector<std::uint8_t> input(bytes);
    return parser.feed(input, now);
}

Event make_event(EventType type, int channel, int number, int value) {
    Event event;
    event.type = type;
    event.channel = static_cast<std::uint8_t>(channel);
    event.number = static_cast<std::uint8_t>(number);
    event.value = value;
    return event;
}

ApplyResult apply_one(Surface& surface, const Event& event) {
    const std::vector<Event> input{event};
    return surface.apply(input);
}

void test_running_status() {
    Parser parser;
    const auto result = send(parser, {0x90, 60, 100, 61, 0});
    CHECK(result.events.size() == 2);
    CHECK(result.events[0].type == EventType::note_on);
    CHECK(result.events[0].number == 60);
    CHECK(result.events[1].type == EventType::note_off);
    CHECK(result.events[1].number == 61);
}

void test_realtime_interleave() {
    Parser parser;
    const auto result = send(parser, {0x90, 60, 0xF8, 100, 0xFA, 61, 0xFC, 0});
    CHECK(result.events.size() == 5);
    // Coordinator review fix: true byte order is clock, note_on, start.
    CHECK(result.events[0].type == EventType::realtime_clock);
    CHECK(result.events[1].type == EventType::note_on);
    CHECK(result.events[2].type == EventType::realtime_start);
    CHECK(result.events[3].type == EventType::realtime_stop);
    CHECK(result.events[4].type == EventType::note_off);
    CHECK(parser.stats().realtime_bytes == 3);
}

void test_sysex_cap_and_resync() {
    Parser parser(4);
    const auto overflow = send(parser, {0xF0, 1, 2, 3, 4, 0xF7});
    CHECK(overflow.events.empty());
    CHECK(parser.stats().sysex_overflows == 1);
    CHECK(!overflow.errors.empty());
    const auto recovered = send(parser, {0xF0, 1, 0x90, 60, 1});
    CHECK(recovered.events.size() == 1);
    CHECK(recovered.events[0].type == EventType::note_on);
    CHECK(recovered.events[0].number == 60);
    CHECK(recovered.errors.size() == 1);
}

void test_pitch_bend() {
    Parser parser;
    const auto result = send(parser, {0xE2, 0, 100});
    CHECK(result.events.size() == 1);
    CHECK(result.events[0].type == EventType::pitch_bend);
    CHECK(result.events[0].channel == 2);
    CHECK(result.events[0].value == 12800);
}

void test_relative_modes() {
    Surface surface;
    Binding signed_binding;
    signed_binding.id = 1;
    signed_binding.target = 1;
    signed_binding.mode = MappingMode::relative;
    signed_binding.minimum = 0.0;
    signed_binding.maximum = 127.0;
    CHECK(surface.add_binding(signed_binding) == MapError::none);
    CHECK(surface.set_target(1, 64.0) == MapError::none);
    apply_one(surface, make_event(EventType::control_change, 0, 0, 1));
    CHECK(std::abs(*surface.target_value(1) - 65.0) < 1e-9);
    apply_one(surface, make_event(EventType::control_change, 0, 0, 0x41));
    CHECK(std::abs(*surface.target_value(1) - 64.0) < 1e-9);

    Binding twos_binding = signed_binding;
    twos_binding.id = 2;
    twos_binding.target = 2;
    twos_binding.relative_encoding = RelativeEncoding::twos_complement;
    CHECK(surface.add_binding(twos_binding) == MapError::none);
    CHECK(surface.set_target(2, 64.0) == MapError::none);
    apply_one(surface, make_event(EventType::control_change, 0, 0, 0x7F));
    CHECK(std::abs(*surface.target_value(2) - 63.0) < 1e-9);
    apply_one(surface, make_event(EventType::control_change, 0, 0, 1));
    CHECK(std::abs(*surface.target_value(2) - 64.0) < 1e-9);
}

void test_pickup() {
    Surface surface;
    Binding binding;
    binding.id = 3;
    binding.target = std::string("fader");
    binding.minimum = 0.0;
    binding.maximum = 127.0;
    binding.pickup = true;
    CHECK(surface.add_binding(binding) == MapError::none);
    CHECK(surface.set_target(binding.target, 64.0) == MapError::none);
    apply_one(surface, make_event(EventType::control_change, 0, 0, 10));
    CHECK(std::abs(*surface.target_value(binding.target) - 64.0) < 1e-9);
    apply_one(surface, make_event(EventType::control_change, 0, 0, 100));
    CHECK(std::abs(*surface.target_value(binding.target) - 100.0) < 1e-9);
    CHECK(surface.stats().pickup_waits == 1);
}

void test_learn() {
    Surface surface;
    Binding learned;
    learned.id = 7;
    learned.target = 77;
    learned.minimum = 0.0;
    learned.maximum = 127.0;
    CHECK(surface.begin_learn(learned) == MapError::none);
    const auto result =
        apply_one(surface, make_event(EventType::control_change, 2, 7, 50));
    CHECK(result.learned_binding_ids.size() == 1);
    CHECK(result.learned_binding_ids[0] == 7);
    CHECK(surface.bindings().at(7).channel == 2);
    CHECK(surface.bindings().at(7).number == 7);
    CHECK(std::abs(*surface.target_value(77) - 50.0) < 1e-9);
}

void test_bank() {
    Surface surface;
    Binding binding;
    binding.id = 4;
    binding.target = 4;
    binding.minimum = 0.0;
    binding.maximum = 127.0;
    CHECK(surface.add_binding(binding) == MapError::none);
    CHECK(surface.set_page(1, 16) == MapError::none);
    CHECK(surface.bank_offset() == 16);
    apply_one(surface, make_event(EventType::control_change, 0, 16, 12));
    CHECK(std::abs(*surface.target_value(4) - 12.0) < 1e-9);
    CHECK(surface.set_bank_offset(-1) == MapError::invalid_bank);
}

void test_toggle_and_feedback() {
    Surface surface;
    Binding binding;
    binding.id = 5;
    binding.control = ControlType::note;
    binding.target = std::string("lamp");
    binding.note_behavior = NoteBehavior::toggle;
    binding.minimum = 0.0;
    binding.maximum = 1.0;
    CHECK(surface.add_binding(binding) == MapError::none);

    apply_one(surface, make_event(EventType::note_on, 0, 0, 100));
    CHECK(std::abs(*surface.target_value(binding.target) - 1.0) < 1e-9);
    auto feedback = surface.feedback_for(5);
    CHECK(feedback.has_value());
    if (feedback) {
        CHECK(feedback->kind == FeedbackKind::led);
        CHECK(feedback->value == 127);
    }

    apply_one(surface, make_event(EventType::note_on, 0, 0, 80));
    CHECK(std::abs(*surface.target_value(binding.target) - 0.0) < 1e-9);
    apply_one(surface, make_event(EventType::note_off, 0, 0, 80));
    feedback = surface.feedback_for(5);
    CHECK(feedback.has_value());
    if (feedback) {
        CHECK(feedback->value == 0);
    }
}

void test_errors() {
    Surface surface;
    Binding invalid;
    invalid.id = 10;
    invalid.target = 10;
    invalid.minimum = 2.0;
    invalid.maximum = 1.0;
    CHECK(surface.add_binding(invalid) == MapError::invalid_range);

    Binding valid;
    valid.id = 11;
    valid.target = 11;
    CHECK(surface.add_binding(valid) == MapError::none);
    CHECK(surface.add_binding(valid) == MapError::duplicate_id);

    Event malformed = make_event(EventType::control_change, 99, 1, 1);
    const auto result = apply_one(surface, malformed);
    CHECK(result.errors.size() == 1);
    CHECK(result.errors[0].code == MapError::invalid_event);
    CHECK(surface.stats().errors == 1);
}

}  // namespace

int main() {
    test_running_status();
    test_realtime_interleave();
    test_sysex_cap_and_resync();
    test_pitch_bend();
    test_relative_modes();
    test_pickup();
    test_learn();
    test_bank();
    test_toggle_and_feedback();
    test_errors();

    if (failures == 0) {
        std::cout << "PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}
