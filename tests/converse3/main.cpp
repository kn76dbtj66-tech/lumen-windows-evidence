// Tests for LUMEN converse3 (local LM abstraction). Mock backend only:
// no model, no network, no file I/O. Run from repo root:
//   g++ -std=c++20 -O2 -I include tests/converse3/main.cpp
//       src/converse3/*.cpp src/converse2/*.cpp src/converse/converse.cpp
//       src/copilot/copilot.cpp src/perfprofile/*.cpp
//       -o /tmp/converse3_tests && /tmp/converse3_tests
// (CMake integration: add src/converse3/*.cpp to lumen_core and
//  `converse3` to the test-suite list — CMakeLists.txt is outside this slice.)
#include "lumen/converse3/converse3.hpp"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace lumen::converse3;
namespace {
int checks = 0, failures = 0;
void check(bool ok, const std::string& what) {
    ++checks;
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}
bool contains(const std::string& s, const std::string& n) {
    return s.find(n) != std::string::npos;
}
ModelDescriptor verifiedModel(const std::string& id, double params,
                              QuantFormat q, std::size_t ctx) {
    ModelDescriptor d;
    d.id = id;
    d.name = id;
    d.paramsB = params;
    d.quant = q;
    d.contextTokens = ctx;
    d.fileSizeMb = estimateWeightsMb(params, q);
    d.sha256 = std::string(64, 'a');
    d.license = "Apache-2.0";
    d.localPath = "/models/" + id + ".gguf";
    d.verified = true;
    d.languages = {"it", "en"};
    return d;
}
lumen::copilot::HybridIndex makeIndex() {
    using lumen::copilot::Chunk;
    std::vector<Chunk> chunks;
    auto add = [&](const char* src, const char* head, const char* text) {
        Chunk c;
        c.id = src;
        c.source = src;
        c.heading = head;
        c.text = text;
        c.lineStart = 1;
        c.lineEnd = 9;
        chunks.push_back(c);
    };
    add("manual/patch.md", "Patching fixtures",
        "To patch a fixture open the Patch page and assign the fixture "
        "to a DMX address in a universe. Each fixture uses consecutive "
        "DMX channels starting at its patch address, and overlapping "
        "addresses are flagged before you confirm the patch.");
    add("manual/patch.md", "Patch conflicts",
        "A patch conflict means two fixtures share DMX channels in the "
        "same universe. Resolve the conflict by moving one fixture to a "
        "free address so channels never overlap.");
    add("manual/strobe.md", "Strobe safety",
        "Strobe is capped at 3 hertz in LUMEN and forced off when "
        "photosensitivity risk or children are present. The strobe cap "
        "protects the audience and cannot be raised from conversation.");
    add("manual/groups.md", "Groups",
        "Groups collect fixtures for selection and programming. Create "
        "a group from the current selection, then recall the group to "
        "select the same fixtures again while building cues.");
    add("manual/cues.md", "Cues and playback",
        "A cue stores fixture values with fade times. Fire cues from "
        "the playback page; the grand master scales overall intensity "
        "and blackout cuts output instantly in the virtual rig.");
    return lumen::copilot::HybridIndex(std::move(chunks));
}
}  // namespace

int main() {
    // ---------- quantization math ----------
    check(bitsPerWeight(QuantFormat::Q4_K_M) > bitsPerWeight(QuantFormat::Q2_K) &&
              bitsPerWeight(QuantFormat::F16) == 16.0,
          "bits/weight ordering");
    check(quantFromString("q4_k_m") == QuantFormat::Q4_K_M &&
              quantFromString("Q8") == QuantFormat::Q8_0 &&
              !quantFromString("zip"),
          "quant parsing");
    check(estimateWeightsMb(1.5, QuantFormat::Q4_K_M) > 800 &&
              estimateWeightsMb(1.5, QuantFormat::Q4_K_M) < 1000,
          "1.5B Q4 weights ~900 MB");
    check(estimateResidentMb(0.5, QuantFormat::Q4_K_M, 4096) <
              planForTier(AiTier::Tiny).ramBudgetMb,
          "tiny resident fits tiny budget");
    check(estimateKvCacheMb(1.5, 8192) > estimateKvCacheMb(1.5, 2048),
          "KV cache grows with context");
    check(chooseQuant(0.5, 700, 4096) == QuantFormat::Q8_0 &&
              chooseQuant(0.5, 450, 4096) == QuantFormat::Q4_K_M,
          "chooseQuant picks best fitting (Q8 in 700 MB, Q4 in 450 MB)");
    check(chooseQuant(7.0, 450, 4096) == QuantFormat::None,
          "chooseQuant none when nothing fits");

    // ---------- descriptor validation ----------
    auto good = verifiedModel("small-1.5b-q4", 1.5, QuantFormat::Q4_K_M, 8192);
    check(validateDescriptor(good).ok, "verified descriptor valid");
    auto noHash = good; noHash.sha256.clear();
    check(!validateDescriptor(noHash).ok, "unpinned sha256 rejected");
    auto badSize = good; badSize.fileSizeMb = 50;
    check(!validateDescriptor(badSize).ok, "size/quant mismatch rejected");
    check(!catalogTemplates().empty() &&
              catalogTemplates()[0].sha256.empty() &&
              catalogTemplates()[0].localPath.empty(),
          "catalogue templates carry no download/path/hash");

    // ---------- tier plans & selection ----------
    check(!planForTier(AiTier::RulesOnly).lmAllowed &&
              planForTier(AiTier::Small).lmAllowed &&
              planForTier(AiTier::Small).contextTokens == 8192,
          "tier plans: rules has no LM, small has context");
    check(planForTier(AiTier::Medium, 4).threads <= 2,
          "threads leave cores for the show");
    check(contains(serializePlan(planForTier(AiTier::Tiny)), "tier=tiny"),
          "plan serialises");

    HardwareInfo strong;
    strong.logicalCores = 8; strong.ramGB = 16; strong.ramAvailableGB = 12;
    auto sel = selectModel({good}, strong, PowerMode::Balanced);
    check(sel.model && sel.model->id == "small-1.5b-q4" && sel.plan.lmAllowed,
          "selection picks verified fitting model");
    auto unverified = good; unverified.verified = false;
    auto selNone = selectModel({unverified}, strong, PowerMode::Balanced);
    check(!selNone.model && !selNone.plan.lmAllowed && selNone.degraded,
          "unverified model never selected; extractive fallback");
    HardwareInfo weak;
    weak.logicalCores = 2; weak.ramGB = 4; weak.onBattery = true;
    weak.batteryPercent = 15;
    auto selWeak = selectModel({good}, weak, PowerMode::BatterySaver);
    check(!selWeak.model && selWeak.plan.tier == AiTier::RulesOnly,
          "low battery / weak HW degrades to rules");

    // ---------- mock backend contract ----------
    auto mock = std::make_shared<MockLmBackend>();
    check(mock->available() && mock->load() && mock->loaded(),
          "mock loads");
    mock->pushText("Patch the fixture from the Patch page [1].");
    GenerationRequest req;
    req.prompt = "how?";
    req.maxTokens = 64;
    std::string streamed;
    req.onToken = [&](std::string_view t) { streamed += t; };
    auto gen = mock->generate(req, CancelToken{});
    check(gen.ok() && contains(gen.text, "[1]") && streamed == gen.text,
          "mock generates + streams");
    check(mock->requests().size() == 1 && mock->health().available,
          "mock records requests / health");
    CancelToken cancelled; cancelled.cancel();
    check(mock->generate(req, cancelled).finish == FinishReason::Cancelled,
          "cancel honoured");
    auto slow = std::make_shared<MockLmBackend>();
    slow->pushText("too slow [1]", 9000);
    GenerationRequest tight = req; tight.onToken = nullptr;
    tight.timeoutMs = 1000;
    check(slow->generate(tight, CancelToken{}).finish ==
              FinishReason::Timeout,
          "deadline honoured as timeout");
    UnavailableBackend none;
    check(!none.available() &&
              none.generate(req, CancelToken{}).finish ==
                  FinishReason::Unavailable,
          "rules backend never generates");
    LegacyLmBackend legacy(std::make_shared<lumen::copilot::NullLm>());
    check(!legacy.available() &&
              legacy.generate(req, CancelToken{}).finish ==
                  FinishReason::Unavailable,
          "legacy NullLm adapter unavailable, no throw");
    LlamaCppBackend llama(good);
    check(!llama.available() && !LlamaCppBackend::compiledIn() &&
              llama.generate(req, CancelToken{}).finish ==
                  FinishReason::Unavailable,
          "llama.cpp shell unavailable until linked+verified");

    // ---------- registry ----------
    BackendRegistry registry;
    registry.add(std::make_shared<UnavailableBackend>());
    registry.add(mock);
    auto pick = registry.pick(planForTier(AiTier::Small));
    check(pick.backend && pick.backend->id() == mock->id() &&
              pick.skipped.size() == 1,
          "registry skips unavailable, picks mock");
    check(!registry.pick(planForTier(AiTier::RulesOnly)).backend,
          "registry picks nothing when plan forbids LM");

    // ---------- RAG retrieval / prompt / validation ----------
    auto index = makeIndex();
    TierPlan small = planForTier(AiTier::Small);
    Retrieval ret = retrieve(index, "come faccio il patch dei fixture?", small);
    check(!ret.abstained && !ret.evidence.empty(),
          "retrieval finds patch evidence (IT query)");
    check(ret.evidence[0].citation == 1 &&
              (ret.evidence.size() < 2 || ret.evidence[1].citation == 2),
          "citations contiguous from 1");
    Retrieval weakRet = retrieve(index, "quantum chromodynamics lattice", small);
    check(weakRet.abstained, "weak evidence abstains");
    std::string extractive = extractiveAnswer("patch fixture address", ret.evidence);
    check(contains(extractive, "[1]"), "extractive answer cited");
    PromptAssembly pa = assemblePrompt("patch?", ret.evidence,
                                       {{"ciao", "hello"}}, small, "it");
    check(contains(pa.prompt, "Evidence:") && contains(pa.prompt, "[1]") &&
              pa.evidenceUsed >= 1 && pa.historyTurnsUsed == 1,
          "prompt assembly with evidence+history");
    TierPlan tinyCtx = planForTier(AiTier::Tiny);
    tinyCtx.contextTokens = 700; tinyCtx.maxReplyTokens = 128;
    PromptAssembly paTight = assemblePrompt(
        "patch?", ret.evidence,
        {{"long history", std::string(4000, 'x')}}, tinyCtx, "en");
    check(paTight.truncated && paTight.historyTurnsUsed == 0,
          "tight context drops history, flags truncation");
    check(validateGenerated("Use the Patch page [1].", ret.evidence,
                            "patch?").empty(),
          "valid LM text accepted");
    check(!validateGenerated("Use the Patch page [9].", ret.evidence,
                             "patch?").empty(),
          "unknown citation rejected");
    check(!validateGenerated("Set address 512 now [1].", ret.evidence,
                             "patch?").empty(),
          "invented number rejected");
    check(!validateGenerated("Enable physical output [1].", ret.evidence,
                             "patch?").empty(),
          "physical-output LM text rejected");

    // ---------- pipeline: extractive, LM, fallback, abstain, refuse ----------
    RagPipeline pipe(&index, small);
    auto r1 = pipe.ask("How do I patch a fixture to a DMX address?");
    check(!r1.abstained && !r1.lmUsed && contains(r1.text, "["),
          "pipeline extractive without backend");
    check(!r1.citations.empty() && r1.citations[0].n == 1,
          "pipeline citations present");

    auto pipeMock = std::make_shared<MockLmBackend>();
    pipeMock->pushText(
        "Open the Patch page and assign the fixture to a DMX address "
        "in a universe [1].");
    pipe.setBackend(pipeMock);
    AskOptions now; now.nowSeconds = 100;
    auto r2 = pipe.ask("How do I patch a fixture to a DMX address?", now);
    check(r2.lmUsed && !r2.degraded && contains(r2.text, "Patch page"),
          "pipeline uses validated LM rephrase");
    auto r2b = pipe.ask("How do I patch a fixture to a DMX address?",
                        AskOptions{});
    check(r2b.cacheHit && pipeMock->requests().size() == 1,
          "cache hit does not re-call LM");
    now.nowSeconds = 100 + 10000;  // past TTL
    pipeMock->pushText("Assign the fixture address in Patch [1].");
    auto r2c = pipe.ask("How do I patch a fixture to a DMX address?", now);
    check(!r2c.cacheHit && pipeMock->requests().size() == 2,
          "cache expires after TTL");

    auto badMock = std::make_shared<MockLmBackend>();
    badMock->pushText("Trust me, set channel 999 [7].");
    RagPipeline pipeBad(&index, small);
    pipeBad.setBackend(badMock);
    auto r3 = pipeBad.ask("How do I patch a fixture to a DMX address?");
    check(!r3.lmUsed && r3.degraded && !contains(r3.text, "999"),
          "invalid LM output falls back to extractive");
    auto errMock = std::make_shared<MockLmBackend>();
    GenerationResult err;
    err.finish = FinishReason::Error; err.error = "boom";
    errMock->pushResponse(err);
    RagPipeline pipeErr(&index, small);
    pipeErr.setBackend(errMock);
    auto r4 = pipeErr.ask("How do I patch a fixture to a DMX address?");
    check(r4.degraded && contains(r4.text, "["),
          "LM error falls back to extractive");
    RagPipeline pipeRules(&index, planForTier(AiTier::RulesOnly));
    pipeRules.setBackend(pipeMock);
    auto r5 = pipeRules.ask("How do I patch a fixture to a DMX address?");
    check(!r5.lmUsed && !r5.abstained,
          "rules tier never calls LM, still answers");
    const std::size_t beforeAbstain = pipeMock->requests().size();
    auto r6 = pipe.ask("quantum chromodynamics lattice gauge theory");
    check(r6.abstained && pipeMock->requests().size() == beforeAbstain,
          "abstention never calls LM");
    auto r7 = pipe.ask("enable physical DMX output now");
    check(r7.refused && r7.abstained,
          "physical-output request refused before RAG/LM");
    RagPipeline pipeNoIndex(nullptr, small);
    check(pipeNoIndex.ask("patch?").abstained,
          "no index -> honest abstention");

    // ---------- low-power degrade ----------
    PowerState calm; calm.logicalCores = 8;
    auto dFull = evaluateDegrade(small, calm);
    check(dFull.level == DegradeLevel::Full && dFull.plan.lmAllowed,
          "calm power = full plan");
    PowerState batt; batt.onBattery = true; batt.batteryPercent = 40;
    batt.logicalCores = 8;
    auto dReduced = evaluateDegrade(small, batt);
    check(dReduced.level == DegradeLevel::Reduced &&
              dReduced.plan.tier == AiTier::Tiny,
          "battery 40% steps tier down");
    PowerState hot; hot.thermal01 = 0.9; hot.logicalCores = 8;
    auto dMin = evaluateDegrade(small, hot);
    check(dMin.level == DegradeLevel::Minimal &&
              dMin.plan.tier == AiTier::Tiny &&
              dMin.plan.contextTokens <= 2048 &&
              !dMin.plan.streamingAllowed,
          "thermal 0.9 = minimal tiny, no streaming");
    PowerState dying; dying.onBattery = true; dying.batteryPercent = 5;
    auto dEmerg = evaluateDegrade(small, dying);
    check(dEmerg.level == DegradeLevel::Emergency && !dEmerg.plan.lmAllowed,
          "battery 5% = emergency rules-only");
    PowerState live; live.liveShow = true; live.logicalCores = 8;
    auto dLive = evaluateDegrade(small, live);
    check(dLive.plan.threads <= 2, "live show caps LM threads");
    check(evaluateDegrade(planForTier(AiTier::RulesOnly), calm).plan.tier ==
              AiTier::RulesOnly,
          "degrade never upgrades rules plan");

    DegradeGovernor gov(small);
    check(gov.update(calm, 0).level == DegradeLevel::Full, "gov starts full");
    check(gov.update(dying, 1).level == DegradeLevel::Emergency &&
              gov.downgrades() == 1,
          "gov downgrades immediately");
    check(gov.update(calm, 2).level == DegradeLevel::Emergency,
          "gov holds during cooldown (no flap)");
    gov.update(calm, 40);
    gov.update(calm, 41);
    auto recovered = gov.update(calm, 42);
    check(recovered.level == DegradeLevel::RulesOnly && gov.upgrades() == 1,
          "gov recovers one level after sustained headroom+cooldown");

    ThroughputMonitor mon;
    mon.recordTurn(10000, 10, true);
    mon.recordTurn(10000, 0, true);
    check(mon.shouldDegrade(small), "timeout streak triggers degrade");
    TierPlan stepped = mon.degradedPlan(small);
    check(stepped.tier == AiTier::Tiny && !mon.shouldDegrade(stepped),
          "throughput degrade steps down + resets");
    check(estimateEnergyMwh(small, 100) > 0 &&
              estimateEnergyMwh(planForTier(AiTier::RulesOnly), 100) == 0,
          "energy estimate only for LM plans");

    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
