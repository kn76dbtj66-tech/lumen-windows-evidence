#include "lumen/engine/executor_output.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace lumen::engine {
namespace {

std::string upper(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) {
                       return static_cast<char>(std::toupper(c));
                   });
    return text;
}

bool containsAny(const std::string& value,
                 std::initializer_list<const char*> tokens) {
    for (const char* token : tokens) {
        if (value.find(token) != std::string::npos) {
            return true;
        }
    }
    return false;
}

playback2::AttrClass classify(const std::string& attribute) {
    const std::string name = upper(attribute);
    if (name == "DIMMER") {
        return playback2::AttrClass::Intensity;
    }
    if (containsAny(name, {"PAN", "TILT"})) {
        return playback2::AttrClass::Position;
    }
    if (containsAny(name, {"RED", "GREEN", "BLUE", "WHITE", "AMBER",
                           "UV", "CYAN", "MAGENTA", "YELLOW", "COLOR"})) {
        return playback2::AttrClass::Color;
    }
    if (containsAny(name, {"SHUTTER", "STROBE", "GOBO", "PRISM", "FOCUS",
                           "ZOOM", "IRIS", "FROST"})) {
        return playback2::AttrClass::Beam;
    }
    return playback2::AttrClass::Other;
}

const char* className(playback2::AttrClass cls) {
    switch (cls) {
    case playback2::AttrClass::Intensity:
        return "Intensity";
    case playback2::AttrClass::Position:
        return "Position";
    case playback2::AttrClass::Color:
        return "Color";
    case playback2::AttrClass::Beam:
        return "Beam";
    case playback2::AttrClass::Other:
        return "Other";
    }
    return "Other";
}

double normalized(double value) {
    if (!std::isfinite(value)) {
        return 0.0;
    }
    return std::clamp(value, 0.0, 1.0);
}

void writeEncoded(std::array<std::uint8_t, 512>& universe,
                  int channel, int bits, double value) {
    if (channel < 1 || bits < 1 || bits > 32) {
        return;
    }

    const int byteWidth = (bits + 7) / 8;
    if (byteWidth < 1 || byteWidth > 4 ||
        channel + byteWidth - 1 > static_cast<int>(universe.size())) {
        return;
    }

    const std::uint64_t maxValue =
        bits == 32 ? std::numeric_limits<std::uint32_t>::max()
                   : ((std::uint64_t{1} << bits) - 1);
    const double bounded = normalized(value);
    const auto encoded = static_cast<std::uint64_t>(
        std::llround(bounded * static_cast<double>(maxValue)));

    for (int i = 0; i < byteWidth; ++i) {
        const int shift = (byteWidth - i - 1) * 8;
        universe[static_cast<std::size_t>(channel - 1 + i)] =
            static_cast<std::uint8_t>((encoded >> shift) & 0xffU);
    }
}

} // namespace

std::uint8_t ExecutorOutput::OutputFrame::channel(int universe,
                                                   int ch1to512) const {
    if (ch1to512 < 1 || ch1to512 > 512) {
        return 0;
    }
    const auto found = effective.find(universe);
    if (found == effective.end()) {
        return 0;
    }
    return found->second[static_cast<std::size_t>(ch1to512 - 1)];
}

std::uint8_t ExecutorOutput::OutputFrame::requestedChannel(
    int universe, int ch1to512) const {
    if (ch1to512 < 1 || ch1to512 > 512) {
        return 0;
    }
    const auto found = requested.find(universe);
    if (found == requested.end()) {
        return 0;
    }
    return found->second[static_cast<std::size_t>(ch1to512 - 1)];
}

int ExecutorOutput::OutputFrame::activeChannels() const {
    int count = 0;
    for (const auto& [universe, channels] : effective) {
        (void)universe;
        count += static_cast<int>(
            std::count_if(channels.begin(), channels.end(),
                          [](std::uint8_t value) { return value != 0; }));
    }
    return count;
}

bool ExecutorOutput::slotIdentity(std::size_t index,
                                  SlotIdentity& out) const {
    if (index >= slots_.size()) {
        return false;
    }
    const Slot& slot = slots_[index];
    out.fixtureId = slot.fixtureId;
    out.attribute = slot.attribute;
    out.cls = slot.cls;
    return true;
}

std::size_t ExecutorOutput::executorCount() const {
    return playback_.diagnostics(0.0).executors;
}

std::size_t ExecutorOutput::activeExecutorCount(double now) const {
    std::size_t count = 0;
    for (const playback2::ExecutorView& view : playback_.views(now)) {
        if (view.state != playback2::ExecState::Off) {
            ++count;
        }
    }
    return count;
}

std::size_t ExecutorOutput::evaluateExecutorLayer(
    double now, std::span<double> values, std::span<char> present) {
    if (values.size() != slots_.size() || present.size() != slots_.size()) {
        std::fill(values.begin(), values.end(), 0.0);
        std::fill(present.begin(), present.end(), char{0});
        return 0;
    }

    std::fill(values.begin(), values.end(), 0.0);
    std::fill(present.begin(), present.end(), char{0});

    playback_.setGrandMaster(1.0);
    playback_.setBlackout(false, now);
    const playback2::ValueMap playbackValues = playback_.evaluate(now);

    std::size_t count = 0;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        const Slot& slot = slots_[i];
        const playback2::ParamId param =
            static_cast<playback2::ParamId>(i + 1);
        const auto playbackValue = playbackValues.find(param);
        if (playbackValue == playbackValues.end()) {
            continue;
        }

        double value = normalized(playbackValue->second.value);
        if (slot.masterScaled) {
            value *= intensityGroupFactor(slot.fixtureId);
        } else if (slot.cls == playback2::AttrClass::Position) {
            value = 0.5 + (value - 0.5) *
                                positionGroupFactor(slot.fixtureId);
        }
        values[i] = normalized(value);
        present[i] = 1;
        ++count;
    }
    return count;
}

int ExecutorOutput::findSlotIndex(int fixtureId,
                                  const std::string& attribute) const {
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        if (slots_[i].fixtureId == fixtureId &&
            slots_[i].attribute == attribute) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

playback2::Status ExecutorOutput::rebuild() {
    std::map<std::pair<int, std::string>, double> preservedProgrammer;
    std::map<playback2::ParamId, std::pair<int, std::string>> oldSlotIdentities;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        const Slot& oldSlot = slots_[i];
        const playback2::ParamId param =
            static_cast<playback2::ParamId>(i + 1);
        oldSlotIdentities[param] =
            {oldSlot.fixtureId, oldSlot.attribute};
        const auto programmerValue = programmer_.find(param);
        if (programmerValue != programmer_.end()) {
            preservedProgrammer[{oldSlot.fixtureId, oldSlot.attribute}] =
                programmerValue->second;
        }
    }

    std::vector<Slot> rebuilt;
    for (const core::FixtureInstance& fixture : patch_.fixtures()) {
        const core::FixtureProfile* profile = patch_.profile(fixture.profileId);
        if (!profile) {
            return playback2::Status::fail(
                "fixture " + std::to_string(fixture.id) +
                " references unknown profile '" + fixture.profileId + "'");
        }

        const core::FixtureMode* mode = profile->findMode(fixture.modeName);
        if (!mode) {
            return playback2::Status::fail(
                "fixture " + std::to_string(fixture.id) +
                " references unknown mode '" + fixture.modeName + "'");
        }

        bool hasDimmer = false;
        for (const core::ChannelDef& channel : mode->channels) {
            hasDimmer = hasDimmer || upper(channel.attribute) == "DIMMER";
        }

        for (const core::ChannelDef& channelDef : mode->channels) {
            const int offset = mode->attributeOffset(channelDef.attribute);
            const int byteWidth = channelDef.byteWidth();
            const int startChannel = fixture.address + offset;
            if (offset < 0 || channelDef.bits < 1 || channelDef.bits > 32 ||
                byteWidth < 1 || byteWidth > 4 || startChannel < 1 ||
                startChannel + byteWidth - 1 > 512) {
                return playback2::Status::fail(
                    "fixture " + std::to_string(fixture.id) +
                    " has an invalid channel definition for '" +
                    channelDef.attribute + "'");
            }

            const playback2::AttrClass cls = classify(channelDef.attribute);
            const bool masterScaled =
                (upper(channelDef.attribute) == "DIMMER" && hasDimmer) ||
                (!hasDimmer && cls == playback2::AttrClass::Color);
            rebuilt.push_back(Slot{fixture.id, channelDef.attribute, cls,
                                   fixture.universe, startChannel,
                                   channelDef.bits, channelDef.defaultValue,
                                   masterScaled});
        }
    }

    std::map<std::pair<int, std::string>, playback2::ParamId> newParams;
    for (std::size_t i = 0; i < rebuilt.size(); ++i) {
        const Slot& slot = rebuilt[i];
        newParams[{slot.fixtureId, slot.attribute}] =
            static_cast<playback2::ParamId>(i + 1);
    }

    std::map<playback2::ParamId, playback2::ParamId> remappedParams;
    for (const auto& [oldParam, identity] : oldSlotIdentities) {
        const auto newParam = newParams.find(identity);
        if (newParam != newParams.end()) {
            remappedParams[oldParam] = newParam->second;
        }
    }

    slots_ = std::move(rebuilt);
    playback_.remapParams(remappedParams);

    programmer_.clear();
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        const Slot& slot = slots_[i];
        const auto found =
            preservedProgrammer.find({slot.fixtureId, slot.attribute});
        if (found != preservedProgrammer.end()) {
            programmer_[static_cast<playback2::ParamId>(i + 1)] = found->second;
        }
    }
    return playback2::Status::success();
}

playback2::Status ExecutorOutput::makeValues(
    const std::vector<AttrValue>& values, playback2::ValueMap& out) const {
    playback2::ValueMap converted;
    for (const AttrValue& value : values) {
        if (!std::isfinite(value.value) || value.value < 0.0 ||
            value.value > 1.0) {
            return playback2::Status::fail(
                "value for fixture " + std::to_string(value.fixtureId) +
                " attribute '" + value.attribute + "' must be in 0..1");
        }

        const int index = findSlotIndex(value.fixtureId, value.attribute);
        if (index < 0) {
            return playback2::Status::fail(
                "unknown fixture/attribute: fixture " +
                std::to_string(value.fixtureId) + " attribute '" +
                value.attribute + "'");
        }

        converted[static_cast<playback2::ParamId>(index + 1)] =
            playback2::ParamValue{value.value, slots_[static_cast<std::size_t>(index)].cls};
    }
    out = std::move(converted);
    return playback2::Status::success();
}

playback2::Status ExecutorOutput::storeCue(
    int sequenceId, double cueNumber, std::string name,
    const std::vector<AttrValue>& values, double fadeIn) {
    playback2::CueTiming timing{};
    timing.fadeIn = fadeIn;
    return storeCue(sequenceId, cueNumber, std::move(name), values,
                    std::move(timing));
}

playback2::Status ExecutorOutput::storeCue(
    int sequenceId, double cueNumber, std::string name,
    const std::vector<AttrValue>& values, playback2::CueTiming timing) {
    playback2::ValueMap converted;
    const playback2::Status mapped = makeValues(values, converted);
    if (!mapped.ok) {
        return mapped;
    }

    playback2::Cue cue{};
    cue.number = cueNumber;
    cue.name = std::move(name);
    cue.values = std::move(converted);
    cue.timing = std::move(timing);

    // First try the existing sequence, which also supports sequences created
    // directly through the playback accessor.
    const playback2::Status firstTry = playback_.addCue(sequenceId, cue);
    if (firstTry.ok) {
        return firstTry;
    }

    playback2::Sequence sequence{};
    sequence.id = sequenceId;
    sequence.name = "Sequence " + std::to_string(sequenceId);
    sequence.tracking = true;
    const playback2::Status created = playback_.addSequence(std::move(sequence));
    if (!created.ok) {
        return firstTry;
    }
    return playback_.addCue(sequenceId, std::move(cue));
}

playback2::Status ExecutorOutput::assignExecutor(
    int page, int slot, int sequenceId, std::string name, int priority) {
    playback2::ExecutorConfig config{};
    config.id = playback2::ExecId{page, slot};
    config.name = std::move(name);
    config.sequenceId = sequenceId;
    config.priority = priority;
    return playback_.assign(std::move(config));
}

playback2::Status ExecutorOutput::assignExecutorConfig(
    playback2::ExecutorConfig config) {
    return playback_.assign(std::move(config));
}

std::vector<playback2::ExecutorView> ExecutorOutput::executorViews(
    double now) const {
    return playback_.views(now);
}

std::optional<playback2::ExecutorView> ExecutorOutput::executorView(
    int page, int slot, double now) const {
    return playback_.view(playback2::ExecId{page, slot}, now);
}

playback2::Status ExecutorOutput::setProgrammer(
    int fixtureId, const std::string& attribute, double v01) {
    if (!std::isfinite(v01) || v01 < 0.0 || v01 > 1.0) {
        return playback2::Status::fail("programmer value must be in 0..1");
    }
    const int index = findSlotIndex(fixtureId, attribute);
    if (index < 0) {
        return playback2::Status::fail("unknown fixture/attribute");
    }
    programmer_[static_cast<playback2::ParamId>(index + 1)] = v01;
    return playback2::Status::success();
}

playback2::Status ExecutorOutput::releaseProgrammer(
    int fixtureId, const std::string& attribute) {
    const int index = findSlotIndex(fixtureId, attribute);
    if (index < 0) {
        return playback2::Status::fail("unknown fixture/attribute");
    }
    programmer_.erase(static_cast<playback2::ParamId>(index + 1));
    return playback2::Status::success();
}

void ExecutorOutput::clearProgrammer() {
    programmer_.clear();
}

std::size_t ExecutorOutput::programmerCount() const {
    return programmer_.size();
}

playback2::Status ExecutorOutput::storeProgrammerAsCue(
    int sequenceId, double cueNumber, std::string name, double fadeIn) {
    if (programmer_.empty()) {
        return playback2::Status::fail("programmer is empty");
    }

    std::vector<AttrValue> values;
    values.reserve(programmer_.size());
    for (const auto& [param, value] : programmer_) {
        if (param < 1 || static_cast<std::size_t>(param) > slots_.size()) {
            return playback2::Status::fail("programmer contains a stale slot");
        }
        const Slot& slot = slots_[static_cast<std::size_t>(param - 1)];
        if (!patch_.fixture(slot.fixtureId)) {
            return playback2::Status::fail(
                "programmer references an unpatched fixture");
        }
        values.push_back(AttrValue{slot.fixtureId, slot.attribute, value});
    }
    return storeCue(sequenceId, cueNumber, std::move(name), values, fadeIn);
}

void ExecutorOutput::setGrandMaster(double v01) {
    grandMaster_ = normalized(v01);
}

double ExecutorOutput::grandMaster() const {
    return grandMaster_;
}

double ExecutorOutput::blackoutLevel(double now) const {
    const double target = blackoutTarget_ ? 1.0 : 0.0;
    if (blackoutFadeSeconds_ <= 0.0) {
        return target;
    }
    if (!std::isfinite(now)) {
        now = blackoutStartTime_;
    }
    const double progress =
        std::clamp((now - blackoutStartTime_) / blackoutFadeSeconds_, 0.0, 1.0);
    return blackoutStartLevel_ +
           (target - blackoutStartLevel_) * progress;
}

void ExecutorOutput::setBlackout(bool enabled, double now,
                                  double fadeSeconds) {
    blackoutStartLevel_ = blackoutLevel(now);
    blackoutTarget_ = enabled;
    blackoutStartTime_ = std::isfinite(now) ? now : 0.0;
    blackoutFadeSeconds_ =
        std::isfinite(fadeSeconds) ? std::max(0.0, fadeSeconds) : 0.0;
    if (blackoutFadeSeconds_ == 0.0) {
        blackoutStartLevel_ = enabled ? 1.0 : 0.0;
    }
}

bool ExecutorOutput::blackout() const {
    return blackoutTarget_;
}

playback2::Status ExecutorOutput::setGroupMaster(int groupId, double v01) {
    if (!patch_.group(groupId)) {
        return playback2::Status::fail("unknown group " +
                                       std::to_string(groupId));
    }
    if (!std::isfinite(v01) || v01 < 0.0 || v01 > 1.0) {
        return playback2::Status::fail("group master must be in 0..1");
    }
    groupMasters_[groupId] = v01;
    return playback2::Status::success();
}

playback2::Status ExecutorOutput::setGroupPositionMaster(int groupId,
                                                          double v01) {
    if (!patch_.group(groupId)) {
        return playback2::Status::fail("unknown group " +
                                       std::to_string(groupId));
    }
    if (!std::isfinite(v01) || v01 < 0.0 || v01 > 1.0) {
        return playback2::Status::fail("group position master must be in 0..1");
    }
    groupPositionMasters_[groupId] = v01;
    return playback2::Status::success();
}

double ExecutorOutput::groupMaster(int groupId) const {
    if (!patch_.group(groupId)) {
        return 1.0;
    }
    const auto found = groupMasters_.find(groupId);
    return found == groupMasters_.end() ? 1.0 : found->second;
}

double ExecutorOutput::groupPositionMaster(int groupId) const {
    if (!patch_.group(groupId)) {
        return 1.0;
    }
    const auto found = groupPositionMasters_.find(groupId);
    return found == groupPositionMasters_.end() ? 1.0 : found->second;
}

double ExecutorOutput::intensityGroupFactor(int fixtureId) const {
    double factor = 1.0;
    for (const core::Group& group : patch_.groups()) {
        if (std::find(group.fixtureIds.begin(), group.fixtureIds.end(),
                      fixtureId) != group.fixtureIds.end()) {
            factor = std::min(factor, groupMaster(group.id));
        }
    }
    return factor;
}

double ExecutorOutput::positionGroupFactor(int fixtureId) const {
    double factor = 1.0;
    for (const core::Group& group : patch_.groups()) {
        if (std::find(group.fixtureIds.begin(), group.fixtureIds.end(),
                      fixtureId) != group.fixtureIds.end()) {
            factor = std::min(factor, groupPositionMaster(group.id));
        }
    }
    return factor;
}

void ExecutorOutput::computeValues(double now,
                                   std::vector<double>& requested01,
                                   std::vector<double>& effective01) {
    requested01.resize(slots_.size());
    effective01.resize(slots_.size());
    const playback2::ValueMap playbackValues = playback_.evaluate(now);
    const double blackoutScale = 1.0 - blackoutLevel(now);

    for (std::size_t i = 0; i < slots_.size(); ++i) {
        const Slot& slot = slots_[i];
        const playback2::ParamId param =
            static_cast<playback2::ParamId>(i + 1);

        double value = slot.defaultValue;
        const auto playbackValue = playbackValues.find(param);
        if (playbackValue != playbackValues.end()) {
            value = playbackValue->second.value;
        }
        const auto programmerValue = programmer_.find(param);
        if (programmerValue != programmer_.end()) {
            value = programmerValue->second;
        }

        value = normalized(value);
        requested01[i] = value;
        double effective = value;
        if (slot.masterScaled) {
            effective *= intensityGroupFactor(slot.fixtureId);
            effective *= grandMaster_;
            effective *= blackoutScale;
        } else if (slot.cls == playback2::AttrClass::Position) {
            effective = 0.5 + (value - 0.5) *
                                   positionGroupFactor(slot.fixtureId);
        }
        effective01[i] = normalized(effective);
    }
}

ExecutorOutput::OutputFrame ExecutorOutput::render(double now) {
    OutputFrame frame;
    frame.time = now;

    for (const core::FixtureInstance& fixture : patch_.fixtures()) {
        frame.requested.try_emplace(fixture.universe,
                                    std::array<std::uint8_t, 512>{});
        frame.effective.try_emplace(fixture.universe,
                                    std::array<std::uint8_t, 512>{});
    }

    std::vector<double> requested01;
    std::vector<double> effective01;
    computeValues(now, requested01, effective01);

    for (std::size_t i = 0; i < slots_.size(); ++i) {
        const Slot& slot = slots_[i];
        auto requested = frame.requested.find(slot.universe);
        auto effective = frame.effective.find(slot.universe);
        if (requested == frame.requested.end() ||
            effective == frame.effective.end()) {
            continue;
        }
        writeEncoded(requested->second, slot.channel, slot.bits, requested01[i]);
        writeEncoded(effective->second, slot.channel, slot.bits, effective01[i]);
    }
    return frame;
}

double ExecutorOutput::slotValue01(int fixtureId,
                                   const std::string& attribute, double now,
                                   bool effective) {
    const int index = findSlotIndex(fixtureId, attribute);
    if (index < 0) {
        return -1.0;
    }
    std::vector<double> requested01;
    std::vector<double> effective01;
    computeValues(now, requested01, effective01);
    const std::size_t slot = static_cast<std::size_t>(index);
    return effective ? effective01[slot] : requested01[slot];
}

std::string ExecutorOutput::explain(int fixtureId,
                                    const std::string& attribute,
                                    double now) const {
    const int index = findSlotIndex(fixtureId, attribute);
    if (index < 0) {
        return "unknown fixture/attribute";
    }

    const Slot& slot = slots_[static_cast<std::size_t>(index)];
    const playback2::Explanation explanation =
        playback_.explain(static_cast<playback2::ParamId>(index + 1), now);

    std::ostringstream text;
    text << "U" << slot.universe << " channel " << slot.channel
         << " bits " << slot.bits << " class " << className(slot.cls)
         << "; playback: " << explanation.reason;
    if (explanation.winner) {
        text << "; winner page " << explanation.winner->page
             << " slot " << explanation.winner->slot;
    }
    if (programmer_.find(static_cast<playback2::ParamId>(index + 1)) !=
        programmer_.end()) {
        text << "; programmer override";
    }
    text << "; group intensity factor "
         << intensityGroupFactor(fixtureId)
         << "; group position factor " << positionGroupFactor(fixtureId)
         << "; grand master " << grandMaster_ << "; blackout "
         << blackoutLevel(now);
    return text.str();
}

std::size_t ExecutorOutput::slotCount() const {
    return slots_.size();
}

std::size_t ExecutorOutput::universeCount() const {
    std::set<int> universes;
    for (const core::FixtureInstance& fixture : patch_.fixtures()) {
        universes.insert(fixture.universe);
    }
    return universes.size();
}

std::vector<std::string> ExecutorOutput::validate() const {
    std::vector<std::string> errors;
    const std::vector<core::FixtureInstance> fixtures = patch_.fixtures();

    for (const core::FixtureInstance& fixture : fixtures) {
        if (!patch_.profile(fixture.profileId)) {
            errors.push_back("fixture " + std::to_string(fixture.id) +
                             " has unknown profile '" + fixture.profileId + "'");
            continue;
        }
        const core::FixtureProfile* profile = patch_.profile(fixture.profileId);
        const core::FixtureMode* mode = profile->findMode(fixture.modeName);
        if (!mode) {
            errors.push_back("fixture " + std::to_string(fixture.id) +
                             " has unknown mode '" + fixture.modeName + "'");
            continue;
        }
        if (fixture.universe < 1) {
            errors.push_back("fixture " + std::to_string(fixture.id) +
                             " has invalid universe");
        }
        if (fixture.address < 1 || fixture.address > 512 ||
            mode->footprint() < 0 ||
            fixture.address + mode->footprint() - 1 > 512) {
            errors.push_back("fixture " + std::to_string(fixture.id) +
                             " exceeds universe channel bounds");
        }
    }

    for (const core::Group& group : patch_.groups()) {
        for (int fixtureId : group.fixtureIds) {
            if (!patch_.fixture(fixtureId)) {
                errors.push_back("group " + std::to_string(group.id) +
                                 " references unknown fixture " +
                                 std::to_string(fixtureId));
            }
        }
    }

    std::map<std::pair<int, int>, playback2::ParamId> occupied;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        const Slot& slot = slots_[i];
        if (!patch_.fixture(slot.fixtureId)) {
            errors.push_back("slot references unpatched fixture " +
                             std::to_string(slot.fixtureId));
        }
        const int byteWidth = (slot.bits + 7) / 8;
        if (slot.channel < 1 || byteWidth < 1 || byteWidth > 4 ||
            slot.channel + byteWidth - 1 > 512) {
            errors.push_back("invalid slot bounds for fixture " +
                             std::to_string(slot.fixtureId) + " attribute '" +
                             slot.attribute + "'");
            continue;
        }
        for (int offset = 0; offset < byteWidth; ++offset) {
            const auto key = std::make_pair(slot.universe, slot.channel + offset);
            const auto [found, inserted] = occupied.emplace(
                key, static_cast<playback2::ParamId>(i + 1));
            if (!inserted) {
                errors.push_back("overlapping slots at universe " +
                                 std::to_string(slot.universe) + " channel " +
                                 std::to_string(slot.channel + offset));
                (void)found;
            }
        }
    }

    for (const auto& [param, value] : programmer_) {
        (void)value;
        if (param < 1 || static_cast<std::size_t>(param) > slots_.size()) {
            errors.push_back("programmer contains a stale slot");
        } else if (!patch_.fixture(
                       slots_[static_cast<std::size_t>(param - 1)].fixtureId)) {
            errors.push_back("programmer references an unpatched fixture " +
                             std::to_string(
                                 slots_[static_cast<std::size_t>(param - 1)]
                                     .fixtureId));
        }
    }
    return errors;
}

namespace {

// Percent-encode anything outside [A-Za-z0-9_.-] so attribute names
// survive the whitespace-delimited state format byte-exactly.
std::string escAttr(const std::string& s) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        const bool plain = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                           (c >= '0' && c <= '9') || c == '_' || c == '.' ||
                           c == '-';
        if (plain) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out.empty() ? std::string("%00") : out;
}

bool unescAttr(const std::string& s, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') {
            out.push_back(s[i]);
            continue;
        }
        if (i + 2 >= s.size()) return false;
        auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        const int hi = nibble(s[i + 1]), lo = nibble(s[i + 2]);
        if (hi < 0 || lo < 0) return false;
        const char c = static_cast<char>((hi << 4) | lo);
        if (c != '\0') out.push_back(c);
        i += 2;
    }
    return true;
}

std::string fmtNum(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}

} // namespace

std::string ExecutorOutput::serializeState() const {
    std::ostringstream out;
    out << "LUMEN-EXECSTATE 1\n";
    for (const auto& [groupId, value] : groupMasters_)
        out << "groupmaster " << groupId << ' ' << fmtNum(value) << "\n";
    for (const auto& [groupId, value] : groupPositionMasters_)
        out << "groupposmaster " << groupId << ' ' << fmtNum(value) << "\n";
    // Playback text, with cue "value" lines translated from slot-index
    // ParamIds to fixture/attribute identity (see header note).
    std::istringstream lines(playback_.serialize());
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream in(line);
        std::string tag;
        in >> tag;
        if (tag != "value") {
            out << line << "\n";
            continue;
        }
        int seqId = 0, cls = 0;
        double cueNumber = 0.0, value = 0.0;
        playback2::ParamId param = 0;
        if (!(in >> seqId >> cueNumber >> param >> cls >> value)) continue;
        if (param < 1 || static_cast<std::size_t>(param) > slots_.size())
            continue;  // stale param: never write an unresolvable value
        const Slot& slot = slots_[static_cast<std::size_t>(param - 1)];
        out << "ivalue " << seqId << ' ' << fmtNum(cueNumber) << ' '
            << slot.fixtureId << ' ' << escAttr(slot.attribute) << ' ' << cls
            << ' ' << fmtNum(value) << "\n";
    }
    out << "execstate-end\n";
    return out.str();
}

playback2::Status ExecutorOutput::deserializeState(const std::string& text,
                                                   int* droppedValues) {
    if (droppedValues) *droppedValues = 0;
    std::map<int, double> newGroupMasters, newGroupPosMasters;
    std::ostringstream playbackText;
    std::istringstream lines(text);
    std::string line;
    int lineNo = 0, dropped = 0;
    bool header = false, ended = false, playbackEnded = false;
    auto fail = [&](const std::string& what) {
        return playback2::Status::fail("execstate line " +
                                       std::to_string(lineNo) + ": " + what);
    };
    while (std::getline(lines, line)) {
        ++lineNo;
        if (line.empty()) continue;
        std::istringstream in(line);
        std::string tag;
        in >> tag;
        if (!header) {
            int version = 0;
            if (tag != "LUMEN-EXECSTATE" || !(in >> version) || version != 1)
                return fail("expected 'LUMEN-EXECSTATE 1'");
            header = true;
            continue;
        }
        if (tag == "execstate-end") { ended = true; break; }
        if (playbackEnded)
            return fail("content after playback 'end'");
        if (tag == "end") playbackEnded = true;
        if (tag == "groupmaster" || tag == "groupposmaster") {
            int groupId = 0;
            double value = 0.0;
            if (!(in >> groupId >> value) || !std::isfinite(value))
                return fail("bad " + tag);
            if (!patch_.group(groupId)) { ++dropped; continue; }
            (tag == "groupmaster" ? newGroupMasters : newGroupPosMasters)
                [groupId] = normalized(value);
        } else if (tag == "ivalue") {
            int seqId = 0, fixtureId = 0, cls = 0;
            double cueNumber = 0.0, value = 0.0;
            std::string attrEsc, attribute;
            if (!(in >> seqId >> cueNumber >> fixtureId >> attrEsc >> cls >>
                  value) ||
                !unescAttr(attrEsc, attribute))
                return fail("bad ivalue");
            const int index = findSlotIndex(fixtureId, attribute);
            if (index < 0) { ++dropped; continue; }
            playbackText << "value " << seqId << ' ' << fmtNum(cueNumber)
                         << ' ' << (index + 1) << ' ' << cls << ' '
                         << fmtNum(value) << "\n";
        } else if (tag == "value") {
            return fail("raw slot-index values are not accepted; "
                        "expected identity values");
        } else {
            playbackText << line << "\n";
        }
    }
    if (!header) return playback2::Status::fail("empty executor state");
    if (!ended) return playback2::Status::fail("missing 'execstate-end'");
    // Playback deserialize is itself atomic (builds a temp engine).
    if (auto status = playback_.deserialize(playbackText.str()); !status)
        return status;
    groupMasters_ = std::move(newGroupMasters);
    groupPositionMasters_ = std::move(newGroupPosMasters);
    if (droppedValues) *droppedValues = dropped;
    return playback2::Status::success();
}

} // namespace lumen::engine
