#include "lumen/dirinter/dirinter.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::dirinter {
namespace {

bool valid_kind(IntentKind kind) noexcept {
    switch (kind) {
    case IntentKind::SetIntensity:
    case IntentKind::SetRate:
    case IntentKind::TightenIntensityLimit:
    case IntentKind::TightenRateLimit:
        return true;
    }
    return false;
}

bool valid_intent(const Intent& intent) noexcept {
    return !intent.id.empty() && !intent.target.empty() &&
           valid_kind(intent.kind) && std::isfinite(intent.value) &&
           intent.value >= 0.0 && intent.value <= 1.0 &&
           std::isfinite(intent.confidence) && intent.confidence >= 0.0 &&
           intent.confidence <= 1.0;
}

bool contains_id(const std::vector<std::string>& ids,
                 std::string_view id) noexcept {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

char fold_ascii(char c) noexcept {
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c - 'A' + 'a');
    }
    return c;
}

bool contains_folded(std::string_view text, std::string_view query) noexcept {
    if (query.empty()) {
        return true;
    }
    if (query.size() > text.size()) {
        return false;
    }
    for (std::size_t start = 0; start + query.size() <= text.size(); ++start) {
        bool match = true;
        for (std::size_t i = 0; i < query.size(); ++i) {
            if (fold_ascii(text[start + i]) != fold_ascii(query[i])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

bool valid_unit(double value) noexcept {
    return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

std::string format_number(double value) {
    if (value == 0.0) {
        value = 0.0;
    }
    char buffer[64]{};
    const auto result = std::to_chars(
        buffer, buffer + sizeof(buffer), value, std::chars_format::general,
        std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer, result.ptr);
}

bool parse_number(std::string_view text, double& value) noexcept {
    if (text.empty()) {
        return false;
    }
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value,
                        std::chars_format::general);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
           std::isfinite(value);
}

std::string escape_field(std::string_view text) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char c : text) {
        switch (c) {
        case '\\':
            result += "\\\\";
            break;
        case '\t':
            result += "\\t";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        default:
            if (c < 0x20U || c == 0x7fU) {
                result += "\\x";
                result += hex[(c >> 4U) & 0x0fU];
                result += hex[c & 0x0fU];
            } else {
                result += static_cast<char>(c);
            }
        }
    }
    return result;
}

int hex_value(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

bool unescape_field(std::string_view text, std::string& result) {
    result.clear();
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\') {
            result += text[i];
            continue;
        }
        if (++i >= text.size()) {
            return false;
        }
        switch (text[i]) {
        case '\\':
            result += '\\';
            break;
        case 't':
            result += '\t';
            break;
        case 'n':
            result += '\n';
            break;
        case 'r':
            result += '\r';
            break;
        case 'x': {
            if (i + 2 >= text.size()) {
                return false;
            }
            const int high = hex_value(text[i + 1]);
            const int low = hex_value(text[i + 2]);
            if (high < 0 || low < 0) {
                return false;
            }
            result += static_cast<char>((high << 4) | low);
            i += 2;
            break;
        }
        default:
            return false;
        }
    }
    return true;
}

std::vector<std::string_view> split(std::string_view text, char delimiter) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == delimiter) {
            fields.push_back(text.substr(start, i - start));
            start = i + 1;
        }
    }
    return fields;
}

bool next_line(std::string_view text, std::size_t& position,
               std::string_view& line) noexcept {
    if (position >= text.size()) {
        return false;
    }
    const std::size_t end = text.find('\n', position);
    if (end == std::string_view::npos) {
        line = text.substr(position);
        position = text.size();
    } else {
        line = text.substr(position, end - position);
        position = end + 1;
    }
    return true;
}

} // namespace

const char* to_string(IntentKind kind) noexcept {
    switch (kind) {
    case IntentKind::SetIntensity:
        return "set-intensity";
    case IntentKind::SetRate:
        return "set-rate";
    case IntentKind::TightenIntensityLimit:
        return "tighten-intensity-limit";
    case IntentKind::TightenRateLimit:
        return "tighten-rate-limit";
    }
    return "unknown";
}

const char* to_string(Status status) noexcept {
    switch (status) {
    case Status::Ok:
        return "ok";
    case Status::Invalid:
        return "invalid";
    case Status::Duplicate:
        return "duplicate";
    case Status::NotFound:
        return "not-found";
    case Status::Unsafe:
        return "unsafe";
    case Status::LowConfidence:
        return "low-confidence";
    case Status::NoSelection:
        return "no-selection";
    case Status::NothingToUndo:
        return "nothing-to-undo";
    case Status::NothingToRedo:
        return "nothing-to-redo";
    case Status::Unsupported:
        return "unsupported";
    }
    return "unknown";
}

std::optional<IntentKind> parse_intent_kind(std::string_view text) noexcept {
    if (text == "set-intensity") {
        return IntentKind::SetIntensity;
    }
    if (text == "set-rate") {
        return IntentKind::SetRate;
    }
    if (text == "tighten-intensity-limit") {
        return IntentKind::TightenIntensityLimit;
    }
    if (text == "tighten-rate-limit") {
        return IntentKind::TightenRateLimit;
    }
    return std::nullopt;
}

Status Registry::add(Intent intent) {
    if (!valid_intent(intent)) {
        return Status::Invalid;
    }
    if (find(intent.id) != nullptr) {
        return Status::Duplicate;
    }
    intents_.push_back(std::move(intent));
    return Status::Ok;
}

Status Registry::remove(std::string_view id) {
    const auto found = std::find_if(intents_.begin(), intents_.end(),
                                    [id](const Intent& intent) {
                                        return intent.id == id;
                                    });
    if (found == intents_.end()) {
        return Status::NotFound;
    }
    intents_.erase(found);
    selected_.erase(std::remove(selected_.begin(), selected_.end(), id),
                    selected_.end());
    return Status::Ok;
}

const Intent* Registry::find(std::string_view id) const noexcept {
    const auto found = std::find_if(intents_.begin(), intents_.end(),
                                    [id](const Intent& intent) {
                                        return intent.id == id;
                                    });
    return found == intents_.end() ? nullptr : &*found;
}

Status Registry::select(std::string_view id, bool selected) {
    if (find(id) == nullptr) {
        return Status::NotFound;
    }
    const bool already_selected = is_selected(id);
    if (selected && !already_selected) {
        selected_.emplace_back(id);
    } else if (!selected && already_selected) {
        selected_.erase(std::remove(selected_.begin(), selected_.end(), id),
                        selected_.end());
    }
    return Status::Ok;
}

Status Registry::toggle_selection(std::string_view id) {
    return select(id, !is_selected(id));
}

void Registry::clear_selection() noexcept {
    selected_.clear();
}

bool Registry::is_selected(std::string_view id) const noexcept {
    return contains_id(selected_, id);
}

std::vector<std::string> Registry::selected_ids() const {
    return selected_;
}

std::vector<Intent> Registry::search(SearchFilter filter) const {
    std::vector<Intent> matches;
    for (const Intent& intent : intents_) {
        if (filter.kind && intent.kind != *filter.kind) {
            continue;
        }
        if (filter.min_confidence &&
            intent.confidence < *filter.min_confidence) {
            continue;
        }
        if (filter.selected_only && !is_selected(intent.id)) {
            continue;
        }
        const std::string kind = to_string(intent.kind);
        if (!contains_folded(intent.id, filter.query) &&
            !contains_folded(intent.target, filter.query) &&
            !contains_folded(intent.explanation, filter.query) &&
            !contains_folded(kind, filter.query)) {
            continue;
        }
        matches.push_back(intent);
    }
    return matches;
}

std::vector<Intent> Registry::visible() const {
    SearchFilter filter;
    filter.query = query_;
    return search(std::move(filter));
}

AccessibilitySnapshot Registry::accessibility_snapshot() const {
    AccessibilitySnapshot snapshot;
    for (const Intent& intent : intents_) {
        const ApplyResult result = evaluate({intent.id});
        std::string label = intent.target;
        label += ": ";
        label += to_string(intent.kind);
        label += " ";
        label += format_number(intent.value);
        snapshot.intents.push_back(
            {intent.id, std::move(label), intent.explanation,
             intent.confidence, is_selected(intent.id),
             result.status == Status::Ok});
    }
    snapshot.actions = {Action::Select, Action::ToggleSelection,
                        Action::ApplySelected, Action::Undo, Action::Redo,
                        Action::Search, Action::ClearSelection};
    snapshot.announcement =
        std::to_string(selected_.size()) + " intent(s) selected.";
    return snapshot;
}

Status Registry::set_confidence_threshold(double threshold) noexcept {
    if (!valid_unit(threshold)) {
        return Status::Invalid;
    }
    confidence_threshold_ = threshold;
    return Status::Ok;
}

double Registry::confidence_threshold() const noexcept {
    return confidence_threshold_;
}

const ModelState& Registry::state() const noexcept {
    return state_;
}

ApplyResult Registry::evaluate(const std::vector<std::string>& ids) const {
    ApplyResult result;
    result.before = state_;
    result.after = state_;
    if (ids.empty()) {
        result.status = Status::NoSelection;
        result.explanation = "No intents selected.";
        return result;
    }

    ModelState candidate = state_;
    for (const std::string& id : ids) {
        const Intent* intent = find(id);
        if (intent == nullptr) {
            result.status = Status::NotFound;
            result.explanation = "An intent in the operation was not found.";
            return result;
        }
        if (!intent->validated) {
            result.status = Status::Invalid;
            result.explanation = "The intent has not been validated.";
            return result;
        }
        if (intent->confidence < confidence_threshold_) {
            result.status = Status::LowConfidence;
            result.explanation = "The intent is below the confidence threshold.";
            return result;
        }

        switch (intent->kind) {
        case IntentKind::SetIntensity:
            if (intent->value > candidate.safety.max_intensity) {
                result.status = Status::Unsafe;
                result.explanation = "Intensity exceeds the safety limit.";
                return result;
            }
            candidate.intensity = intent->value;
            break;
        case IntentKind::SetRate:
            if (intent->value > candidate.safety.max_rate) {
                result.status = Status::Unsafe;
                result.explanation = "Rate exceeds the safety limit.";
                return result;
            }
            candidate.rate = intent->value;
            break;
        case IntentKind::TightenIntensityLimit:
            if (intent->value > candidate.safety.max_intensity) {
                result.status = Status::Unsafe;
                result.explanation = "A safety limit cannot be loosened.";
                return result;
            }
            candidate.safety.max_intensity = intent->value;
            candidate.intensity =
                std::min(candidate.intensity, candidate.safety.max_intensity);
            break;
        case IntentKind::TightenRateLimit:
            if (intent->value > candidate.safety.max_rate) {
                result.status = Status::Unsafe;
                result.explanation = "A safety limit cannot be loosened.";
                return result;
            }
            candidate.safety.max_rate = intent->value;
            candidate.rate = std::min(candidate.rate, candidate.safety.max_rate);
            break;
        }
        result.applied.push_back(id);
    }

    result.status = Status::Ok;
    result.after = candidate;
    result.explanation = "Validated deterministic preview.";
    return result;
}

ApplyResult Registry::preview_selected() const {
    return evaluate(selected_);
}

ApplyResult Registry::apply_selected() {
    ApplyResult result = evaluate(selected_);
    if (result.status != Status::Ok) {
        result.applied.clear();
        return result;
    }
    undo_.push_back({state_, result.after, result.applied});
    state_ = result.after;
    redo_.clear();
    result.explanation = "Validated intents applied to the model.";
    return result;
}

Status Registry::tighten_safety(const SafetyEnvelope& requested) noexcept {
    if (!valid_unit(requested.max_intensity) ||
        !valid_unit(requested.max_rate)) {
        return Status::Invalid;
    }
    if (requested.max_intensity > state_.safety.max_intensity ||
        requested.max_rate > state_.safety.max_rate) {
        return Status::Unsafe;
    }
    if (requested.max_intensity == state_.safety.max_intensity &&
        requested.max_rate == state_.safety.max_rate) {
        return Status::Ok;
    }

    const ModelState before = state_;
    state_.safety = requested;
    state_.intensity = std::min(state_.intensity, requested.max_intensity);
    state_.rate = std::min(state_.rate, requested.max_rate);
    undo_.push_back({before, state_, {"safety-envelope"}});
    redo_.clear();
    return Status::Ok;
}

ModelState Registry::restore_safely(const ModelState& desired) const noexcept {
    ModelState restored = desired;
    restored.safety.max_intensity =
        std::min(state_.safety.max_intensity, desired.safety.max_intensity);
    restored.safety.max_rate =
        std::min(state_.safety.max_rate, desired.safety.max_rate);
    restored.intensity =
        std::min(desired.intensity, restored.safety.max_intensity);
    restored.rate = std::min(desired.rate, restored.safety.max_rate);
    return restored;
}

Status Registry::undo() {
    if (undo_.empty()) {
        return Status::NothingToUndo;
    }
    Transaction transaction = std::move(undo_.back());
    undo_.pop_back();
    state_ = restore_safely(transaction.before);
    redo_.push_back(std::move(transaction));
    return Status::Ok;
}

Status Registry::redo() {
    if (redo_.empty()) {
        return Status::NothingToRedo;
    }
    Transaction transaction = std::move(redo_.back());
    redo_.pop_back();
    state_ = restore_safely(transaction.after);
    undo_.push_back(std::move(transaction));
    return Status::Ok;
}

Status Registry::dispatch(const InputEvent& event) {
    Action action = event.action;
    if (action == Action::DeviceDefault) {
        if (event.modality == InputModality::Keyboard) {
            switch (event.key) {
            case Key::Space:
                action = Action::ToggleSelection;
                break;
            case Key::Enter:
            case Key::CtrlEnter:
                action = Action::ApplySelected;
                break;
            case Key::Escape:
                action = Action::ClearSelection;
                break;
            case Key::CtrlZ:
                action = Action::Undo;
                break;
            case Key::CtrlShiftZ:
                action = Action::Redo;
                break;
            case Key::None:
                return Status::Unsupported;
            }
        } else if (event.modality == InputModality::Mouse ||
                   event.modality == InputModality::Touch) {
            switch (event.gesture) {
            case PointerGesture::Tap:
                action = Action::Select;
                break;
            case PointerGesture::LongPress:
                action = Action::ToggleSelection;
                break;
            case PointerGesture::DoubleTap:
                action = Action::ApplySelected;
                break;
            case PointerGesture::None:
                return Status::Unsupported;
            }
        } else {
            return Status::Unsupported;
        }
    }

    switch (action) {
    case Action::Select:
        return select(event.id, true);
    case Action::ToggleSelection:
        return toggle_selection(event.id);
    case Action::ApplySelected:
        return apply_selected().status;
    case Action::Undo:
        return undo();
    case Action::Redo:
        return redo();
    case Action::Search:
        query_ = event.text;
        return Status::Ok;
    case Action::ClearSelection:
        clear_selection();
        return Status::Ok;
    case Action::DeviceDefault:
        return Status::Unsupported;
    }
    return Status::Unsupported;
}

Profile Registry::profile() const {
    return {confidence_threshold_, intents_};
}

Status Registry::load_profile(const Profile& profile_value) {
    if (!valid_unit(profile_value.confidence_threshold)) {
        return Status::Invalid;
    }
    std::vector<Intent> candidate;
    candidate.reserve(profile_value.intents.size());
    for (const Intent& intent : profile_value.intents) {
        if (!valid_intent(intent)) {
            return Status::Invalid;
        }
        const auto duplicate =
            std::find_if(candidate.begin(), candidate.end(),
                         [&intent](const Intent& existing) {
                             return existing.id == intent.id;
                         });
        if (duplicate != candidate.end()) {
            return Status::Duplicate;
        }
        candidate.push_back(intent);
    }
    intents_ = std::move(candidate);
    confidence_threshold_ = profile_value.confidence_threshold;
    selected_.clear();
    undo_.clear();
    redo_.clear();
    query_.clear();
    return Status::Ok;
}

std::string Registry::encode(const Profile& profile_value) {
    std::string encoded = "DIP1\nT\t";
    encoded += format_number(profile_value.confidence_threshold);
    encoded += '\n';
    for (const Intent& intent : profile_value.intents) {
        encoded += escape_field(intent.id);
        encoded += '\t';
        encoded += escape_field(intent.target);
        encoded += '\t';
        encoded += to_string(intent.kind);
        encoded += '\t';
        encoded += format_number(intent.value);
        encoded += '\t';
        encoded += format_number(intent.confidence);
        encoded += '\t';
        encoded += intent.validated ? '1' : '0';
        encoded += '\t';
        encoded += escape_field(intent.explanation);
        encoded += '\n';
    }
    return encoded;
}

std::optional<Profile> Registry::decode(std::string_view encoded) {
    std::size_t position = 0;
    std::string_view line;
    if (!next_line(encoded, position, line) || line != "DIP1") {
        return std::nullopt;
    }
    if (!next_line(encoded, position, line)) {
        return std::nullopt;
    }
    const auto threshold_fields = split(line, '\t');
    double threshold = 0.0;
    if (threshold_fields.size() != 2 || threshold_fields[0] != "T" ||
        !parse_number(threshold_fields[1], threshold) ||
        !valid_unit(threshold)) {
        return std::nullopt;
    }

    Profile profile_value;
    profile_value.confidence_threshold = threshold;
    while (next_line(encoded, position, line)) {
        if (line.empty()) {
            return std::nullopt;
        }
        const auto fields = split(line, '\t');
        if (fields.size() != 7) {
            return std::nullopt;
        }

        Intent intent;
        if (!unescape_field(fields[0], intent.id) ||
            !unescape_field(fields[1], intent.target) ||
            !unescape_field(fields[6], intent.explanation)) {
            return std::nullopt;
        }
        const auto kind = parse_intent_kind(fields[2]);
        if (!kind || !parse_number(fields[3], intent.value) ||
            !parse_number(fields[4], intent.confidence)) {
            return std::nullopt;
        }
        intent.kind = *kind;
        if (fields[5] == "1") {
            intent.validated = true;
        } else if (fields[5] == "0") {
            intent.validated = false;
        } else {
            return std::nullopt;
        }
        if (!valid_intent(intent)) {
            return std::nullopt;
        }
        const auto duplicate =
            std::find_if(profile_value.intents.begin(),
                         profile_value.intents.end(),
                         [&intent](const Intent& existing) {
                             return existing.id == intent.id;
                         });
        if (duplicate != profile_value.intents.end()) {
            return std::nullopt;
        }
        profile_value.intents.push_back(std::move(intent));
    }
    return profile_value;
}

} // namespace lumen::dirinter
