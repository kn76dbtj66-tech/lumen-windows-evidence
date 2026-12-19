// LUMEN rigcheck tests: tiny self-contained harness (style of tests/reliability).
// Build: g++ -std=c++20 -Iinclude src/rigcheck/*.cpp tests/rigcheck/main.cpp
//        -o /tmp/rigcheck_tests && /tmp/rigcheck_tests
#include "lumen/rigcheck/rigcheck.hpp"

#include <cmath>
#include <iostream>

using namespace lumen::rigcheck;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_failures;                                                      \
            std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond  \
                      << "\n";                                                 \
        }                                                                      \
    } while (0)
static bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }
static bool contains(const std::string& h, const std::string& n) {
    return h.find(n) != std::string::npos;
}

// ---------------------------------------------------------------- lamp hours
static void testLampWear() {
    CHECK(near(wearWeight(SourceType::Discharge, 0.0), 0.55));
    CHECK(near(wearWeight(SourceType::Discharge, 1.0), 1.0));
    CHECK(near(wearWeight(SourceType::Led, 0.5), 0.25));
    CHECK(near(wearWeight(SourceType::Led, 2.0), 1.0));        // clamped
    CHECK(wearWeight(SourceType::Tungsten, 0.5) < 0.2);        // superlinear
    CHECK(defaultRatedHours(SourceType::Discharge) == 2000.0);
    CHECK(defaultRatedStrikes(SourceType::Led) == 0);

    LampConfig cfg; cfg.type = SourceType::Led; cfg.ratedHours = 100.0;
    LampTracker lamp(cfg);
    CHECK(lamp.health() == LampHealth::Ok);
    CHECK(!lamp.tick(3600, 1.0));                 // off: no accrual
    CHECK(lamp.strike(1000));
    CHECK(!lamp.strike(1001));                    // double strike ignored
    CHECK(lamp.strikes() == 1);
    CHECK(near(lamp.tick(3600, 1.0), 1.0));        // 1 equiv h at full drive
    CHECK(near(lamp.tick(3600, 0.5), 0.25));      // LED quadratic
    CHECK(near(lamp.clockHours(), 2.0));
    CHECK(near(lamp.equivalentHours(), 1.25));
    CHECK(lamp.douse());
    CHECK(!lamp.douse());
    CHECK(near(lamp.tickSamples({1, 1, 0}, 1800), 0.0));  // off during samples

    // Thresholds via seeding.
    std::string err;
    CHECK(lamp.seedFromCounters(80, 10, &err));
    CHECK(lamp.health() == LampHealth::Watch);    // 80%
    CHECK(lamp.seedFromCounters(92, 10));
    CHECK(lamp.health() == LampHealth::DueSoon);
    CHECK(lamp.maintenanceDue());
    CHECK(lamp.seedFromCounters(101, 10));
    CHECK(lamp.health() == LampHealth::Overdue);
    CHECK(lamp.remainingEquivalentHours() < 0);
    CHECK(lamp.forecastDaysToReplacement(2.0).value_or(-1) == 0.0);
    CHECK(!lamp.seedFromCounters(-1, 0, &err) && !err.empty());

    LampTracker fresh(cfg);
    fresh.seedFromCounters(50, 0);
    CHECK(near(fresh.forecastDaysToReplacement(5.0).value_or(0), 10.0));
    CHECK(!fresh.forecastDaysToReplacement(0.0));

    // Discharge strike cost + strike-limited life.
    LampConfig dc; dc.type = SourceType::Discharge;  // 2000 h / 4000 strikes
    LampTracker dl(dc);
    dl.strike();
    CHECK(near(dl.equivalentHours(), 0.25));      // strike cost
    dl.seedFromCounters(100, 3900);               // strikes nearly used up
    CHECK(dl.lifeFraction() > 0.97);
    CHECK(dl.health() == LampHealth::DueSoon);
    CHECK(dl.remainingStrikes() == 100);

    // Failure + replacement history.
    dl.markFailed();
    CHECK(dl.health() == LampHealth::Failed);
    CHECK(!dl.strike());
    auto archived = dl.replace(5000, "failed at soundcheck");
    CHECK(archived.strikes == 3900);
    CHECK(dl.history().size() == 1);
    CHECK(dl.health() == LampHealth::Ok && dl.strikes() == 0 && !dl.failed());
    CHECK(dl.installedAt() == 5000);

    // Bad config.
    LampConfig bad; bad.watchFraction = 0.95; bad.dueSoonFraction = 0.9;
    CHECK(!bad.validate(&err));

    // Average usage.
    LampTracker avg(cfg);
    avg.setInstalledAt(0 + 86400);                // day 1
    avg.seedFromCounters(20, 0);
    CHECK(near(avg.averageHoursPerDay(86400 * 11).value_or(0), 2.0));
    CHECK(!avg.averageHoursPerDay(86400));
}

static void testLampPersistence() {
    LampConfig cfg; cfg.type = SourceType::Discharge; cfg.ratedHours = 1500;
    LampTracker lamp(cfg);
    lamp.setInstalledAt(123456);
    lamp.seedFromCounters(321.5, 777);
    lamp.notePowerCycle();
    lamp.replace(200000, "dim, flickering");      // comma in reason survives
    lamp.seedFromCounters(10, 5);
    const std::string text = lamp.serialize();
    LampTracker back;
    std::string err;
    CHECK(back.deserialize(text, &err));
    CHECK(back.config().type == SourceType::Discharge);
    CHECK(near(back.ratedHours(), 1500));
    CHECK(near(back.clockHours(), 10));
    CHECK(back.strikes() == 5);
    CHECK(back.history().size() == 1);
    CHECK(back.history()[0].reason == "dim, flickering");
    CHECK(near(back.history()[0].clockHours, 321.5));
    CHECK(!back.isOn());
    CHECK(!back.deserialize("nonsense", &err));
    CHECK(!back.deserialize("lumen-lamp v1\nbogus=1\n", &err));
    CHECK(back.strikes() == 5);                   // failed parse leaves state
}

// --------------------------------------------------------------- RDM sensors
static SensorDefinition tempDef() {
    SensorDefinition d;
    d.number = 0; d.type = SensorType::Temperature; d.unit = SensorUnit::Centigrade;
    d.prefix = 0x01;                              // deci
    d.rangeMin = -400; d.rangeMax = 1500;         // -40..150 C
    d.normalMin = 0; d.normalMax = 850;           // 0..85 C
    d.recordedSupported = true;
    d.description = "Base temp";
    return d;
}

static void testSensorModel() {
    CHECK(prefixExponent(0x00).value_or(99) == 0);
    CHECK(prefixExponent(0x01).value_or(99) == -1);   // deci
    CHECK(prefixExponent(0x03).value_or(99) == -3);   // milli
    CHECK(prefixExponent(0x13).value_or(99) == 3);    // kilo
    CHECK(!prefixExponent(0x0B));
    CHECK(prefixForExponent(-1).value_or(0xFF) == 0x01);
    CHECK(prefixForExponent(6).value_or(0xFF) == 0x16);  // mega
    CHECK(!prefixForExponent(11));
    CHECK(near(scaleRaw(850, 0x01), 85.0));
    CHECK(near(scaleRaw(2300, 0x01), 230.0));
    CHECK(std::isnan(scaleRaw(1, 0x0B)));
    CHECK(unscaleRaw(85.04, 0x01).value_or(0) == 850);
    CHECK(unscaleRaw(1e9, 0x00).value_or(0) == 32767);   // clamped
    CHECK(!unscaleRaw(1.0, 0x0B));

    // Definition PD round-trip.
    auto def = tempDef();
    std::string err;
    auto pd = encodeSensorDefinition(def, &err);
    CHECK(pd && pd->size() == kSensorDefinitionPdSize);
    auto back = decodeSensorDefinition(*pd, &err);
    CHECK(back && back->number == 0 && back->description == "Base temp");
    CHECK(back && near(back->normalMaxPhysical(), 85.0));
    CHECK(back && back->recordedSupported);
    CHECK(!decodeSensorDefinition(std::span<const std::uint8_t>(pd->data(), 5), &err));
    SensorDefinition bad = def; bad.normalMax = 9999;
    CHECK(!encodeSensorDefinition(bad, &err));

    // Value PD round-trip (incl. negative).
    SensorValue v{2, -55, -100, 900, 123};
    auto vpd = encodeSensorValue(v);
    CHECK(vpd.size() == kSensorValuePdSize);
    auto vback = decodeSensorValue(vpd);
    CHECK(vback && vback->present == -55 && vback->highest == 900);
    CHECK(!decodeSensorValue(std::span<const std::uint8_t>(vpd.data(), 4)));

    // Lamp counters PD.
    CHECK(decodeUint32Pd(encodeUint32Pd(0xDEADBEEF)).value_or(0) == 0xDEADBEEF);
    CHECK(!decodeUint32Pd(std::span<const std::uint8_t>(vpd.data(), 2)));
    CHECK(kPidLampHours == 0x0401 && kPidSensorValue == 0x0201);
}

static void testSensorChannelBank() {
    SensorBank bank;
    std::string err;
    CHECK(bank.addDefinition(tempDef(), &err));
    CHECK(!bank.addDefinition(tempDef(), &err));       // duplicate number
    SensorDefinition volts;
    volts.number = 1; volts.type = SensorType::Voltage; volts.unit = SensorUnit::VoltsAcRms;
    volts.prefix = 0x01; volts.rangeMin = 0; volts.rangeMax = 3000;
    volts.normalMin = 2070; volts.normalMax = 2530; volts.description = "Mains";
    CHECK(bank.addDefinition(volts));
    CHECK(bank.size() == 2);
    CHECK(bank.worstStatus(1000) == SensorStatus::NoData);

    CHECK(bank.ingest({0, 600, 0, 600, 0}, 1000).value_or(SensorStatus::NoData) ==
          SensorStatus::Ok);                            // 60 C
    CHECK(bank.ingest({1, 2300, 0, 2300, 0}, 1000).value_or(SensorStatus::NoData) ==
          SensorStatus::Ok);
    CHECK(bank.worstStatus(1100, 300) == SensorStatus::Ok);
    CHECK(bank.worstStatus(2000, 300) == SensorStatus::Stale);
    CHECK(!bank.ingest({9, 0, 0, 0, 0}, 1000));         // unknown sensor

    // Over-temperature alert with hysteresis.
    auto* temp = bank.channel(0);
    CHECK(temp != nullptr);
    CHECK(temp->ingestPhysical(92.0, 1010) == SensorStatus::AboveNormal);
    CHECK(temp->alertActive() && temp->alertCount() == 1);
    CHECK(temp->ingestPhysical(84.9, 1020) == SensorStatus::Ok);
    CHECK(temp->alertActive());                         // inside hysteresis band
    CHECK(temp->ingestPhysical(80.0, 1030) == SensorStatus::Ok);
    CHECK(!temp->alertActive());
    auto stats = temp->stats();
    CHECK(stats.samples == 4);
    CHECK(near(stats.max, 92.0, 0.11));
    CHECK(near(temp->presentPhysical(), 80.0, 0.11));

    bank.ingest({0, 920, 0, 920, 0}, 1040);              // hot again
    auto problems = bank.problems(1040, 300);
    CHECK(problems.size() == 1);
    CHECK(contains(problems[0], "above normal max"));
    CHECK(bank.alertingCount() == 1);
    CHECK(bank.worstStatus(1040, 300) == SensorStatus::AboveNormal);
}

// --------------------------------------------------------------- diagnostics
static FixtureDiag healthyFixture(int id) {
    FixtureDiag f;
    f.fixtureId = id;
    f.name = "Spot " + std::to_string(id);
    f.universe = 1;
    f.address = 1 + (id - 1) * 20;
    f.footprint = 16;
    f.rdmExpected = true;
    f.rdmResponding = true;
    f.rdmLastSeenEpoch = 10000;
    LampConfig cfg; cfg.type = SourceType::Led;
    LampTracker lamp(cfg);
    lamp.seedFromCounters(100, 50);
    f.lamp = lamp;
    f.identifyTested = true;
    f.outputTested = true;
    return f;
}

static void testDiagnostics() {
    DiagOptions opts; opts.nowEpoch = 10100;
    auto good = healthyFixture(1);
    auto h = diagnoseFixture(good, opts);
    CHECK(h.score == 100 && h.issues.empty());
    CHECK(std::string(h.grade()) == "A");

    auto sick = healthyFixture(2);
    sick.rdmResponding = false;
    sick.outputTested = false;
    sick.supplyVolts = 190.0;
    LampTracker dead(LampConfig{SourceType::Discharge, 2000});
    dead.seedFromCounters(2500, 10);
    sick.lamp = dead;
    h = diagnoseFixture(sick, opts);
    CHECK(h.hasBlocker());
    CHECK(std::string(h.grade()) == "F");
    CHECK(h.score < 40);
    bool sawLamp = false, sawRdm = false;
    for (const auto& i : h.issues) {
        if (i.code == "lamp.overdue") sawLamp = true;
        if (i.code == "rdm.no-response") sawRdm = true;
    }
    CHECK(sawLamp && sawRdm);

    // Patch overlaps + duplicate ids.
    auto a = healthyFixture(1);
    auto b = healthyFixture(1);          // duplicate id, same address
    auto issues = patchIssues({a, b});
    CHECK(issues.size() == 1 && issues[0].code == "patch.duplicate-id");
    auto overlap = healthyFixture(2);
    overlap.address = a.address;          // different id, same channels
    issues = patchIssues({a, overlap});
    CHECK(issues.size() == 1 && issues[0].code == "patch.overlap");
    auto c = healthyFixture(3);
    c.address = 505; c.footprint = 16;   // runs past 512
    h = diagnoseFixture(c, opts);
    bool overflow = false;
    for (const auto& i : h.issues) if (i.code == "patch.overflow") overflow = true;
    CHECK(overflow);

    auto rig = diagnoseRig({healthyFixture(1), sick}, opts);
    CHECK(!rig.showReady());
    CHECK(rig.blockers >= 3);
    CHECK(rig.minScore < rig.meanScore);
    CHECK(rig.issues.front().severity == Severity::Blocker);  // sorted
}

// ----------------------------------------------------------------- checklist
static void testChecklist() {
    DiagOptions diag; diag.nowEpoch = 10100;
    ChecklistOptions opts; opts.diag = diag;

    SensorBank bank;
    bank.addDefinition(tempDef());
    bank.ingest({0, 600, 0, 600, 0}, 10050);

    auto f1 = healthyFixture(1);
    f1.sensors = &bank;
    f1.supplyVolts = 231.0;
    auto f2 = healthyFixture(2);
    f2.isMover = true;                    // movement not tested -> pending

    PreShowChecklist cl;
    cl.build({f1, f2}, opts);
    CHECK(cl.find("rig.patch")->state == CheckState::Pass);
    CHECK(cl.find("rig.rdm-discovery")->state == CheckState::Pass);
    CHECK(cl.find("fx1.lamp.life")->state == CheckState::Pass);
    CHECK(cl.find("fx1.sensors")->state == CheckState::Pass);
    CHECK(cl.find("fx1.power.voltage")->state == CheckState::Pass);
    CHECK(cl.find("fx2.movement")->state == CheckState::Pending);
    CHECK(cl.find("rig.safety-cables")->state == CheckState::Pending);
    CHECK(cl.verdict() == Verdict::Incomplete);
    CHECK(cl.summary().percentComplete < 100.0);
    CHECK(!cl.outstanding().empty());
    CHECK(cl.outstanding().front()->severity == Severity::Blocker);

    // Manual flow + guards.
    std::string err;
    CHECK(!cl.signOff("fx1.patch", "anto", 10200, &err));   // automated
    CHECK(!cl.signOff("nope", "anto", 10200, &err));
    CHECK(cl.signOff("rig.safety-cables", "anto", 10200));
    CHECK(cl.find("rig.safety-cables")->signedBy == "anto");
    CHECK(cl.signOffCategory(CheckCategory::Safety, "anto", 10200) >= 2);
    CHECK(!cl.waive("rig.show-saved", "", "", 10200, &err));  // blocker needs reason
    CHECK(cl.waive("rig.show-saved", "anto", "autosave verified", 10200));
    CHECK(!cl.waive("fx1.patch", "anto", "x", 10200, &err));  // already passing

    // Rebuild preserves manual sign-offs + waivers, re-evaluates automated.
    f2.movementTested = true;
    f2.rdmResponding = false;             // now a blocker appears
    cl.build({f1, f2}, opts);
    CHECK(cl.find("rig.safety-cables")->state == CheckState::Pass);
    CHECK(cl.find("rig.show-saved")->state == CheckState::Waived);
    CHECK(cl.find("fx2.movement")->state == CheckState::Pass);
    CHECK(cl.find("fx2.rdm")->state == CheckState::Fail);
    CHECK(cl.verdict() == Verdict::NoGo);

    // Fix it, sign everything off -> GO WITH WARNINGS (one waiver on record).
    f2.rdmResponding = true;
    cl.build({f1, f2}, opts);
    for (const auto& item : cl.items())
        if (!item.automated && item.state == CheckState::Pending)
            CHECK(cl.signOff(item.key, "anto", 10300));
    CHECK(cl.summary().pending == 0);
    CHECK(cl.verdict() == Verdict::GoWithWarnings);
    CHECK(near(cl.summary().percentComplete, 100.0));

    // Reports.
    CHECK(contains(cl.toText("Gala"), "GO WITH WARNINGS"));
    CHECK(contains(cl.toMarkdown("Gala"), "| State |"));
    CHECK(contains(cl.toCsv(), "rig.safety-cables,safety,blocker"));

    // Clean rig, no manual items -> straight GO.
    ChecklistOptions lean = opts;
    lean.includeManualSafety = false;
    lean.includeBackupItems = false;
    PreShowChecklist cl2;
    cl2.build({f1}, lean);
    CHECK(cl2.verdict() == Verdict::Go);

    // Overdue lamp blocks the show; waiving it (with reason) unblocks.
    auto f3 = healthyFixture(3);
    LampTracker old(LampConfig{SourceType::Discharge, 2000});
    old.seedFromCounters(2100, 100);
    f3.lamp = old;
    PreShowChecklist cl3;
    cl3.build({f3}, lean);
    CHECK(cl3.find("fx3.lamp.life")->state == CheckState::Fail);
    CHECK(cl3.verdict() == Verdict::NoGo);
    CHECK(cl3.waive("fx3.lamp.life", "anto", "spare on site, last show on this lamp", 10400));
    CHECK(cl3.verdict() == Verdict::GoWithWarnings);
    CHECK(cl3.resetItem("fx3.lamp.life"));      // un-waive
    CHECK(cl3.find("fx3.lamp.life")->state == CheckState::Pending);

    // Hot sensor fails its item; out-of-range is a blocker.
    SensorBank hot;
    hot.addDefinition(tempDef());
    hot.ingest({0, 920, 0, 920, 0}, 10050);      // 92 C > normal max
    auto f4 = healthyFixture(4);
    f4.sensors = &hot;
    PreShowChecklist cl4;
    cl4.build({f4}, lean);
    CHECK(cl4.find("fx4.sensors")->state == CheckState::Fail);
    CHECK(cl4.find("fx4.sensors")->severity == Severity::Warning);
    hot.ingest({0, 1600, 0, 1600, 0}, 10060);    // 160 C > range max 150
    cl4.build({f4}, lean);
    CHECK(cl4.find("fx4.sensors")->severity == Severity::Blocker);
    CHECK(cl4.verdict() == Verdict::NoGo);
}

int main() {
    testLampWear();
    testLampPersistence();
    testSensorModel();
    testSensorChannelBank();
    testDiagnostics();
    testChecklist();
    std::cout << "rigcheck: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
