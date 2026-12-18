#include "lumen/convcore/convcore.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <utility>

namespace lumen::convcore {
namespace {

bool finite_unit(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

bool contains(std::string_view hay, std::string_view needle) {
    return hay.find(needle) != std::string_view::npos;
}

std::vector<std::string> split(std::string_view s, char delim) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= s.size()) {
        const std::size_t pos = s.find(delim, start);
        if (pos == std::string_view::npos) {
            parts.emplace_back(s.substr(start));
            break;
        }
        parts.emplace_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

std::optional<double> parse_number(std::string_view s) {
    if (s.empty()) return std::nullopt;
    double value = 0.0;
    const char* first = s.data();
    const char* last = s.data() + s.size();
    const auto result = std::from_chars(first, last, value);
    if (result.ec != std::errc{} || result.ptr != last || !std::isfinite(value))
        return std::nullopt;
    return value;
}

std::string format_number(double v) {
    std::array<char, 40> buf{};
    std::snprintf(buf.data(), buf.size(), "%.17g", v);
    return buf.data();
}

// Percent-escape the codec delimiters so arbitrary tags round-trip.
std::string escape(std::string_view s) {
    std::string out;
    for (const char c : s) {
        if (c == '%' || c == '\n' || c == '\r' || c == '=' || c == '|') {
            std::array<char, 8> buf{};
            std::snprintf(buf.data(), buf.size(), "%%%02X",
                          static_cast<unsigned char>(c));
            out += buf.data();
        } else {
            out += c;
        }
    }
    return out;
}

std::optional<std::string> unescape(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') {
            out += s[i];
            continue;
        }
        if (i + 2 >= s.size()) return std::nullopt;
        unsigned value = 0;
        const auto res =
            std::from_chars(s.data() + i + 1, s.data() + i + 3, value, 16);
        if (res.ec != std::errc{} || res.ptr != s.data() + i + 3)
            return std::nullopt;
        out += static_cast<char>(value);
        i += 2;
    }
    return out;
}

template <typename Enum>
std::optional<Enum> enum_from_int(std::string_view s, int max_value) {
    int value = 0;
    const auto res =
        std::from_chars(s.data(), s.data() + s.size(), value);
    if (res.ec != std::errc{} || res.ptr != s.data() + s.size() ||
        value < 0 || value > max_value)
        return std::nullopt;
    return static_cast<Enum>(value);
}

std::optional<std::uint64_t> parse_u64(std::string_view s) {
    std::uint64_t value = 0;
    const auto res =
        std::from_chars(s.data(), s.data() + s.size(), value);
    if (res.ec != std::errc{} || res.ptr != s.data() + s.size())
        return std::nullopt;
    return value;
}

void encode_intent(std::string& out, const std::string& prefix,
                   const Intent& intent) {
    out += prefix + "kind=" +
           std::to_string(static_cast<int>(intent.kind)) + "\n";
    out += prefix + "conf=" + format_number(intent.confidence) + "\n";
    out += prefix + "utterance=" + escape(intent.utterance) + "\n";
    out += prefix + "slot_count=" + std::to_string(intent.slots.size()) + "\n";
    for (std::size_t i = 0; i < intent.slots.size(); ++i) {
        const Slot& slot = intent.slots[i];
        out += prefix + "slot_" + std::to_string(i) + "=" +
               std::to_string(static_cast<int>(slot.kind)) + "|" +
               escape(slot.value) + "|" + format_number(slot.numeric) + "|" +
               (slot.has_numeric ? "1" : "0") + "|" +
               format_number(slot.confidence) + "|" +
               std::to_string(static_cast<int>(slot.source)) + "\n";
    }
}

bool decode_intent(const std::map<std::string, std::string>& kv,
                   const std::string& prefix, Intent& intent) {
    const auto get = [&](const std::string& key) -> const std::string* {
        const auto it = kv.find(prefix + key);
        return it == kv.end() ? nullptr : &it->second;
    };
    const std::string* kind = get("kind");
    const std::string* conf = get("conf");
    const std::string* utterance = get("utterance");
    const std::string* count = get("slot_count");
    if (!kind || !conf || !utterance || !count) return false;
    const auto kind_v = enum_from_int<IntentKind>(
        *kind, static_cast<int>(IntentKind::HandoffDirector));
    const auto conf_v = parse_number(*conf);
    const auto utterance_v = unescape(*utterance);
    const auto count_v = parse_u64(*count);
    if (!kind_v || !conf_v || !finite_unit(*conf_v) || !utterance_v ||
        !count_v || *count_v > 64)
        return false;
    Intent decoded;
    decoded.kind = *kind_v;
    decoded.confidence = *conf_v;
    decoded.utterance = *utterance_v;
    for (std::uint64_t i = 0; i < *count_v; ++i) {
        const std::string* line = get("slot_" + std::to_string(i));
        if (!line) return false;
        const auto parts = split(*line, '|');
        if (parts.size() != 6) return false;
        const auto slot_kind = enum_from_int<SlotKind>(
            parts[0], static_cast<int>(SlotKind::Selection));
        const auto value = unescape(parts[1]);
        const auto numeric = parse_number(parts[2]);
        const auto slot_conf = parse_number(parts[4]);
        const auto source = enum_from_int<SlotSource>(
            parts[5], static_cast<int>(SlotSource::Clarification));
        if (!slot_kind || !value || !numeric || !slot_conf ||
            !finite_unit(*slot_conf) || !source ||
            (parts[3] != "0" && parts[3] != "1"))
            return false;
        decoded.slots.push_back(Slot{*slot_kind, *value, *numeric,
                                     parts[3] == "1", *slot_conf, *source});
    }
    intent = std::move(decoded);
    return true;
}

}  // namespace

const Slot* Intent::find(SlotKind kind) const {
    for (const Slot& slot : slots)
        if (slot.kind == kind) return &slot;
    return nullptr;
}

Slot* Intent::find(SlotKind kind) {
    for (Slot& slot : slots)
        if (slot.kind == kind) return &slot;
    return nullptr;
}

void Intent::set_slot(Slot slot) {
    if (Slot* existing = find(slot.kind)) {
        *existing = std::move(slot);
    } else {
        slots.push_back(std::move(slot));
    }
}

std::vector<SlotKind> required_slots(IntentKind kind) {
    switch (kind) {
        case IntentKind::SetIntensity:
        case IntentKind::MovePosition:
        case IntentKind::SetEffect:
            return {SlotKind::Target, SlotKind::Value};
        case IntentKind::SetColor:
            return {SlotKind::Target, SlotKind::Color};
        case IntentKind::RecallCue:
            return {SlotKind::Cue};
        case IntentKind::Unknown:
        case IntentKind::Blackout:
        case IntentKind::QueryStatus:
        case IntentKind::HandoffDirector:
            return {};
    }
    return {};
}

std::vector<SlotKind> Intent::missing_required() const {
    std::vector<SlotKind> missing;
    for (const SlotKind kind : required_slots(this->kind)) {
        const Slot* slot = find(kind);
        if (!slot || !slot->filled()) missing.push_back(kind);
    }
    return missing;
}

std::string_view state_name(DialogueState state) {
    switch (state) {
        case DialogueState::Idle: return "idle";
        case DialogueState::Listening: return "listening";
        case DialogueState::Thinking: return "thinking";
        case DialogueState::Confirming: return "confirming";
        case DialogueState::Applying: return "applying";
    }
    return "idle";
}

std::string_view mode_name(Mode mode) {
    return mode == Mode::Director ? "director" : "conversational";
}

std::string_view intent_name(IntentKind kind) {
    switch (kind) {
        case IntentKind::Unknown: return "unknown";
        case IntentKind::SetIntensity: return "set_intensity";
        case IntentKind::SetColor: return "set_color";
        case IntentKind::MovePosition: return "move_position";
        case IntentKind::RecallCue: return "recall_cue";
        case IntentKind::Blackout: return "blackout";
        case IntentKind::SetEffect: return "set_effect";
        case IntentKind::QueryStatus: return "query_status";
        case IntentKind::HandoffDirector: return "handoff_director";
    }
    return "unknown";
}

std::string_view slot_name(SlotKind kind) {
    switch (kind) {
        case SlotKind::Target: return "target";
        case SlotKind::Attribute: return "attribute";
        case SlotKind::Value: return "value";
        case SlotKind::Color: return "color";
        case SlotKind::Cue: return "cue";
        case SlotKind::Duration: return "duration";
        case SlotKind::Situation: return "situation";
        case SlotKind::Selection: return "selection";
    }
    return "target";
}

std::optional<IntentKind> intent_from_name(std::string_view name) {
    const std::string key = lower(name);
    for (int i = 0; i <= static_cast<int>(IntentKind::HandoffDirector); ++i) {
        const auto kind = static_cast<IntentKind>(i);
        if (intent_name(kind) == key) return kind;
    }
    return std::nullopt;
}

bool is_valid_transition(DialogueState from, DialogueState to) {
    using S = DialogueState;
    switch (from) {
        case S::Idle: return to == S::Listening;
        case S::Listening: return to == S::Thinking || to == S::Idle;
        case S::Thinking:
            return to == S::Confirming || to == S::Listening || to == S::Idle;
        case S::Confirming: return to == S::Applying || to == S::Idle;
        case S::Applying: return to == S::Idle;
    }
    return false;
}

Intent parse_rule_based(std::string_view utterance) {
    Intent intent;
    intent.utterance = std::string(utterance);
    const std::string text = lower(utterance);
    bool tagged_intent = false;
    bool tagged_conf = false;
    std::optional<double> bare_number;

    for (const std::string& token : split(text, ' ')) {
        if (token.empty()) continue;
        const std::size_t colon = token.find(':');
        if (colon != std::string::npos && colon > 0) {
            const std::string key = token.substr(0, colon);
            const std::string value = token.substr(colon + 1);
            if (value.empty()) continue;
            if (key == "intent") {
                if (const auto kind = intent_from_name(value)) {
                    intent.kind = *kind;
                    tagged_intent = true;
                }
            } else if (key == "conf") {
                if (const auto conf = parse_number(value);
                    conf && finite_unit(*conf)) {
                    intent.confidence = *conf;
                    tagged_conf = true;
                }
            } else {
                const std::array<std::pair<std::string_view, SlotKind>, 8> keys{{
                    {"target", SlotKind::Target},
                    {"attribute", SlotKind::Attribute},
                    {"value", SlotKind::Value},
                    {"color", SlotKind::Color},
                    {"cue", SlotKind::Cue},
                    {"duration", SlotKind::Duration},
                    {"situation", SlotKind::Situation},
                    {"selection", SlotKind::Selection},
                }};
                for (const auto& [name, slot_kind] : keys) {
                    if (key != name) continue;
                    Slot slot;
                    slot.kind = slot_kind;
                    slot.value = value;
                    if (const auto num = parse_number(value)) {
                        slot.numeric = *num;
                        slot.has_numeric = true;
                    }
                    intent.set_slot(std::move(slot));
                }
            }
            continue;
        }
        if (const auto num = parse_number(token)) bare_number = num;
    }

    if (!tagged_intent) {
        // Small deterministic EN/IT keyword table (supplied strings only).
        if (contains(text, "blackout") || contains(text, "buio totale"))
            intent.kind = IntentKind::Blackout;
        else if (contains(text, "director") || contains(text, "regia"))
            intent.kind = IntentKind::HandoffDirector;
        else if (contains(text, "cue") || contains(text, "richiama"))
            intent.kind = IntentKind::RecallCue;
        else if (contains(text, "color") || contains(text, "colore"))
            intent.kind = IntentKind::SetColor;
        else if (contains(text, "effect") || contains(text, "effetto"))
            intent.kind = IntentKind::SetEffect;
        else if (contains(text, "position") || contains(text, "posizione") ||
                 contains(text, "pan") || contains(text, "tilt"))
            intent.kind = IntentKind::MovePosition;
        else if (contains(text, "intens") || contains(text, "dimmer") ||
                 contains(text, "luminos"))
            intent.kind = IntentKind::SetIntensity;
        else if (contains(text, "status") || contains(text, "stato"))
            intent.kind = IntentKind::QueryStatus;

        static constexpr std::array<std::pair<std::string_view, std::string_view>, 12>
            colours{{{"red", "red"}, {"rosso", "red"}, {"blue", "blue"},
                     {"blu", "blue"}, {"green", "green"}, {"verde", "green"},
                     {"amber", "amber"}, {"white", "white"}, {"bianco", "white"},
                     {"cyan", "cyan"}, {"ciano", "cyan"}, {"magenta", "magenta"}}};
        for (const auto& [word, canonical] : colours) {
            if (!contains(text, word)) continue;
            Slot slot;
            slot.kind = SlotKind::Color;
            slot.value = std::string(canonical);
            intent.set_slot(std::move(slot));
            if (intent.kind == IntentKind::Unknown)
                intent.kind = IntentKind::SetColor;
            break;
        }
        if (bare_number && !intent.find(SlotKind::Value) &&
            (intent.kind == IntentKind::SetIntensity ||
             intent.kind == IntentKind::MovePosition ||
             intent.kind == IntentKind::SetEffect)) {
            Slot slot;
            slot.kind = SlotKind::Value;
            slot.value = format_number(*bare_number);
            slot.numeric = *bare_number;
            slot.has_numeric = true;
            intent.set_slot(std::move(slot));
        }
        if (bare_number && intent.kind == IntentKind::RecallCue &&
            !intent.find(SlotKind::Cue)) {
            Slot slot;
            slot.kind = SlotKind::Cue;
            slot.value = format_number(*bare_number);
            slot.numeric = *bare_number;
            slot.has_numeric = true;
            intent.set_slot(std::move(slot));
        }
    }

    if (!tagged_conf) {
        intent.confidence = tagged_intent ? 0.9
                            : intent.kind != IntentKind::Unknown ? 0.75
                                                                 : 0.3;
    }
    return intent;
}

bool DialogueCore::set_confidence_threshold(double threshold) {
    if (!std::isfinite(threshold) || threshold <= 0.0 || threshold > 1.0)
        return false;
    threshold_ = threshold;
    return true;
}

bool DialogueCore::set_listening_timeout_s(double seconds) {
    if (!std::isfinite(seconds) || seconds <= 0.0 || seconds > 600.0)
        return false;
    listening_timeout_s_ = seconds;
    return true;
}

void DialogueCore::push_turn(TurnRole role, std::string text, IntentKind intent) {
    history_.push_back(Turn{role, std::move(text), state_, intent});
    ++context_.turn_count;
    if (history_.size() > kMaxHistory)
        history_.erase(history_.begin(),
                       history_.begin() +
                           static_cast<std::ptrdiff_t>(history_.size() - kMaxHistory));
}

bool DialogueCore::start_listening() {
    if (state_ != DialogueState::Idle || mode_ != Mode::Conversational)
        return false;
    state_ = DialogueState::Listening;
    listening_elapsed_s_ = 0.0;
    last_error_.clear();
    return true;
}

void DialogueCore::abort_to_idle(std::string error) {
    state_ = DialogueState::Idle;
    pending_ = Intent{};
    clarification_ = Clarification{};
    listening_elapsed_s_ = 0.0;
    last_error_ = std::move(error);
}

bool DialogueCore::cancel() {
    if (state_ == DialogueState::Idle || state_ == DialogueState::Applying)
        return false;
    abort_to_idle("cancelled");
    return true;
}

void DialogueCore::fill_from_context(Intent& intent) const {
    const std::vector<SlotKind> required = required_slots(intent.kind);
    const bool needs_target =
        std::find(required.begin(), required.end(), SlotKind::Target) !=
        required.end();
    if (!needs_target) return;
    const Slot* target = intent.find(SlotKind::Target);
    if (target && target->filled()) return;
    const std::string& remembered = !context_.last_selection.empty()
                                        ? context_.last_selection
                                        : context_.last_target;
    if (remembered.empty()) return;
    Slot slot;
    slot.kind = SlotKind::Target;
    slot.value = remembered;
    slot.confidence = 0.8;
    slot.source = SlotSource::Context;
    intent.set_slot(std::move(slot));
}

bool DialogueCore::submit_intent(Intent intent) {
    if (state_ != DialogueState::Listening) return false;
    if (!finite_unit(intent.confidence)) return false;
    fill_from_context(intent);
    pending_ = std::move(intent);
    clarification_ = Clarification{};
    state_ = DialogueState::Thinking;
    push_turn(TurnRole::User,
              pending_.utterance.empty()
                  ? std::string(intent_name(pending_.kind))
                  : pending_.utterance,
              pending_.kind);
    return true;
}

bool DialogueCore::submit_utterance(std::string_view utterance) {
    if (state_ == DialogueState::Idle && !start_listening()) return false;
    if (!submit_intent(parse_rule_based(utterance))) return false;
    return evaluate();
}

bool DialogueCore::raise_clarification(Clarification clarification) {
    clarification.attempts = clarification_.attempts;
    clarification_ = std::move(clarification);
    state_ = DialogueState::Listening;
    listening_elapsed_s_ = 0.0;
    push_turn(TurnRole::Assistant, clarification_.question_tag, pending_.kind);
    return true;
}

bool DialogueCore::evaluate() {
    if (state_ != DialogueState::Thinking) return false;
    if (pending_.kind == IntentKind::Unknown) {
        Clarification c;
        c.reason = ClarificationReason::UnknownIntent;
        c.question_tag = "which_intent";
        c.options = {"set_intensity", "set_color", "recall_cue", "blackout"};
        return raise_clarification(std::move(c));
    }
    if (const Slot* target = pending_.find(SlotKind::Target);
        target && contains(target->value, "|")) {
        Clarification c;
        c.reason = ClarificationReason::AmbiguousTarget;
        c.missing_slot = SlotKind::Target;
        c.question_tag = "which_target";
        for (std::string option : split(target->value, '|'))
            if (!option.empty()) c.options.push_back(std::move(option));
        if (c.options.size() >= 2) return raise_clarification(std::move(c));
    }
    const std::vector<SlotKind> missing = pending_.missing_required();
    if (!missing.empty()) {
        Clarification c;
        c.reason = ClarificationReason::MissingSlot;
        c.missing_slot = missing.front();
        c.question_tag = "missing_" + std::string(slot_name(missing.front()));
        return raise_clarification(std::move(c));
    }
    if (pending_.confidence < threshold_) {
        Clarification c;
        c.reason = ClarificationReason::LowConfidence;
        c.question_tag = "confirm_low_confidence";
        c.options = {"yes", "no"};
        return raise_clarification(std::move(c));
    }
    clarification_ = Clarification{};
    state_ = DialogueState::Confirming;
    return true;
}

bool DialogueCore::answer_clarification(std::string value,
                                        std::optional<double> numeric) {
    if (state_ != DialogueState::Listening || !clarification_.active())
        return false;
    const std::string answer = lower(value);
    const auto invalid = [this]() {
        if (++clarification_.attempts >= kMaxClarificationAttempts)
            abort_to_idle("clarification_exhausted");
        return false;
    };
    if (answer.empty()) return invalid();
    if (!clarification_.options.empty() &&
        std::find(clarification_.options.begin(), clarification_.options.end(),
                  answer) == clarification_.options.end())
        return invalid();

    switch (clarification_.reason) {
        case ClarificationReason::MissingSlot:
        case ClarificationReason::AmbiguousTarget: {
            Slot slot;
            slot.kind = clarification_.missing_slot;
            slot.value = answer;
            slot.source = SlotSource::Clarification;
            if (numeric && std::isfinite(*numeric)) {
                slot.numeric = *numeric;
                slot.has_numeric = true;
            } else if (const auto num = parse_number(answer)) {
                slot.numeric = *num;
                slot.has_numeric = true;
            }
            pending_.set_slot(std::move(slot));
            break;
        }
        case ClarificationReason::LowConfidence:
            if (answer == "no") {
                abort_to_idle("low_confidence_rejected");
                return true;
            }
            pending_.confidence = threshold_;
            break;
        case ClarificationReason::UnknownIntent: {
            const auto kind = intent_from_name(answer);
            if (!kind || *kind == IntentKind::Unknown) return invalid();
            pending_.kind = *kind;
            pending_.confidence = std::max(pending_.confidence, threshold_);
            fill_from_context(pending_);
            break;
        }
        case ClarificationReason::None:
            return false;
    }
    const int attempts = clarification_.attempts;
    clarification_ = Clarification{};
    clarification_.attempts = attempts;
    state_ = DialogueState::Thinking;
    push_turn(TurnRole::User, answer, pending_.kind);
    return true;
}

bool DialogueCore::confirm() {
    if (state_ != DialogueState::Confirming) return false;
    state_ = DialogueState::Applying;
    return true;
}

bool DialogueCore::reject() {
    if (state_ != DialogueState::Confirming) return false;
    abort_to_idle("rejected");
    return true;
}

bool DialogueCore::apply_done(bool success) {
    if (state_ != DialogueState::Applying) return false;
    const Intent applied = pending_;
    state_ = DialogueState::Idle;
    pending_ = Intent{};
    clarification_ = Clarification{};
    if (!success) {
        last_error_ = "apply_failed";
        push_turn(TurnRole::Assistant, "apply_failed", applied.kind);
        return true;
    }
    ++context_.applied_count;
    context_.last_intent = applied.kind;
    if (const Slot* s = applied.find(SlotKind::Situation); s && s->filled())
        context_.last_situation = s->value;
    if (const Slot* s = applied.find(SlotKind::Selection); s && s->filled())
        context_.last_selection = s->value;
    if (const Slot* s = applied.find(SlotKind::Target); s && s->filled()) {
        context_.last_target = s->value;
        if (!applied.find(SlotKind::Selection))
            context_.last_selection = s->value;
    }
    last_error_.clear();
    push_turn(TurnRole::Assistant, "applied", applied.kind);
    if (applied.kind == IntentKind::HandoffDirector) {
        handoff_ = Handoff{true, Mode::Conversational, Mode::Director,
                           "intent_handoff", applied, false};
        mode_ = Mode::Director;
    }
    return true;
}

bool DialogueCore::tick(double elapsed_s) {
    if (!std::isfinite(elapsed_s) || elapsed_s < 0.0) return false;
    if (state_ != DialogueState::Listening) return true;
    listening_elapsed_s_ += elapsed_s;
    if (listening_elapsed_s_ >= listening_timeout_s_)
        abort_to_idle("listening_timeout");
    return true;
}

bool DialogueCore::request_handoff(std::string reason_tag) {
    if (mode_ != Mode::Conversational || state_ == DialogueState::Applying)
        return false;
    Intent carried = pending_.kind != IntentKind::Unknown ? pending_ : Intent{};
    if (carried.kind == IntentKind::Unknown) {
        carried.kind = context_.last_intent;
        if (!context_.last_selection.empty()) {
            Slot slot;
            slot.kind = SlotKind::Selection;
            slot.value = context_.last_selection;
            slot.source = SlotSource::Context;
            carried.set_slot(std::move(slot));
        }
        if (!context_.last_situation.empty()) {
            Slot slot;
            slot.kind = SlotKind::Situation;
            slot.value = context_.last_situation;
            slot.source = SlotSource::Context;
            carried.set_slot(std::move(slot));
        }
        carried.confidence = 1.0;
    }
    handoff_ = Handoff{true, Mode::Conversational, Mode::Director,
                       std::move(reason_tag), std::move(carried), false};
    mode_ = Mode::Director;
    state_ = DialogueState::Idle;
    pending_ = Intent{};
    clarification_ = Clarification{};
    push_turn(TurnRole::System, "handoff_director", handoff_.carried.kind);
    return true;
}

bool DialogueCore::acknowledge_handoff() {
    if (!handoff_.pending) return false;
    handoff_.pending = false;
    handoff_.acknowledged = true;
    return true;
}

bool DialogueCore::return_to_conversational() {
    if (mode_ != Mode::Director) return false;
    mode_ = Mode::Conversational;
    state_ = DialogueState::Idle;
    handoff_.pending = false;
    push_turn(TurnRole::System, "return_conversational", context_.last_intent);
    return true;
}

void DialogueCore::reset() {
    const double threshold = threshold_;
    const double timeout = listening_timeout_s_;
    *this = DialogueCore{};
    threshold_ = threshold;
    listening_timeout_s_ = timeout;
}

std::string DialogueCore::encode() const {
    std::string out = "LUMEN-CONVCORE-1\n";
    out += "state=" + std::to_string(static_cast<int>(state_)) + "\n";
    out += "mode=" + std::to_string(static_cast<int>(mode_)) + "\n";
    out += "threshold=" + format_number(threshold_) + "\n";
    out += "timeout=" + format_number(listening_timeout_s_) + "\n";
    out += "listening_elapsed=" + format_number(listening_elapsed_s_) + "\n";
    out += "last_error=" + escape(last_error_) + "\n";
    out += "ctx_situation=" + escape(context_.last_situation) + "\n";
    out += "ctx_selection=" + escape(context_.last_selection) + "\n";
    out += "ctx_target=" + escape(context_.last_target) + "\n";
    out += "ctx_last_intent=" +
           std::to_string(static_cast<int>(context_.last_intent)) + "\n";
    out += "ctx_applied=" + std::to_string(context_.applied_count) + "\n";
    out += "ctx_turns=" + std::to_string(context_.turn_count) + "\n";
    encode_intent(out, "pending_", pending_);
    out += "clarif_reason=" +
           std::to_string(static_cast<int>(clarification_.reason)) + "\n";
    out += "clarif_slot=" +
           std::to_string(static_cast<int>(clarification_.missing_slot)) + "\n";
    out += "clarif_question=" + escape(clarification_.question_tag) + "\n";
    out += "clarif_attempts=" + std::to_string(clarification_.attempts) + "\n";
    out += "clarif_option_count=" +
           std::to_string(clarification_.options.size()) + "\n";
    for (std::size_t i = 0; i < clarification_.options.size(); ++i)
        out += "clarif_option_" + std::to_string(i) + "=" +
               escape(clarification_.options[i]) + "\n";
    out += std::string("handoff_pending=") + (handoff_.pending ? "1" : "0") + "\n";
    out += "handoff_from=" + std::to_string(static_cast<int>(handoff_.from)) + "\n";
    out += "handoff_to=" + std::to_string(static_cast<int>(handoff_.to)) + "\n";
    out += "handoff_reason=" + escape(handoff_.reason_tag) + "\n";
    out += std::string("handoff_ack=") + (handoff_.acknowledged ? "1" : "0") + "\n";
    encode_intent(out, "carried_", handoff_.carried);
    out += "history_count=" + std::to_string(history_.size()) + "\n";
    for (std::size_t i = 0; i < history_.size(); ++i) {
        const Turn& turn = history_[i];
        out += "turn_" + std::to_string(i) + "=" +
               std::to_string(static_cast<int>(turn.role)) + "|" +
               std::to_string(static_cast<int>(turn.state_after)) + "|" +
               std::to_string(static_cast<int>(turn.intent)) + "|" +
               escape(turn.text) + "\n";
    }
    return out;
}

bool DialogueCore::decode(std::string_view text, DialogueCore& out) {
    const std::vector<std::string> lines = split(text, '\n');
    if (lines.empty() || lines.front() != "LUMEN-CONVCORE-1") return false;
    std::map<std::string, std::string> kv;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        if (lines[i].empty()) continue;
        const std::size_t eq = lines[i].find('=');
        if (eq == std::string::npos || eq == 0) return false;
        if (!kv.emplace(lines[i].substr(0, eq), lines[i].substr(eq + 1)).second)
            return false;  // duplicate key
    }
    const auto get = [&](const char* key) -> const std::string* {
        const auto it = kv.find(key);
        return it == kv.end() ? nullptr : &it->second;
    };
    DialogueCore decoded;
    const std::string* state = get("state");
    const std::string* mode = get("mode");
    const std::string* threshold = get("threshold");
    const std::string* timeout = get("timeout");
    const std::string* elapsed = get("listening_elapsed");
    if (!state || !mode || !threshold || !timeout || !elapsed) return false;
    const auto state_v = enum_from_int<DialogueState>(
        *state, static_cast<int>(DialogueState::Applying));
    const auto mode_v =
        enum_from_int<Mode>(*mode, static_cast<int>(Mode::Director));
    const auto threshold_v = parse_number(*threshold);
    const auto timeout_v = parse_number(*timeout);
    const auto elapsed_v = parse_number(*elapsed);
    if (!state_v || !mode_v || !threshold_v || !timeout_v || !elapsed_v ||
        *elapsed_v < 0.0)
        return false;
    decoded.state_ = *state_v;
    decoded.mode_ = *mode_v;
    if (!decoded.set_confidence_threshold(*threshold_v) ||
        !decoded.set_listening_timeout_s(*timeout_v))
        return false;
    decoded.listening_elapsed_s_ = *elapsed_v;

    const std::string* last_error = get("last_error");
    const std::string* situation = get("ctx_situation");
    const std::string* selection = get("ctx_selection");
    const std::string* target = get("ctx_target");
    const std::string* last_intent = get("ctx_last_intent");
    const std::string* applied = get("ctx_applied");
    const std::string* turns = get("ctx_turns");
    if (!last_error || !situation || !selection || !target || !last_intent ||
        !applied || !turns)
        return false;
    const auto error_v = unescape(*last_error);
    const auto situation_v = unescape(*situation);
    const auto selection_v = unescape(*selection);
    const auto target_v = unescape(*target);
    const auto last_intent_v = enum_from_int<IntentKind>(
        *last_intent, static_cast<int>(IntentKind::HandoffDirector));
    const auto applied_v = parse_u64(*applied);
    const auto turns_v = parse_u64(*turns);
    if (!error_v || !situation_v || !selection_v || !target_v ||
        !last_intent_v || !applied_v || !turns_v)
        return false;
    decoded.last_error_ = *error_v;
    decoded.context_.last_situation = *situation_v;
    decoded.context_.last_selection = *selection_v;
    decoded.context_.last_target = *target_v;
    decoded.context_.last_intent = *last_intent_v;
    decoded.context_.applied_count = *applied_v;
    decoded.context_.turn_count = *turns_v;

    if (!decode_intent(kv, "pending_", decoded.pending_)) return false;

    const std::string* reason = get("clarif_reason");
    const std::string* slot = get("clarif_slot");
    const std::string* question = get("clarif_question");
    const std::string* attempts = get("clarif_attempts");
    const std::string* option_count = get("clarif_option_count");
    if (!reason || !slot || !question || !attempts || !option_count)
        return false;
    const auto reason_v = enum_from_int<ClarificationReason>(
        *reason, static_cast<int>(ClarificationReason::UnknownIntent));
    const auto slot_v = enum_from_int<SlotKind>(
        *slot, static_cast<int>(SlotKind::Selection));
    const auto question_v = unescape(*question);
    const auto attempts_v = parse_u64(*attempts);
    const auto options_v = parse_u64(*option_count);
    if (!reason_v || !slot_v || !question_v || !attempts_v || !options_v ||
        *attempts_v > 100 || *options_v > 64)
        return false;
    decoded.clarification_.reason = *reason_v;
    decoded.clarification_.missing_slot = *slot_v;
    decoded.clarification_.question_tag = *question_v;
    decoded.clarification_.attempts = static_cast<int>(*attempts_v);
    for (std::uint64_t i = 0; i < *options_v; ++i) {
        const std::string* option =
            get(("clarif_option_" + std::to_string(i)).c_str());
        if (!option) return false;
        const auto value = unescape(*option);
        if (!value) return false;
        decoded.clarification_.options.push_back(*value);
    }

    const std::string* h_pending = get("handoff_pending");
    const std::string* h_from = get("handoff_from");
    const std::string* h_to = get("handoff_to");
    const std::string* h_reason = get("handoff_reason");
    const std::string* h_ack = get("handoff_ack");
    if (!h_pending || !h_from || !h_to || !h_reason || !h_ack) return false;
    const auto from_v =
        enum_from_int<Mode>(*h_from, static_cast<int>(Mode::Director));
    const auto to_v =
        enum_from_int<Mode>(*h_to, static_cast<int>(Mode::Director));
    const auto reason_text = unescape(*h_reason);
    if (!from_v || !to_v || !reason_text ||
        (*h_pending != "0" && *h_pending != "1") ||
        (*h_ack != "0" && *h_ack != "1"))
        return false;
    decoded.handoff_.pending = *h_pending == "1";
    decoded.handoff_.from = *from_v;
    decoded.handoff_.to = *to_v;
    decoded.handoff_.reason_tag = *reason_text;
    decoded.handoff_.acknowledged = *h_ack == "1";
    if (!decode_intent(kv, "carried_", decoded.handoff_.carried)) return false;

    const std::string* history_count = get("history_count");
    if (!history_count) return false;
    const auto history_v = parse_u64(*history_count);
    if (!history_v || *history_v > kMaxHistory) return false;
    for (std::uint64_t i = 0; i < *history_v; ++i) {
        const std::string* line = get(("turn_" + std::to_string(i)).c_str());
        if (!line) return false;
        const auto parts = split(*line, '|');
        if (parts.size() != 4) return false;
        const auto role = enum_from_int<TurnRole>(
            parts[0], static_cast<int>(TurnRole::System));
        const auto after = enum_from_int<DialogueState>(
            parts[1], static_cast<int>(DialogueState::Applying));
        const auto intent = enum_from_int<IntentKind>(
            parts[2], static_cast<int>(IntentKind::HandoffDirector));
        const auto turn_text = unescape(parts[3]);
        if (!role || !after || !intent || !turn_text) return false;
        decoded.history_.push_back(Turn{*role, *turn_text, *after, *intent});
    }

    out = std::move(decoded);
    return true;
}

}  // namespace lumen::convcore
