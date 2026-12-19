#include "lumen/engine/executor_output.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define EO_CHECK(condition)                                                    \
    do {                                                                       \
        ++checks;                                                              \
        if (!(condition)) {                                                    \
            ++failures;                                                        \
            std::cerr << "executor_output check failed at line " << __LINE__   \
                      << ": " #condition << '\n';                              \
        }                                                                      \
    } while (false)

using lumen::engine::ExecutorOutput;
using lumen::playback2::ExecId;

std::vector<ExecutorOutput::AttrValue>
attrs(std::initializer_list<ExecutorOutput::AttrValue> values) {
    return {values};
}

void checkStatus(const lumen::playback2::Status& status) {
    EO_CHECK(status.ok);
    if (!status.ok) {
        std::cerr << "  " << status.error << '\n';
    }
}

struct Rig {
    ExecutorOutput output;

    Rig() {
        output.patch().addProfile(lumen::core::makeDimmerProfile());
        output.patch().addProfile(lumen::core::makeRgbwProfile());
        output.patch().addProfile(lumen::core::makeMovingHeadProfile());

        for (int id = 1; id <= 4; ++id) {
            lumen::core::FixtureInstance fixture{};
            fixture.id = id;
            fixture.name = "Dimmer " + std::to_string(id);
            fixture.profileId = "generic-dimmer";
            fixture.modeName = "1ch";
            fixture.universe = 1;
            fixture.address = id;
            EO_CHECK(output.patch().patch(std::move(fixture)).ok);
        }

        for (int i = 0; i < 2; ++i) {
            lumen::core::FixtureInstance fixture{};
            fixture.id = 11 + i;
            fixture.name = "Wash " + std::to_string(i + 1);
            fixture.profileId = "generic-rgbw";
            fixture.modeName = "5ch";
            fixture.universe = 1;
            fixture.address = 101 + i * 5;
            EO_CHECK(output.patch().patch(std::move(fixture)).ok);
        }

        for (int i = 0; i < 2; ++i) {
            lumen::core::FixtureInstance fixture{};
            fixture.id = 21 + i;
            fixture.name = "Spot " + std::to_string(i + 1);
            fixture.profileId = "generic-spot";
            fixture.modeName = "standard";
            fixture.universe = 2;
            fixture.address = 1 + i * 11;
            EO_CHECK(output.patch().patch(std::move(fixture)).ok);
        }

        output.patch().createGroup(1, "Front", {1, 2, 3, 4});
        output.patch().createGroup(2, "Washes", {11, 12});
        output.patch().createGroup(3, "Spots", {21, 22});

        checkStatus(output.rebuild());
        checkStatus(output.playback().addPage({1, "Main"}));
        checkStatus(output.playback().addPage({2, "Second"}));
    }
};

void assignAndStart(ExecutorOutput& output, int page, int slot, int sequenceId,
                    int priority, double now = 0.0) {
    checkStatus(output.assignExecutor(page, slot, sequenceId,
                                      "Executor " + std::to_string(slot),
                                      priority));
    checkStatus(output.playback().go(ExecId{page, slot}, now));
    checkStatus(output.playback().setFader(ExecId{page, slot}, 1.0, now));
}

void testDefaults() {
    Rig rig;
    const auto frame = rig.output.render(0.0);

    EO_CHECK(rig.output.slotCount() == 32);
    EO_CHECK(rig.output.universeCount() == 2);
    EO_CHECK(frame.requested.size() == 2);
    EO_CHECK(frame.effective.size() == 2);
    EO_CHECK(frame.requestedChannel(1, 1) == 0);
    EO_CHECK(frame.channel(1, 1) == 0);
    EO_CHECK(frame.requestedChannel(1, 101) == 0);
    EO_CHECK(frame.channel(1, 106) == 0);

    EO_CHECK(frame.channel(2, 1) == 0x80);
    EO_CHECK(frame.channel(2, 2) == 0x00);
    EO_CHECK(frame.channel(2, 3) == 0x80);
    EO_CHECK(frame.channel(2, 4) == 0x00);
    EO_CHECK(frame.channel(2, 6) == 0xff);
    EO_CHECK(frame.channel(2, 12) == 0x80);
    EO_CHECK(frame.channel(2, 13) == 0x00);
    EO_CHECK(frame.channel(2, 17) == 0xff);
    EO_CHECK(frame.activeChannels() > 0);
    EO_CHECK(rig.output.grandMaster() == 1.0);
    EO_CHECK(!rig.output.blackout());
}

void testHtpAndPriority() {
    Rig rig;
    checkStatus(rig.output.storeCue(1, 1.0, "Low", attrs({{1, "DIMMER", 0.25}}),
                                    0.0));
    checkStatus(rig.output.storeCue(2, 1.0, "High", attrs({{1, "DIMMER", 0.75}}),
                                    0.0));
    assignAndStart(rig.output, 1, 1, 1, 0);
    assignAndStart(rig.output, 1, 2, 2, 0);

    auto frame = rig.output.render(0.0);
    EO_CHECK(frame.requestedChannel(1, 1) == 191);
    EO_CHECK(frame.channel(1, 1) == 191);

    checkStatus(rig.output.storeCue(3, 1.0, "Lower priority",
                                    attrs({{1, "DIMMER", 1.0}}), 0.0));
    checkStatus(rig.output.storeCue(4, 1.0, "Priority hold",
                                    attrs({{1, "DIMMER", 0.0}}), 0.0));
    assignAndStart(rig.output, 1, 3, 3, 0);
    assignAndStart(rig.output, 1, 4, 4, 10);

    frame = rig.output.render(1.0);
    EO_CHECK(frame.requestedChannel(1, 1) == 0);
    EO_CHECK(frame.channel(1, 1) == 0);
    EO_CHECK(rig.output.slotValue01(1, "DIMMER", 1.0, false) == 0.0);

    lumen::playback2::ValueMap converted;
    checkStatus(rig.output.makeValues(attrs({{1, "DIMMER", 0.4}}), converted));
    EO_CHECK(converted.size() == 1);
    EO_CHECK(converted.begin()->second.cls ==
             lumen::playback2::AttrClass::Intensity);
}

void testLtpColor() {
    Rig rig;
    checkStatus(rig.output.storeCue(5, 1.0, "First color",
                                    attrs({{11, "RED", 0.2}}), 0.0));
    checkStatus(rig.output.storeCue(6, 1.0, "Second color",
                                    attrs({{11, "RED", 0.9}}), 0.0));
    assignAndStart(rig.output, 1, 1, 5, 0, 0.0);
    assignAndStart(rig.output, 1, 2, 6, 0, 1.0);

    const auto frame = rig.output.render(1.0);
    EO_CHECK(frame.requestedChannel(1, 102) == 230);
    EO_CHECK(frame.channel(1, 102) == 230);
    EO_CHECK(frame.channel(1, 101) == 0);
}

void testProgrammerAndPages() {
    Rig rig;
    checkStatus(rig.output.storeCue(10, 1.0, "Base",
                                    attrs({{1, "DIMMER", 0.25}}), 0.0));
    assignAndStart(rig.output, 1, 1, 10, 0);
    EO_CHECK(rig.output.render(0.0).channel(1, 1) == 64);

    checkStatus(rig.output.setProgrammer(1, "DIMMER", 0.9));
    EO_CHECK(rig.output.programmerCount() == 1);
    EO_CHECK(rig.output.render(0.1).channel(1, 1) == 230);
    checkStatus(rig.output.releaseProgrammer(1, "DIMMER"));
    EO_CHECK(rig.output.programmerCount() == 0);
    EO_CHECK(rig.output.render(0.2).channel(1, 1) == 64);

    checkStatus(rig.output.setProgrammer(11, "RED", 0.75));
    checkStatus(rig.output.storeProgrammerAsCue(11, 1.0, "Stored programmer",
                                                0.0));
    EO_CHECK(rig.output.programmerCount() == 1);
    rig.output.clearProgrammer();
    EO_CHECK(rig.output.programmerCount() == 0);
    assignAndStart(rig.output, 1, 2, 11, 0, 1.0);
    EO_CHECK(rig.output.render(1.0).channel(1, 102) == 191);

    checkStatus(rig.output.playback().setPage(
        2, 2.0, lumen::playback2::PageChangeMode::ReleaseNonFixed));
    const auto afterPageChange = rig.output.render(3.5);  // after 1s release fade
    EO_CHECK(afterPageChange.channel(1, 1) == 0);
    EO_CHECK(afterPageChange.channel(1, 102) == 0);

    const auto emptyStore =
        rig.output.storeProgrammerAsCue(99, 1.0, "Empty", 0.0);
    EO_CHECK(!emptyStore.ok);
}

void testMastersAndBlackout() {
    Rig rig;
    checkStatus(rig.output.storeCue(
        20, 1.0, "Masters",
        attrs({{1, "DIMMER", 0.8}, {2, "DIMMER", 0.6},
               {11, "DIMMER", 0.5}, {21, "PAN", 0.75}}),
        0.0));
    assignAndStart(rig.output, 1, 1, 20, 0);

    checkStatus(rig.output.setGroupMaster(1, 0.25));
    checkStatus(rig.output.setGroupPositionMaster(3, 0.5));
    EO_CHECK(std::abs(rig.output.groupMaster(1) - 0.25) < 1e-9);
    EO_CHECK(rig.output.groupMaster(2) == 1.0);
    EO_CHECK(rig.output.groupPositionMaster(3) == 0.5);
    EO_CHECK(!rig.output.setGroupMaster(99, 0.5).ok);
    EO_CHECK(!rig.output.setGroupPositionMaster(99, 0.5).ok);

    auto frame = rig.output.render(0.0);
    EO_CHECK(frame.requestedChannel(1, 1) == 204);
    EO_CHECK(frame.channel(1, 1) == 51);
    EO_CHECK(frame.channel(1, 2) == 38);
    EO_CHECK(frame.channel(1, 101) == 128);
    EO_CHECK(frame.requestedChannel(2, 1) == 0xbf);
    EO_CHECK(std::abs(rig.output.slotValue01(21, "PAN", 0.0, false) - 0.75) <
             1e-9);
    EO_CHECK(std::abs(rig.output.slotValue01(21, "PAN", 0.0, true) - 0.625) <
             1e-9);
    EO_CHECK(frame.channel(2, 1) == 0x9f);
    EO_CHECK(frame.channel(2, 2) == 0xff);

    rig.output.setGrandMaster(0.5);
    EO_CHECK(std::abs(rig.output.grandMaster() - 0.5) < 1e-9);
    EO_CHECK(rig.output.render(1.0).channel(1, 1) == 26);
    rig.output.setGrandMaster(1.5);
    EO_CHECK(rig.output.grandMaster() == 1.0);
    rig.output.setGrandMaster(1.0);

    rig.output.setBlackout(true, 10.0, 2.0);
    EO_CHECK(rig.output.blackout());
    frame = rig.output.render(11.0);
    EO_CHECK(frame.requestedChannel(1, 1) == 204);
    EO_CHECK(frame.channel(1, 1) == 26);
    EO_CHECK(rig.output.render(12.0).channel(1, 1) == 0);

    rig.output.setBlackout(false, 12.0, 2.0);
    EO_CHECK(!rig.output.blackout());
    EO_CHECK(rig.output.render(13.0).channel(1, 1) == 26);
    EO_CHECK(rig.output.render(14.0).channel(1, 1) == 51);
}

void testValidationEncodingAndExplain() {
    Rig rig;
    checkStatus(rig.output.storeCue(30, 1.0, "Quarter pan",
                                    attrs({{21, "PAN", 0.25}}), 0.0));
    assignAndStart(rig.output, 1, 1, 30, 0);
    const auto frame = rig.output.render(0.0);
    EO_CHECK(frame.channel(2, 1) == 0x40);
    EO_CHECK(frame.channel(2, 2) == 0x00);
    EO_CHECK(frame.requestedChannel(2, 1) == 0x40);
    EO_CHECK(frame.requestedChannel(2, 2) == 0x00);

    const std::string description = rig.output.explain(21, "PAN", 0.0);
    EO_CHECK(description.find("U2") != std::string::npos);
    EO_CHECK(description.find("channel 1") != std::string::npos);
    EO_CHECK(description.find("bits 16") != std::string::npos);
    EO_CHECK(description.find("Position") != std::string::npos);
    EO_CHECK(rig.output.explain(999, "PAN", 0.0) ==
             "unknown fixture/attribute");
    EO_CHECK(rig.output.validate().empty());

    const auto repeated = rig.output.render(0.0);
    EO_CHECK(frame.requested == repeated.requested);
    EO_CHECK(frame.effective == repeated.effective);
    EO_CHECK(frame.channel(2, 0) == 0);
    EO_CHECK(frame.channel(2, 513) == 0);
    EO_CHECK(rig.output.slotValue01(999, "PAN", 0.0) == -1.0);
}

void testVirtualDimmerAndValueErrors() {
    ExecutorOutput output;
    lumen::core::FixtureProfile profile{};
    profile.id = "rgb-only";
    profile.manufacturer = "LUMEN";
    profile.name = "RGB only";
    lumen::core::FixtureMode mode{};
    mode.name = "3ch";
    mode.channels = {{"RED", 8, 0.0},
                     {"GREEN", 8, 0.0},
                     {"BLUE", 8, 0.0}};
    profile.modes.push_back(mode);
    output.patch().addProfile(std::move(profile));

    lumen::core::FixtureInstance fixture{};
    fixture.id = 31;
    fixture.name = "RGB only";
    fixture.profileId = "rgb-only";
    fixture.modeName = "3ch";
    fixture.universe = 3;
    fixture.address = 1;
    EO_CHECK(output.patch().patch(std::move(fixture)).ok);
    checkStatus(output.rebuild());

    lumen::playback2::ValueMap values;
    checkStatus(output.makeValues(attrs({{31, "RED", 1.0}}), values));
    EO_CHECK(values.size() == 1);
    EO_CHECK(values.begin()->second.cls == lumen::playback2::AttrClass::Color);

    auto status = output.makeValues(attrs({{999, "RED", 0.5}}), values);
    EO_CHECK(!status.ok);
    EO_CHECK(!status.error.empty());
    status = output.makeValues(attrs({{31, "UNKNOWN", 0.5}}), values);
    EO_CHECK(!status.ok);
    status = output.makeValues(attrs({{31, "RED", 1.01}}), values);
    EO_CHECK(!status.ok);
    status = output.makeValues(attrs({{31, "RED", -0.01}}), values);
    EO_CHECK(!status.ok);
    EO_CHECK(!output.setProgrammer(31, "RED", 1.1).ok);

    checkStatus(output.storeCue(40, 1.0, "Full red",
                                attrs({{31, "RED", 1.0}}), 0.0));
    assignAndStart(output, 1, 1, 40, 0);
    output.setGrandMaster(0.5);
    const auto frame = output.render(0.0);
    EO_CHECK(frame.requestedChannel(3, 1) == 255);
    EO_CHECK(frame.channel(3, 1) == 128);
    EO_CHECK(output.slotValue01(31, "RED", 0.0, false) == 1.0);
    EO_CHECK(std::abs(output.slotValue01(31, "RED", 0.0, true) -
                      0.5) < 1e-9);
    EO_CHECK(output.validate().empty());
}

void testEvaluateExecutorLayer() {
    Rig rig;
    lumen::playback2::CueTiming timing{};
    timing.fadeIn = 0.0;
    checkStatus(rig.output.storeCue(
        60, 1.0, "Layer", attrs({{1, "DIMMER", 0.8}}), timing));
    assignAndStart(rig.output, 1, 1, 60, 0);

    checkStatus(rig.output.setGroupMaster(1, 0.25));
    checkStatus(rig.output.setProgrammer(2, "DIMMER", 0.9));
    rig.output.setGrandMaster(0.0);
    rig.output.setBlackout(true, 0.0);
    rig.output.playback().setGrandMaster(0.25);
    rig.output.playback().setBlackout(true, 0.0);

    std::size_t drivenIndex = rig.output.slotCount();
    std::size_t undrivenIndex = rig.output.slotCount();
    std::size_t defaultedIndex = rig.output.slotCount();
    for (std::size_t i = 0; i < rig.output.slotCount(); ++i) {
        ExecutorOutput::SlotIdentity identity{};
        if (!rig.output.slotIdentity(i, identity)) {
            continue;
        }
        if (identity.fixtureId == 1 && identity.attribute == "DIMMER") {
            drivenIndex = i;
        } else if (identity.fixtureId == 2 &&
                   identity.attribute == "DIMMER") {
            undrivenIndex = i;
        } else if (identity.fixtureId == 21 &&
                   identity.attribute == "PAN") {
            defaultedIndex = i;
        }
    }

    EO_CHECK(drivenIndex < rig.output.slotCount());
    EO_CHECK(undrivenIndex < rig.output.slotCount());
    EO_CHECK(defaultedIndex < rig.output.slotCount());

    std::vector<double> values(rig.output.slotCount(), -1.0);
    std::vector<char> present(rig.output.slotCount(), 1);
    const std::size_t driven = rig.output.evaluateExecutorLayer(
        0.0, values, present);
    EO_CHECK(driven > 0);
    EO_CHECK(present[drivenIndex] == 1);
    EO_CHECK(std::abs(values[drivenIndex] - 0.2) < 1e-9);
    EO_CHECK(present[undrivenIndex] == 0);
    EO_CHECK(values[undrivenIndex] == 0.0);
    EO_CHECK(present[defaultedIndex] == 0);
    EO_CHECK(values[defaultedIndex] == 0.0);
    EO_CHECK(rig.output.executorCount() == 1);
    EO_CHECK(rig.output.activeExecutorCount(0.0) == 1);

    std::vector<double> shortValues(rig.output.slotCount() - 1, 1.0);
    std::fill(present.begin(), present.end(), 1);
    EO_CHECK(rig.output.evaluateExecutorLayer(
                 0.0, shortValues, present) == 0);
    EO_CHECK(std::all_of(present.begin(), present.end(),
                         [](char value) { return value == 0; }));

    std::vector<char> shortPresent(rig.output.slotCount() - 1, 1);
    std::fill(values.begin(), values.end(), 1.0);
    EO_CHECK(rig.output.evaluateExecutorLayer(
                 0.0, values, shortPresent) == 0);
    EO_CHECK(std::all_of(shortPresent.begin(), shortPresent.end(),
                         [](char value) { return value == 0; }));
}

void testRebuildRemap() {
    ExecutorOutput output;
    output.patch().addProfile(lumen::core::makeDimmerProfile());

    lumen::core::FixtureInstance original{};
    original.id = 10;
    original.name = "Original";
    original.profileId = "generic-dimmer";
    original.modeName = "1ch";
    original.universe = 1;
    original.address = 1;
    EO_CHECK(output.patch().patch(std::move(original)).ok);
    checkStatus(output.rebuild());
    checkStatus(output.playback().addPage({1, "Main"}));
    checkStatus(output.storeCue(
        50, 1.0, "Original fixture",
        attrs({{10, "DIMMER", 0.75}}), 0.0));

    lumen::core::FixtureInstance lowerId{};
    lowerId.id = 1;
    lowerId.name = "Lower ID";
    lowerId.profileId = "generic-dimmer";
    lowerId.modeName = "1ch";
    lowerId.universe = 1;
    lowerId.address = 2;
    EO_CHECK(output.patch().patch(std::move(lowerId)).ok);
    checkStatus(output.rebuild());

    ExecutorOutput::SlotIdentity identity{};
    EO_CHECK(output.slotIdentity(0, identity));
    EO_CHECK(identity.fixtureId == 1);
    EO_CHECK(identity.attribute == "DIMMER");
    EO_CHECK(output.slotIdentity(1, identity));
    EO_CHECK(identity.fixtureId == 10);
    EO_CHECK(identity.attribute == "DIMMER");

    assignAndStart(output, 1, 1, 50, 0);
    const auto frame = output.render(0.0);
    EO_CHECK(frame.channel(1, 1) == 191);
    EO_CHECK(frame.channel(1, 2) == 0);

    ExecutorOutput removed;
    removed.patch().addProfile(lumen::core::makeDimmerProfile());
    lumen::core::FixtureInstance target{};
    target.id = 10;
    target.name = "Removed target";
    target.profileId = "generic-dimmer";
    target.modeName = "1ch";
    target.universe = 1;
    target.address = 1;
    EO_CHECK(removed.patch().patch(std::move(target)).ok);
    checkStatus(removed.rebuild());
    checkStatus(removed.playback().addPage({1, "Main"}));
    checkStatus(removed.storeCue(
        51, 1.0, "Removed fixture",
        attrs({{10, "DIMMER", 1.0}}), 0.0));

    EO_CHECK(removed.patch().unpatch(10).ok);
    checkStatus(removed.rebuild());
    const lumen::playback2::Sequence* sequence =
        removed.playback().sequence(51);
    EO_CHECK(sequence != nullptr);
    if (sequence) {
        const lumen::playback2::Cue* cue = sequence->cue(1.0);
        EO_CHECK(cue != nullptr);
        if (cue) {
            EO_CHECK(cue->values.empty());
        }
    }
    assignAndStart(removed, 1, 1, 51, 0);
    EO_CHECK(removed.render(0.0).activeChannels() == 0);

    // Active executor snapshots follow fixture identity across a slot rebuild.
    ExecutorOutput active;
    active.patch().addProfile(lumen::core::makeDimmerProfile());
    lumen::core::FixtureInstance activeTarget{};
    activeTarget.id = 20;
    activeTarget.name = "Active target";
    activeTarget.profileId = "generic-dimmer";
    activeTarget.modeName = "1ch";
    activeTarget.universe = 1;
    activeTarget.address = 1;
    EO_CHECK(active.patch().patch(std::move(activeTarget)).ok);
    checkStatus(active.rebuild());
    checkStatus(active.playback().addPage({1, "Main"}));
    checkStatus(active.storeCue(
        61, 1.0, "Active target",
        attrs({{20, "DIMMER", 1.0}}), 1.0));
    assignAndStart(active, 1, 1, 61, 0);
    EO_CHECK(active.render(0.25).activeChannels() == 1);

    lumen::core::FixtureInstance inserted{};
    inserted.id = 10;
    inserted.name = "Inserted fixture";
    inserted.profileId = "generic-dimmer";
    inserted.modeName = "1ch";
    inserted.universe = 1;
    inserted.address = 2;
    EO_CHECK(active.patch().patch(std::move(inserted)).ok);
    checkStatus(active.rebuild());

    const auto activeValues = active.playback().evaluate(0.5);
    EO_CHECK(activeValues.find(1) == activeValues.end());
    EO_CHECK(activeValues.find(2) != activeValues.end());
    EO_CHECK(active.render(0.5).activeChannels() == 1);
}

} // namespace

int runExecutorOutputTests() {
    checks = 0;
    failures = 0;

    testDefaults();
    testHtpAndPriority();
    testLtpColor();
    testProgrammerAndPages();
    testMastersAndBlackout();
    testValidationEncodingAndExplain();
    testVirtualDimmerAndValueErrors();
    testEvaluateExecutorLayer();
    testRebuildRemap();

    std::printf("executor_output tests: %d checks, %d failures\n", checks,
                failures);
    return failures;
}

#undef EO_CHECK

#ifdef EXECUTOR_OUTPUT_STANDALONE
int main() {
    return runExecutorOutputTests() == 0 ? 0 : 1;
}
#endif
