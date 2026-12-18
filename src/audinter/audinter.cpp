#include "lumen/audinter/audinter.hpp"

#include <charconv>
#include <string_view>
#include <system_error>
#include <utility>

namespace lumen::audinter {
namespace {

bool validProfile(const Profile& profile) {
    return !profile.name.empty() && profile.name.size() <= 128 &&
           profile.thresholdMilliDb >= -120000 &&
           profile.thresholdMilliDb <= 0 && profile.attackMs <= 60000 &&
           profile.releaseMs <= 60000 && profile.holdMs <= 60000;
}

bool validSpec(const InputSpec& spec) {
    return !spec.id.empty() && spec.id.size() <= 64 &&
           !spec.name.empty() && spec.name.size() <= 128 &&
           spec.channels >= 1 && spec.channels <= 64 &&
           spec.sampleRate >= 8000 && spec.sampleRate <= 384000;
}

char hexDigit(unsigned char value) {
    constexpr char digits[] = "0123456789abcdef";
    return digits[value & 0x0fU];
}

std::string hexEncode(const std::string& value) {
    std::string result;
    result.reserve(value.size() * 2);
    for (const unsigned char byte : value) {
        result.push_back(hexDigit(static_cast<unsigned char>(byte >> 4U)));
        result.push_back(hexDigit(byte));
    }
    return result;
}

int fromHex(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

bool hexDecode(std::string_view value, std::string& result) {
    if ((value.size() % 2U) != 0U || value.size() > 256U) {
        return false;
    }

    std::string decoded;
    decoded.reserve(value.size() / 2U);
    for (std::size_t index = 0; index < value.size(); index += 2U) {
        const int high = fromHex(value[index]);
        const int low = fromHex(value[index + 1U]);
        if (high < 0 || low < 0) {
            return false;
        }
        decoded.push_back(static_cast<char>((high << 4) | low));
    }

    result = std::move(decoded);
    return true;
}

template <typename Integer>
bool parseInteger(std::string_view value, Integer& result) {
    if (value.empty()) {
        return false;
    }
    Integer parsed{};
    const char* const begin = value.data();
    const char* const end = begin + value.size();
    const auto conversion = std::from_chars(begin, end, parsed);
    if (conversion.ec != std::errc{} || conversion.ptr != end) {
        return false;
    }
    result = parsed;
    return true;
}

std::string lowerAscii(const std::string& value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char byte : value) {
        result.push_back(byte >= 'A' && byte <= 'Z'
                             ? static_cast<char>(byte - 'A' + 'a')
                             : static_cast<char>(byte));
    }
    return result;
}

bool containsText(const std::string& value, const std::string& query) {
    return lowerAscii(value).find(query) != std::string::npos;
}

std::string stateFor(const InputView& input) {
    if (!input.available) {
        return "Unavailable";
    }
    if (!input.enabled) {
        return "Disabled";
    }
    if (input.capturing && input.muted) {
        return "Capturing, muted";
    }
    if (input.capturing) {
        return "Capturing";
    }
    if (input.muted) {
        return "Ready, muted";
    }
    return "Ready";
}

} // namespace

bool Registry::addSimulatedInput(const InputSpec& spec) {
    if (!validSpec(spec) || entries_.find(spec.id) != entries_.end()) {
        return false;
    }

    Entry entry;
    entry.spec = spec;
    const std::string id = spec.id;
    entries_.emplace(id, std::move(entry));
    announce(id, "Added simulated audio input");
    return true;
}

bool Registry::removeInput(const std::string& id) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) {
        return false;
    }
    entries_.erase(found);
    announce(id, "Removed simulated audio input");
    return true;
}

bool Registry::setSimulatedAvailability(const std::string& id,
                                        bool available) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) {
        return false;
    }

    Entry& entry = found->second;
    entry.spec.available = available;
    if (!available) {
        entry.capturing = false;
        entry.reading = AnalysisReading{};
    }
    announce(id, available ? "Simulated input available"
                           : "Simulated input unavailable");
    return true;
}

std::optional<InputView> Registry::get(const std::string& id) const {
    const auto found = entries_.find(id);
    if (found == entries_.end()) {
        return std::nullopt;
    }
    return makeView(found->second);
}

std::vector<InputView> Registry::all() const {
    std::vector<InputView> result;
    result.reserve(entries_.size());
    for (const auto& [id, entry] : entries_) {
        static_cast<void>(id);
        result.push_back(makeView(entry));
    }
    return result;
}

std::vector<InputView> Registry::search(const InputFilter& filter) const {
    const std::string query = lowerAscii(filter.text);
    std::vector<InputView> result;
    for (const auto& [id, entry] : entries_) {
        const InputView input = makeView(entry);
        if (filter.enabledOnly && !input.enabled) {
            continue;
        }
        if (filter.availableOnly && !input.available) {
            continue;
        }
        if (filter.capturingOnly && !input.capturing) {
            continue;
        }
        if (!query.empty() && !containsText(input.id, query) &&
            !containsText(input.name, query)) {
            continue;
        }
        result.push_back(input);
    }
    return result;
}

bool Registry::selectMany(const std::vector<std::string>& ids, bool selected) {
    if (!containsAll(ids)) {
        return false;
    }
    for (const std::string& id : ids) {
        entries_.at(id).selected = selected;
    }
    announce({}, selected ? "Selected simulated audio inputs"
                          : "Deselected simulated audio inputs");
    return true;
}

std::vector<std::string> Registry::selectedIds() const {
    std::vector<std::string> result;
    for (const auto& [id, entry] : entries_) {
        if (entry.selected) {
            result.push_back(id);
        }
    }
    return result;
}

bool Registry::setEnabledMany(const std::vector<std::string>& ids,
                              bool enabled) {
    if (!containsAll(ids)) {
        return false;
    }
    for (const std::string& id : ids) {
        Entry& entry = entries_.at(id);
        entry.enabled = enabled;
        if (!enabled) {
            entry.capturing = false;
            entry.reading = AnalysisReading{};
        }
    }
    announce({}, enabled ? "Enabled simulated audio inputs"
                         : "Disabled simulated audio inputs");
    return true;
}

bool Registry::setMutedMany(const std::vector<std::string>& ids, bool muted) {
    if (!containsAll(ids)) {
        return false;
    }
    for (const std::string& id : ids) {
        Entry& entry = entries_.at(id);
        entry.muted = muted;
        if (muted) {
            entry.reading = AnalysisReading{};
        }
    }
    announce({}, muted ? "Muted simulated audio inputs"
                       : "Unmuted simulated audio inputs");
    return true;
}

bool Registry::setCapturingMany(const std::vector<std::string>& ids,
                                bool capturing) {
    if (!containsAll(ids)) {
        return false;
    }
    if (capturing) {
        for (const std::string& id : ids) {
            const Entry& entry = entries_.at(id);
            if (!entry.spec.available || !entry.enabled) {
                return false;
            }
        }
    }
    for (const std::string& id : ids) {
        Entry& entry = entries_.at(id);
        entry.capturing = capturing;
        if (!capturing) {
            entry.reading = AnalysisReading{};
        }
    }
    announce({}, capturing ? "Started simulated audio capture"
                           : "Stopped simulated audio capture");
    return true;
}

bool Registry::applyProfileMany(const std::vector<std::string>& ids,
                                const Profile& profile) {
    if (!containsAll(ids) || !validProfile(profile)) {
        return false;
    }
    for (const std::string& id : ids) {
        entries_.at(id).profile = profile;
    }
    announce({}, "Applied analysis profile to simulated audio inputs");
    return true;
}

bool Registry::setSimulatedAnalysis(const std::string& id,
                                   const AnalysisReading& reading) {
    const auto found = entries_.find(id);
    if (found == entries_.end() || !found->second.spec.available ||
        !found->second.enabled || !found->second.capturing ||
        found->second.muted || reading.peakMilliDb < -120000 ||
        reading.peakMilliDb > 0 || reading.rmsMilliDb < -120000 ||
        reading.rmsMilliDb > reading.peakMilliDb) {
        return false;
    }
    found->second.reading = reading;
    return true;
}

std::vector<AccessibilityNode> Registry::accessibilitySnapshot() const {
    std::vector<AccessibilityNode> result;
    result.reserve(entries_.size());
    for (const auto& [id, entry] : entries_) {
        const InputView input = makeView(entry);
        AccessibilityNode node;
        node.id = id;
        node.label = input.name;
        node.state = stateFor(input);
        node.actions = {"select", "remove"};
        node.actions.push_back(input.selected ? "deselect" : "select");
        node.actions.push_back(input.enabled ? "disable" : "enable");
        node.actions.push_back(input.muted ? "unmute" : "mute");
        if (input.capturing) {
            node.actions.push_back("stop");
        } else if (input.available && input.enabled) {
            node.actions.push_back("start");
        }
        result.push_back(std::move(node));
    }
    return result;
}

bool Registry::performAccessibleAction(const std::string& id,
                                       const std::string& action) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) {
        return false;
    }

    const Entry& entry = found->second;
    if (action == "select" || action == "deselect") {
        return selectMany({id}, action == "select");
    }
    if (action == "enable" || action == "disable") {
        return setEnabledMany({id}, action == "enable");
    }
    if (action == "mute" || action == "unmute") {
        return setMutedMany({id}, action == "mute");
    }
    if (action == "start" || action == "stop") {
        return setCapturingMany({id}, action == "start");
    }
    if (action == "remove") {
        return removeInput(id);
    }
    static_cast<void>(entry);
    return false;
}

std::vector<AccessibilityAnnouncement> Registry::takeAnnouncements() {
    std::vector<AccessibilityAnnouncement> result;
    result.swap(announcements_);
    return result;
}

bool Registry::containsAll(const std::vector<std::string>& ids) const {
    if (ids.empty()) {
        return false;
    }
    for (const std::string& id : ids) {
        if (entries_.find(id) == entries_.end()) {
            return false;
        }
    }
    return true;
}

InputView Registry::makeView(const Entry& entry) {
    InputView result;
    result.id = entry.spec.id;
    result.name = entry.spec.name;
    result.channels = entry.spec.channels;
    result.sampleRate = entry.spec.sampleRate;
    result.available = entry.spec.available;
    result.enabled = entry.enabled;
    result.muted = entry.muted;
    result.capturing = entry.capturing;
    result.selected = entry.selected;
    result.profile = entry.profile;
    result.reading = entry.reading;
    return result;
}

void Registry::announce(const std::string& id, const std::string& message) {
    announcements_.push_back({id, message});
}

std::string encodeProfile(const Profile& profile) {
    if (!validProfile(profile)) {
        return {};
    }
    return "AUDINTER/1|" + hexEncode(profile.name) + "|" +
           std::to_string(profile.thresholdMilliDb) + "|" +
           std::to_string(profile.attackMs) + "|" +
           std::to_string(profile.releaseMs) + "|" +
           std::to_string(profile.holdMs);
}

bool decodeProfile(const std::string& encoded, Profile& profile) {
    std::string_view fields[6];
    std::size_t fieldIndex = 0;
    std::size_t start = 0;

    while (true) {
        const std::size_t separator = encoded.find('|', start);
        if (fieldIndex >= 6U) {
            return false;
        }
        fields[fieldIndex++] = std::string_view(encoded).substr(
            start, separator == std::string::npos ? separator : separator - start);
        if (separator == std::string::npos) {
            break;
        }
        start = separator + 1U;
    }

    if (fieldIndex != 6U || fields[0] != "AUDINTER/1") {
        return false;
    }

    Profile decoded;
    std::int32_t threshold = 0;
    std::uint32_t attack = 0;
    std::uint32_t release = 0;
    std::uint32_t hold = 0;
    if (!hexDecode(fields[1], decoded.name) ||
        !parseInteger(fields[2], threshold) ||
        !parseInteger(fields[3], attack) ||
        !parseInteger(fields[4], release) ||
        !parseInteger(fields[5], hold)) {
        return false;
    }

    decoded.thresholdMilliDb = threshold;
    decoded.attackMs = attack;
    decoded.releaseMs = release;
    decoded.holdMs = hold;
    if (!validProfile(decoded)) {
        return false;
    }
    profile = std::move(decoded);
    return true;
}

} // namespace lumen::audinter
