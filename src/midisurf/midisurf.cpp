#include "lumen/midisurf/midisurf.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace lumen::midisurf {

Parser::Parser(std::size_t sysex_cap, bool collect_sysex)
    : sysex_cap_(sysex_cap), collect_sysex_(collect_sysex) {}

FeedResult Parser::feed(std::span<const std::uint8_t> bytes, std::uint64_t now) {
    FeedResult out;
    stats_.bytes += bytes.size();

    for (const std::uint8_t byte : bytes) {
        if (byte >= 0xF8U) {
            ++stats_.realtime_bytes;
            Event event;
            event.timestamp = now;
            bool emit = true;
            switch (byte) {
                case 0xF8U: event.type = EventType::realtime_clock; break;
                case 0xFAU: event.type = EventType::realtime_start; break;
                case 0xFCU: event.type = EventType::realtime_stop; break;
                default:
                    ++stats_.ignored_realtime_bytes;
                    emit = false;
                    break;
            }
            if (emit) {
                out.events.push_back(std::move(event));
                ++stats_.events;
            }
            continue;
        }

        if (sysex_active_) {
            if (byte == 0xF7U) {
                finish_sysex(now, out);
            } else if (byte >= 0x80U) {
                abort_sysex(byte, now, out);
                process_status(byte, now, out);
            } else {
                append_sysex(byte, now, out);
            }
            continue;
        }

        if (byte >= 0x80U) {
            process_status(byte, now, out);
        } else {
            process_data(byte, now, out);
        }
    }
    return out;
}

void Parser::reset() {
    sysex_active_ = false;
    sysex_overflow_ = false;
    sysex_.clear();
    running_status_ = 0;
    pending_status_ = 0;
    data_.fill(0);
    data_count_ = 0;
    data_needed_ = 0;
    stats_ = {};
}

const ParserStats& Parser::stats() const noexcept {
    return stats_;
}

void Parser::process_status(std::uint8_t byte, std::uint64_t now, FeedResult& out) {
    if (byte == 0xF0U) {
        start_sysex(now, out);
        return;
    }

    data_count_ = 0;
    data_needed_ = 0;
    pending_status_ = 0;

    if (byte >= 0x80U && byte <= 0xEFU) {
        running_status_ = byte;
        pending_status_ = byte;
        const std::uint8_t command = static_cast<std::uint8_t>(byte & 0xF0U);
        data_needed_ = (command == 0xC0U || command == 0xD0U) ? 1U : 2U;
        return;
    }

    running_status_ = 0;
    emit_error(ParserErrorCode::invalid_status, byte, now, out);
}

void Parser::process_data(std::uint8_t byte, std::uint64_t now, FeedResult& out) {
    if (pending_status_ == 0) {
        if (running_status_ == 0) {
            emit_error(ParserErrorCode::invalid_data, byte, now, out);
            return;
        }
        pending_status_ = running_status_;
        const std::uint8_t command = static_cast<std::uint8_t>(running_status_ & 0xF0U);
        data_needed_ = (command == 0xC0U || command == 0xD0U) ? 1U : 2U;
        data_count_ = 0;
    }

    if (data_count_ >= data_.size()) {
        data_count_ = 0;
        pending_status_ = running_status_;
        emit_error(ParserErrorCode::invalid_data, byte, now, out);
        return;
    }

    data_[data_count_++] = byte;
    if (data_count_ == data_needed_) {
        emit_message(now, out);
        data_count_ = 0;
        pending_status_ = 0;
        data_needed_ = 0;
    }
}

void Parser::start_sysex(std::uint64_t now, FeedResult& out) {
    running_status_ = 0;
    pending_status_ = 0;
    data_count_ = 0;
    data_needed_ = 0;
    sysex_active_ = true;
    sysex_overflow_ = false;
    sysex_.clear();
    if (collect_sysex_) {
        append_sysex(0xF0U, now, out);
    }
}

void Parser::append_sysex(std::uint8_t byte, std::uint64_t now, FeedResult& out) {
    if (!collect_sysex_ || sysex_overflow_) {
        return;
    }
    if (sysex_.size() >= sysex_cap_) {
        sysex_overflow_ = true;
        sysex_.clear();
        ++stats_.sysex_overflows;
        emit_error(ParserErrorCode::sysex_overflow, byte, now, out);
        return;
    }
    sysex_.push_back(byte);
}

void Parser::finish_sysex(std::uint64_t now, FeedResult& out) {
    if (collect_sysex_ && !sysex_overflow_) {
        if (sysex_.size() >= sysex_cap_) {
            sysex_overflow_ = true;
            sysex_.clear();
            ++stats_.sysex_overflows;
            emit_error(ParserErrorCode::sysex_overflow, 0xF7U, now, out);
        } else {
            sysex_.push_back(0xF7U);
            Event event;
            event.type = EventType::sysex;
            event.value = static_cast<std::int32_t>(sysex_.size());
            event.bytes = std::move(sysex_);
            event.timestamp = now;
            out.events.push_back(std::move(event));
            ++stats_.events;
        }
    }
    ++stats_.sysex_messages;
    sysex_active_ = false;
    sysex_overflow_ = false;
    sysex_.clear();
}

void Parser::abort_sysex(std::uint8_t byte, std::uint64_t now, FeedResult& out) {
    sysex_active_ = false;
    sysex_overflow_ = false;
    sysex_.clear();
    running_status_ = 0;
    pending_status_ = 0;
    data_count_ = 0;
    data_needed_ = 0;
    emit_error(ParserErrorCode::invalid_status, byte, now, out);
}

void Parser::emit_error(ParserErrorCode code, std::uint8_t byte, std::uint64_t now,
                        FeedResult& out) {
    out.errors.push_back(ParserError{code, byte, now});
    ++stats_.errors;
}

void Parser::emit_message(std::uint64_t now, FeedResult& out) {
    const std::uint8_t command = static_cast<std::uint8_t>(pending_status_ & 0xF0U);
    const std::uint8_t channel = static_cast<std::uint8_t>(pending_status_ & 0x0FU);
    Event event;
    event.channel = channel;
    event.timestamp = now;

    switch (command) {
        case 0x80U:
            event.type = EventType::note_off;
            event.number = data_[0];
            event.value = data_[1];
            break;
        case 0x90U:
            event.number = data_[0];
            event.value = data_[1];
            event.type = data_[1] == 0 ? EventType::note_off : EventType::note_on;
            break;
        case 0xA0U:
            event.type = EventType::aftertouch;
            event.number = data_[0];
            event.value = data_[1];
            break;
        case 0xB0U:
            event.type = EventType::control_change;
            event.number = data_[0];
            event.value = data_[1];
            break;
        case 0xC0U:
            event.type = EventType::program_change;
            event.value = data_[0];
            break;
        case 0xD0U:
            event.type = EventType::channel_pressure;
            event.value = data_[0];
            break;
        case 0xE0U:
            event.type = EventType::pitch_bend;
            event.value = static_cast<std::int32_t>(data_[0]) |
                          (static_cast<std::int32_t>(data_[1]) << 7);
            break;
        default:
            return;
    }

    out.events.push_back(std::move(event));
    ++stats_.events;
}

MapError Surface::validate_binding(const Binding& binding, bool learning) const {
    if (!learning && (binding.channel < 0 || binding.channel > 15)) {
        return MapError::invalid_channel;
    }
    if (!learning && (binding.number < 0 || binding.number > 127)) {
        return MapError::invalid_number;
    }
    if (binding.control != ControlType::cc && binding.control != ControlType::note) {
        return MapError::invalid_mode;
    }
    if (binding.mode != MappingMode::absolute && binding.mode != MappingMode::relative) {
        return MapError::invalid_mode;
    }
    if (binding.mode == MappingMode::relative &&
        (binding.control != ControlType::cc || binding.pickup)) {
        return MapError::invalid_mode;
    }
    if (!std::isfinite(binding.minimum) || !std::isfinite(binding.maximum) ||
        binding.minimum >= binding.maximum) {
        return MapError::invalid_range;
    }
    if (!std::isfinite(binding.exponent) || binding.exponent <= 0.0) {
        return MapError::invalid_exponent;
    }
    if (binding.curve != ValueCurve::linear &&
        binding.curve != ValueCurve::exponential) {
        return MapError::invalid_mode;
    }
    if (binding.control == ControlType::note &&
        binding.note_behavior != NoteBehavior::momentary &&
        binding.note_behavior != NoteBehavior::toggle) {
        return MapError::invalid_mode;
    }
    if (const auto* name = std::get_if<std::string>(&binding.target)) {
        if (name->empty()) {
            return MapError::invalid_target;
        }
    }
    return MapError::none;
}

MapError Surface::add_binding(const Binding& binding) {
    if (bindings_.contains(binding.id)) {
        return MapError::duplicate_id;
    }
    const MapError validation = validate_binding(binding, false);
    if (validation != MapError::none) {
        return validation;
    }
    bindings_.emplace(binding.id, binding);
    states_.emplace(binding.id, BindingState{});
    values_.try_emplace(binding.target, binding.minimum);
    return MapError::none;
}

MapError Surface::remove_binding(int id) {
    if (!bindings_.contains(id)) {
        return MapError::not_found;
    }
    bindings_.erase(id);
    states_.erase(id);
    if (learn_template_ && learn_template_->id == id) {
        learn_template_.reset();
    }
    return MapError::none;
}

MapError Surface::set_target(const TargetId& target, double value) {
    if (!std::isfinite(value)) {
        return MapError::invalid_value;
    }
    if (const auto* name = std::get_if<std::string>(&target); name && name->empty()) {
        return MapError::invalid_target;
    }
    values_[target] = value;
    return MapError::none;
}

MapError Surface::begin_learn(const Binding& binding_template) {
    if (learn_template_) {
        return MapError::learn_busy;
    }
    if (bindings_.contains(binding_template.id)) {
        return MapError::duplicate_id;
    }
    const MapError validation = validate_binding(binding_template, true);
    if (validation != MapError::none) {
        return validation;
    }
    learn_template_ = binding_template;
    return MapError::none;
}

void Surface::cancel_learn() noexcept {
    learn_template_.reset();
}

MapError Surface::set_bank_offset(int offset) {
    if (offset < 0 || offset > 127) {
        return MapError::invalid_bank;
    }
    bank_offset_ = offset;
    return MapError::none;
}

MapError Surface::set_page(int page, int page_size) {
    if (page < 0 || page_size <= 0) {
        return MapError::invalid_bank;
    }
    const long long offset = static_cast<long long>(page) * page_size;
    if (offset > 127) {
        return MapError::invalid_bank;
    }
    bank_offset_ = static_cast<int>(offset);
    return MapError::none;
}

ApplyResult Surface::apply(std::span<const Event> events) {
    ApplyResult out;
    std::map<TargetId, Change> changes;
    for (const Event& event : events) {
        ++stats_.events_seen;
        process_event(event, out, changes);
    }
    for (const auto& [target, change] : changes) {
        (void)target;
        if (std::abs(change.new_value - change.old_value) > 1e-9) {
            out.changes.push_back(change);
        }
    }
    stats_.target_changes += out.changes.size();
    return out;
}

std::optional<double> Surface::target_value(const TargetId& target) const {
    const auto found = values_.find(target);
    if (found == values_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<Feedback> Surface::feedback_for(int binding_id) const {
    const auto found = bindings_.find(binding_id);
    if (found == bindings_.end()) {
        return std::nullopt;
    }
    const Binding& binding = found->second;
    const int number = binding.number + bank_offset_;
    if (number < 0 || number > 127) {
        return std::nullopt;
    }

    const auto value_it = values_.find(binding.target);
    const double target = value_it == values_.end() ? binding.minimum : value_it->second;
    Feedback feedback;
    feedback.binding_id = binding.id;
    feedback.channel = binding.channel;
    feedback.number = number;
    feedback.target = binding.target;
    if (binding.control == ControlType::note) {
        feedback.kind = FeedbackKind::led;
        const auto state_it = states_.find(binding.id);
        const bool on = binding.note_behavior == NoteBehavior::toggle
                            ? (state_it != states_.end() && state_it->second.toggle_on)
                            : target > (binding.minimum + binding.maximum) / 2.0;
        feedback.value = on ? 127 : 0;
    } else {
        feedback.kind = FeedbackKind::motor_fader;
        feedback.value = static_cast<int>(std::lround(feedback_input(binding, target) * 127.0));
    }
    return feedback;
}

std::vector<Feedback> Surface::feedback() const {
    std::vector<Feedback> out;
    out.reserve(bindings_.size());
    for (const auto& [id, binding] : bindings_) {
        (void)binding;
        const auto item = feedback_for(id);
        if (item) {
            out.push_back(*item);
        }
    }
    return out;
}

const std::map<int, Binding>& Surface::bindings() const noexcept {
    return bindings_;
}

const std::map<TargetId, double>& Surface::values() const noexcept {
    return values_;
}

const SurfaceStats& Surface::stats() const noexcept {
    return stats_;
}

int Surface::bank_offset() const noexcept {
    return bank_offset_;
}

void Surface::process_event(const Event& event, ApplyResult& out,
                            std::map<TargetId, Change>& changes) {
    const bool is_cc = event.type == EventType::control_change;
    const bool is_note = event.type == EventType::note_on || event.type == EventType::note_off;
    if (!is_cc && !is_note) {
        return;
    }
    if (event.channel > 15 || event.number > 127 || event.value < 0 || event.value > 127) {
        record_error(out, MapError::invalid_event);
        return;
    }

    EventType effective_type = event.type;
    if (event.type == EventType::note_on && event.value == 0) {
        effective_type = EventType::note_off;
    }

    if (learn_template_) {
        const bool type_matches =
            (learn_template_->control == ControlType::cc && is_cc) ||
            (learn_template_->control == ControlType::note && is_note);
        if (type_matches) {
            Binding learned = *learn_template_;
            learned.channel = event.channel;
            learned.number = event.number;
            learn_template_.reset();
            const MapError error = add_binding(learned);
            if (error == MapError::none) {
                out.learned_binding_ids.push_back(learned.id);
                ++stats_.learned_bindings;
            } else {
                record_error(out, error, learned.id);
            }
        }
    }

    for (const auto& [id, binding] : bindings_) {
        const bool control_matches =
            (binding.control == ControlType::cc && is_cc) ||
            (binding.control == ControlType::note && is_note);
        if (!control_matches || binding.channel != event.channel ||
            binding.number + bank_offset_ != event.number) {
            continue;
        }

        ++stats_.bindings_matched;
        BindingState& state = states_[id];
        if (binding.control == ControlType::cc) {
            if (binding.mode == MappingMode::relative) {
                int delta = 0;
                const int raw = event.value;
                if (binding.relative_encoding == RelativeEncoding::signed_bit) {
                    delta = (raw & 0x40) != 0 ? -(raw & 0x3F) : (raw & 0x3F);
                } else {
                    delta = raw >= 64 ? raw - 128 : raw;
                }
                const double current = values_[binding.target];
                const double range = binding.maximum - binding.minimum;
                const double next = std::clamp(
                    current + (static_cast<double>(delta) / 127.0) * range,
                    binding.minimum, binding.maximum);
                write_value(binding, next, changes);
                continue;
            }

            const double desired = absolute_value(binding, event.value);
            if (binding.pickup && !state.picked_up) {
                const double current = values_[binding.target];
                const double tolerance = (binding.maximum - binding.minimum) / 127.0;
                bool crossed = std::abs(desired - current) <= tolerance;
                if (state.previous_input) {
                    const double previous = *state.previous_input;
                    crossed = crossed ||
                              ((previous <= current && desired >= current) ||
                               (previous >= current && desired <= current));
                }
                state.previous_input = desired;
                if (!crossed) {
                    ++stats_.pickup_waits;
                    continue;
                }
                state.picked_up = true;
            }
            write_value(binding, desired, changes);
            continue;
        }

        if (binding.note_behavior == NoteBehavior::toggle) {
            if (effective_type == EventType::note_on) {
                state.toggle_on = !state.toggle_on;
            }
            write_value(binding, state.toggle_on ? binding.maximum : binding.minimum, changes);
        } else {
            const bool down = effective_type == EventType::note_on;
            state.toggle_on = down;
            write_value(binding, down ? binding.maximum : binding.minimum, changes);
        }
    }
}

void Surface::write_value(const Binding& binding, double value,
                          std::map<TargetId, Change>& changes) {
    const double old_value = values_[binding.target];
    values_[binding.target] = value;
    auto [it, inserted] = changes.try_emplace(
        binding.target, Change{binding.target, old_value, value, binding.id});
    if (!inserted) {
        it->second.new_value = value;
        it->second.binding_id = binding.id;
    }
}

void Surface::record_error(ApplyResult& out, MapError code, int binding_id) {
    out.errors.push_back(ApplyError{code, binding_id});
    ++stats_.errors;
}

double Surface::absolute_value(const Binding& binding, int raw) const {
    const double normalized = std::clamp(static_cast<double>(raw) / 127.0, 0.0, 1.0);
    const double curved = binding.curve == ValueCurve::exponential
                              ? std::pow(normalized, binding.exponent)
                              : normalized;
    return binding.minimum + curved * (binding.maximum - binding.minimum);
}

double Surface::feedback_input(const Binding& binding, double value) const {
    const double normalized = std::clamp(
        (value - binding.minimum) / (binding.maximum - binding.minimum), 0.0, 1.0);
    if (binding.curve == ValueCurve::exponential) {
        return std::pow(normalized, 1.0 / binding.exponent);
    }
    return normalized;
}

}  // namespace lumen::midisurf
