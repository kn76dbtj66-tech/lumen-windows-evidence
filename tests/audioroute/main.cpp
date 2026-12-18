// S21.02 audioroute tests: synthetic PCM only, deterministic.
// System-device reality is asserted against the live filesystem
// (this VM: none) rather than assumed.
#include "lumen/audioroute/audioroute.hpp"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>
using namespace lumen::audioroute;
static int pass = 0, fail = 0;
#define CHECK(name, cond) do { if (cond) { ++pass; } else { ++fail; \
    std::printf("FAIL %s (line %d)\n", name, __LINE__); } } while (0)
static bool near(double a, double b, double eps = 1e-6) {
    return std::fabs(a - b) < eps;
}
// constant-level interleaved PCM: channel c = levels[c]
static std::vector<float> dc(int frames, std::vector<double> levels) {
    std::vector<float> p(frames * levels.size());
    for (int i = 0; i < frames; ++i)
        for (size_t c = 0; c < levels.size(); ++c)
            p[i * levels.size() + c] = (float)levels[c];
    return p;
}
int main() {
    Engine e;
    // --- enumeration reality ---
    bool procAsound = std::filesystem::exists("/proc/asound/cards");
    CHECK("enum note present", !e.enumerationNote().empty());
    if (!procAsound) {
        CHECK("VM reality: 0 system devices", e.systemDeviceCount() == 0);
        CHECK("note declares none+SIM", e.enumerationNote().find(
            "no system audio devices") != std::string::npos);
    }
    int sim = 0, file = 0;
    for (auto& d : e.devices()) {
        if (d.kind == DeviceKind::Sim) ++sim;
        if (d.kind == DeviceKind::File) ++file;
        if (d.kind == DeviceKind::System)
            CHECK("system unprobed declared", d.probeRequired &&
                  d.channels == 0);
    }
    CHECK("3 SIM labelled", sim == 3);
    CHECK("1 FILE labelled", file == 1);
    CHECK("default active SIM 8ch", e.activeId() == "sim:interface-8ch");
    CHECK("default routes 4", e.routes().size() == 4);
    CHECK("buses 4", e.buses().size() == 4);
    CHECK("select unknown typed",
          e.selectDevice("nope") == Error::UnknownDevice);
    CHECK("lastError typed", e.lastError() == Error::UnknownDevice);

    // --- routing math, synthetic DC PCM (8ch) ---
    auto pcm = dc(64, {0.8, 0.4, 0.5, 0.1, 0.6, 0.2, 0.3, 0.1});
    std::vector<float> out;
    auto r = e.process(pcm.data(), 64, 8, 48000, &out);
    CHECK("process ok", r.error == Error::Ok && r.framesOut == 64 &&
          !r.resampled);
    CHECK("out size buses*2*frames", out.size() == 4u * 2 * 64);
    CHECK("Main stereo L=ch0", near(e.buses()[0].peakL, 0.8));
    CHECK("Main stereo R=ch1", near(e.buses()[0].peakR, 0.4));
    CHECK("Beat mono ch2 -3dB both sides",
          near(e.buses()[1].peakL, 0.5 * std::pow(10, -3.0 / 20)) &&
          near(e.buses()[1].peakL, e.buses()[1].peakR));
    CHECK("Spectrum ch4/5 -6dB", near(e.buses()[2].peakL,
          0.6 * std::pow(10, -6.0 / 20)));
    CHECK("Sidechain mix (ch6+ch7)/2 -6dB", near(e.buses()[3].peakL,
          0.2 * std::pow(10, -6.0 / 20)));
    CHECK("RMS of DC = level", near(e.buses()[0].rmsL, 0.8, 1e-5));

    // swap + dual-mono per-side gain
    Route sw = e.routes()[0]; sw.swap = true;
    CHECK("update swap", e.updateRoute(0, sw) == Error::Ok);
    e.process(pcm.data(), 64, 8, 48000);
    CHECK("swap exchanges L/R", near(e.buses()[0].peakL, 0.4) &&
          near(e.buses()[0].peakR, 0.8));
    Route dual{0, RouteMode::DualMono, 0, 1, false, 0.0, -6.0206,
               false, false};
    CHECK("dual-mono update", e.updateRoute(0, dual) == Error::Ok);
    e.process(pcm.data(), 64, 8, 48000);
    CHECK("dual-mono R own gain", near(e.buses()[0].peakL, 0.8) &&
          near(e.buses()[0].peakR, 0.2, 1e-3));
    // channel pick
    Route pick{0, RouteMode::Mono, 3, 3, false, 0, 0, false, false};
    e.updateRoute(0, pick);
    e.process(pcm.data(), 64, 8, 48000);
    CHECK("mono pick ch3", near(e.buses()[0].peakL, 0.1));
    // mute / solo
    Route m = e.routes()[0]; m.mute = true; e.updateRoute(0, m);
    e.process(pcm.data(), 64, 8, 48000);
    CHECK("mute silences bus", near(e.buses()[0].peakL, 0));
    Route s1 = e.routes()[1]; s1.solo = true; e.updateRoute(1, s1);
    Route un = e.routes()[0]; un.mute = false; e.updateRoute(0, un);
    e.process(pcm.data(), 64, 8, 48000);
    CHECK("solo isolates (Main silent)", near(e.buses()[0].peakL, 0));
    CHECK("solo bus audible", e.buses()[1].peakL > 0.3);
    s1.solo = false; e.updateRoute(1, s1);
    // summing two routes into one bus + clipping counted/clamped
    int idx = -1;
    Route extra{0, RouteMode::Mono, 0, 0, false, 12.0, 0, false, false};
    CHECK("add route", e.addRoute(extra, &idx) == Error::Ok && idx == 4);
    long clipBefore = e.buses()[0].clipped;
    e.process(pcm.data(), 64, 8, 48000);
    CHECK("sum clamps to 1", near(e.buses()[0].peakL, 1.0));
    CHECK("clipping counted", e.buses()[0].clipped > clipBefore);
    CHECK("remove route", e.removeRoute(idx) == Error::Ok);
    CHECK("remove bad idx typed",
          e.removeRoute(99) == Error::InvalidRoute);
    // validation
    Route bad{9, RouteMode::Stereo, 0, 1, false, 0, 0, false, false};
    CHECK("bad bus typed", e.addRoute(bad) == Error::InvalidBus);
    bad.bus = 0; bad.chA = 8;
    CHECK("bad channel typed", e.addRoute(bad) == Error::InvalidChannel);
    bad.chA = 0; bad.gainDb = 99;
    CHECK("bad gain typed", e.addRoute(bad) == Error::InvalidGain);
    CHECK("wrong channel count typed",
          e.process(pcm.data(), 64, 2, 48000).error ==
          Error::InvalidChannel);
    CHECK("null pcm typed",
          e.process(nullptr, 64, 8, 48000).error ==
          Error::InvalidArgument);

    // --- sample-rate mismatch ---
    auto p44 = dc(441, {0.5, 0.25, 0, 0, 0, 0, 0, 0});
    r = e.process(p44.data(), 441, 8, 44100);
    CHECK("resample declared 441->480", r.error == Error::Ok &&
          r.resampled && r.framesOut == 480);
    CHECK("set rate policy reject",
          e.setRatePolicy(RatePolicy::Reject) == Error::Ok);
    r = e.process(p44.data(), 441, 8, 44100);
    CHECK("mismatch rejected typed",
          r.error == Error::SampleRateMismatch);
    e.setRatePolicy(RatePolicy::ResampleLinear);
    CHECK("bad session rate typed",
          e.setSessionRate(12345) == Error::InvalidRate);
    CHECK("session rate 96k", e.setSessionRate(96000) == Error::Ok);
    r = e.process(pcm.data(), 64, 8, 48000);
    CHECK("upsample 64->128", r.resampled && r.framesOut == 128);
    e.setSessionRate(48000);

    // --- hot-swap fallback / auto-return (simulated, labelled) ---
    size_t ev0 = e.events().size();
    CHECK("unplug active SIM",
          e.setSimulatedPresent("sim:interface-8ch", false) == Error::Ok);
    CHECK("fallback to stereo-2ch", e.activeId() == "sim:stereo-2ch");
    CHECK("fallback event logged", e.events().size() > ev0);
    bool sawFallback = false;
    for (auto& ev : e.events()) if (ev.type == "fallback") sawFallback = true;
    CHECK("fallback event type", sawFallback);
    auto p2 = dc(32, {0.7, 0.3});
    r = e.process(p2.data(), 32, 2, 48000);
    CHECK("routes beyond device silent not crash", r.error == Error::Ok);
    CHECK("replug preferred", e.setSimulatedPresent(
          "sim:interface-8ch", true) == Error::Ok);
    CHECK("auto-return to preferred",
          e.activeId() == "sim:interface-8ch");
    // silence-hold policy
    e.setMissingPolicy(MissingPolicy::SilenceHold);
    e.setSimulatedPresent("sim:interface-8ch", false);
    CHECK("silence-hold keeps active",
          e.activeId() == "sim:interface-8ch");
    r = e.process(pcm.data(), 64, 8, 48000, &out);
    CHECK("silence-hold silent out", r.silentHold &&
          near(e.buses()[0].peakL, 0));
    e.setSimulatedPresent("sim:interface-8ch", true);
    // reject policy + exhausted chain
    e.setMissingPolicy(MissingPolicy::Reject);
    e.setSimulatedPresent("sim:interface-8ch", false);
    CHECK("reject policy no active", e.activeId().empty());
    CHECK("process no device typed",
          e.process(pcm.data(), 64, 8, 48000).error ==
          Error::NoActiveDevice);
    e.setMissingPolicy(MissingPolicy::FallbackChain);
    e.setSimulatedPresent("sim:interface-8ch", true);
    CHECK("recovered on arrival", e.activeId() == "sim:interface-8ch");
    CHECK("fallback chain unknown typed",
          e.setFallbackChain({"nope"}) == Error::UnknownDevice);
    CHECK("bad policy typed",
          e.setMissingPolicy((MissingPolicy)7) == Error::InvalidPolicy);
    CHECK("system present not simulated",
          e.setSimulatedPresent("sys:alsa-0", false) ==
          (e.systemDeviceCount() ? Error::InvalidArgument
                                 : Error::UnknownDevice));
    // select absent typed
    e.setSimulatedPresent("sim:mono-mic", false);
    CHECK("select absent typed",
          e.selectDevice("sim:mono-mic") == Error::DeviceAbsent);
    e.setSimulatedPresent("sim:mono-mic", true);

    // --- demo PCM deterministic ---
    CHECK("demo process", e.processDemo(480).error == Error::Ok);
    double pk = e.buses()[0].peakL;
    e.processDemo(480);
    CHECK("demo deterministic", near(e.buses()[0].peakL, pk, 1e-12));
    CHECK("demo audible", pk > 0.01);

    // --- persistence round-trip + atomic reject ---
    std::string saved = e.saveJson();
    CHECK("save format", saved.find("lumen-audioroute") !=
          std::string::npos);
    Engine e2;
    CHECK("load ok", e2.loadJson(saved) == Error::Ok);
    CHECK("round-trip routes", e2.routes().size() == e.routes().size());
    CHECK("round-trip preferred", e2.preferredId() == e.preferredId());
    CHECK("round-trip fallback", e2.fallbackChain() == e.fallbackChain());
    CHECK("round-trip rate", e2.sessionRate() == e.sessionRate());
    std::string before = e2.saveJson();
    CHECK("corrupt rejected", e2.loadJson("{\"format\":\"x\"}") ==
          Error::ParseError);
    CHECK("atomic: state unchanged", e2.saveJson() == before);
    std::string bad2 = saved;
    auto pos = bad2.find("\"version\":1");
    bad2.replace(pos, 11, "\"version\":2");
    CHECK("version rejected", e2.loadJson(bad2) == Error::ParseError);
    CHECK("state json has SIM + note",
          e.stateJson().find("\"SIM\"") != std::string::npos &&
          e.stateJson().find("enumerationNote") != std::string::npos);

    // --- C ABI ---
    void* eng = lumen_audioroute_create();
    CHECK("C create", eng != nullptr);
    char buf[16384];
    int n = lumen_audioroute_state_json(eng, buf, sizeof buf);
    CHECK("C state json", n > 0 && std::string(buf).find("devices") !=
          std::string::npos);
    char tiny[8];
    CHECK("C buffer too small negative",
          lumen_audioroute_state_json(eng, tiny, sizeof tiny) < 0);
    CHECK("C select", lumen_audioroute_select(eng, "sim:stereo-2ch") == 0);
    CHECK("C demo", lumen_audioroute_process_demo(eng, 240) == 0);
    CHECK("C set route", lumen_audioroute_set_route(
          eng, 0, 0, 0, 1, 1, 0, -3.0, 0, 0) == 0);
    CHECK("C unplug fallback", lumen_audioroute_set_present(
          eng, "sim:stereo-2ch", 0) == 0);
    n = lumen_audioroute_save_json(eng, buf, sizeof buf);
    CHECK("C save", n > 0);
    CHECK("C load", lumen_audioroute_load_json(eng, buf) == 0);
    CHECK("C last error", lumen_audioroute_last_error(eng) != nullptr);
    lumen_audioroute_destroy(eng);

    std::printf("audioroute tests: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
