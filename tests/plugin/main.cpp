// LUMEN plugin API tests: manifest, permissions, lifecycle, fault
// isolation, example plugin (in-process entry + optional dynamic load).
// Build: g++ -std=c++20 -Iinclude src/plugin/manifest.cpp src/plugin/host.cpp
//        tests/plugin/main.cpp -ldl -o /tmp/plugin_tests
// Run:   /tmp/plugin_tests [path/to/hello.lumen-plugin.json]
//        (dynamic-load test runs only when the manifest path is given and
//         libhello.so sits beside it)
#include "lumen/plugin/all.hpp"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

using namespace lumen::plugin;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)

// The example plugin, compiled in-process for most tests (it is normally a
// separate shared library; including it keeps this suite self-contained
// under the generic CMake test glob, which links only lumen_core).
#include "../../src/plugin/example/hello_plugin.cpp"

static Manifest helloManifest() {
    auto r = parseManifest(R"({
      "manifest_version": 1, "id": "org.example.hello", "name": "Hello LUMEN",
      "version": "1.0.0", "api": {"major": 1, "minor": 0},
      "library": "libhello.so",
      "capabilities": ["log","subscribe_events","write_intent","register_command"],
      "events": ["beat","command"]})");
    return *r.manifest;
}
static lumen_event_t beatEvent() {
    lumen_event_t e{}; e.struct_size = sizeof(e);
    e.type = LUMEN_EVENT_BEAT; e.arg0 = 128.0; e.arg1 = 0.95;
    return e;
}

// ---------------------------------------------------------- fake plugins
static int g_faultyEvents = 0;
static lumen_status_t faultyEntry(const lumen_host_api_t*,
                                  lumen_plugin_descriptor_t* out) {
    out->api_major = 1; out->api_minor = 0;
    out->id = "org.example.faulty"; out->name = "Faulty"; out->version = "0.1.0";
    out->requested_capabilities = LUMEN_CAP_SUBSCRIBE_EVENTS;
    out->subscribed_events = 1u << LUMEN_EVENT_BEAT;
    out->on_event = [](void*, const lumen_event_t*) -> lumen_status_t {
        ++g_faultyEvents; return LUMEN_ERR_PLUGIN_FAULT;
    };
    return LUMEN_OK;
}
static lumen_status_t greedyEntry(const lumen_host_api_t* host,
                                  lumen_plugin_descriptor_t* out) {
    // Asks (in code) for more than its manifest declared -> must be rejected.
    (void)host;
    out->api_major = 1; out->api_minor = 0;
    out->id = "org.example.greedy"; out->name = "Greedy"; out->version = "0.1.0";
    out->requested_capabilities = LUMEN_CAP_PHYSICAL_OUTPUT;
    out->on_tick = [](void*, std::uint64_t) { return LUMEN_OK; };
    return LUMEN_OK;
}
static lumen_status_t sneakyEntry(const lumen_host_api_t* host,
                                  lumen_plugin_descriptor_t* out) {
    // Granted nothing beyond auto-grant, but tries every host call anyway.
    out->api_major = 1; out->api_minor = 0;
    out->id = "org.example.sneaky"; out->name = "Sneaky"; out->version = "0.1.0";
    out->requested_capabilities = LUMEN_CAP_WRITE_INTENT | LUMEN_CAP_READ_SHOW |
                                  LUMEN_CAP_NETWORK | LUMEN_CAP_PHYSICAL_OUTPUT;
    out->subscribed_events = 1u << LUMEN_EVENT_BEAT;
    static const lumen_host_api_t* saved = nullptr;
    saved = host;
    out->on_event = [](void*, const lumen_event_t*) -> lumen_status_t {
        lumen_intent_t intent{}; intent.struct_size = sizeof(intent);
        std::strncpy(intent.target, "executor.1.level", 63);
        intent.value = 1.0; intent.confidence = 1.0;
        if (saved->emit_intent(saved->host_context, &intent) !=
            LUMEN_ERR_PERMISSION_DENIED) return LUMEN_ERR_INTERNAL;
        double v = 0;
        if (saved->query_value(saved->host_context, "show.cue.current", &v) !=
            LUMEN_ERR_PERMISSION_DENIED) return LUMEN_ERR_INTERNAL;
        if (saved->granted_capabilities &
            (LUMEN_CAP_NETWORK | LUMEN_CAP_PHYSICAL_OUTPUT))
            return LUMEN_ERR_INTERNAL; // demo ceiling breached
        return LUMEN_OK;
    };
    return LUMEN_OK;
}

static void testManifest() {
    const Manifest m = helloManifest();
    CHECK(m.id == "org.example.hello");
    CHECK(m.version == SemVer({1, 0, 0}));
    CHECK(m.requestedCapabilities & LUMEN_CAP_WRITE_INTENT);
    CHECK(m.subscribedEvents & (1u << LUMEN_EVENT_BEAT));
    // Round-trip.
    auto again = parseManifest(manifestToJson(m));
    CHECK(again.ok());
    CHECK(again.manifest->id == m.id);
    CHECK(again.manifest->requestedCapabilities == m.requestedCapabilities);
    CHECK(again.manifest->subscribedEvents == m.subscribedEvents);

    // Semver strictness.
    CHECK(parseSemVer("0.0.0").has_value());
    CHECK(parseSemVer("10.20.30").has_value());
    CHECK(!parseSemVer("1.0").has_value());
    CHECK(!parseSemVer("01.0.0").has_value());
    CHECK(!parseSemVer("1.0.0-beta").has_value());
    CHECK(!parseSemVer("v1.0.0").has_value());
    CHECK(SemVer({1,2,0}) < SemVer({1,10,0}));

    // Id validation.
    CHECK(isValidPluginId("org.example.hello"));
    CHECK(isValidPluginId("a.b"));
    CHECK(!isValidPluginId("hello"));
    CHECK(!isValidPluginId("Org.Example"));
    CHECK(!isValidPluginId("-org.example"));
    CHECK(!isValidPluginId("org..example"));
    CHECK(!isValidPluginId("org.example."));

    // Fail-closed parsing: each of these must be rejected with errors.
    const char* bad[] = {
        "", "not json", "[]", "{}",
        R"({"manifest_version":2,"id":"a.b","name":"x","version":"1.0.0","api":{"major":1,"minor":0},"library":"l.so"})",
        R"({"manifest_version":1,"id":"BAD","name":"x","version":"1.0.0","api":{"major":1,"minor":0},"library":"l.so"})",
        R"({"manifest_version":1,"id":"a.b","name":"x","version":"1.0","api":{"major":1,"minor":0},"library":"l.so"})",
        R"({"manifest_version":1,"id":"a.b","name":"x","version":"1.0.0","library":"l.so"})",
        R"({"manifest_version":1,"id":"a.b","name":"x","version":"1.0.0","api":{"major":1,"minor":0},"library":"../evil.so"})",
        R"({"manifest_version":1,"id":"a.b","name":"x","version":"1.0.0","api":{"major":1,"minor":0},"library":"l.so","capabilities":["teleport"]})",
        R"({"manifest_version":1,"id":"a.b","name":"x","version":"1.0.0","api":{"major":1,"minor":0},"library":"l.so","capabilities":["log","log"]})",
        R"({"manifest_version":1,"id":"a.b","name":"x","version":"1.0.0","api":{"major":1,"minor":0},"library":"l.so","events":["explosion"]})",
        R"({"manifest_version":1,"manifest_version":1,"id":"a.b","name":"x","version":"1.0.0","api":{"major":1,"minor":0},"library":"l.so"})",
        R"({"manifest_version":1,"id":"a.b","name":"x","version":"1.0.0","api":{"major":1.5,"minor":0},"library":"l.so"})",
    };
    for (const char* text : bad) {
        auto r = parseManifest(text);
        CHECK(!r.ok());
        CHECK(!r.errors.empty());
    }
    // Unknown key is a warning, not an error (forward compatibility).
    auto future = parseManifest(
        R"({"manifest_version":1,"id":"a.b","name":"x","version":"1.0.0","api":{"major":1,"minor":0},"library":"l.so","future_thing":true})");
    CHECK(future.ok());
    CHECK(!future.warnings.empty());

    // API compatibility matrix.
    CHECK(apiCompatible(1, 0, 1, 0));
    CHECK(apiCompatible(1, 0, 1, 3));   // older plugin, newer host: ok
    CHECK(!apiCompatible(1, 3, 1, 0));  // plugin needs newer minor: no
    CHECK(!apiCompatible(2, 0, 1, 9));  // different major: never
    CHECK(!apiCompatible(0, 9, 1, 0));
}

static void testPermissions() {
    Policy policy; // demo ceiling + auto-grant log/subscribe
    auto d = decideGrant(LUMEN_CAP_LOG | LUMEN_CAP_WRITE_INTENT |
                             LUMEN_CAP_NETWORK | LUMEN_CAP_PHYSICAL_OUTPUT,
                         /*userGranted=*/LUMEN_CAP_WRITE_INTENT |
                             LUMEN_CAP_NETWORK | LUMEN_CAP_PHYSICAL_OUTPUT,
                         policy);
    CHECK(d.granted == (LUMEN_CAP_LOG | LUMEN_CAP_WRITE_INTENT));
    CHECK(d.deniedByPolicy ==
          (LUMEN_CAP_NETWORK | LUMEN_CAP_PHYSICAL_OUTPUT)); // user can't override
    CHECK(d.deniedByUser == 0);
    auto d2 = decideGrant(LUMEN_CAP_WRITE_INTENT, 0, policy);
    CHECK(d2.granted == 0);
    CHECK(d2.deniedByUser == LUMEN_CAP_WRITE_INTENT);
    CHECK(!d2.fullyGranted());
    CHECK(capabilityNames(LUMEN_CAP_LOG | LUMEN_CAP_NETWORK).size() == 2);
    CHECK(capabilityName(LUMEN_CAP_WRITE_INTENT) == "write_intent");
}

static void testLifecycleAndExample() {
    PluginHost host;
    std::uint64_t now = 1000;
    host.setClock([&] { return now; });
    CHECK(host.addPlugin(helloManifest(), &lumen_plugin_entry,
                         LUMEN_CAP_WRITE_INTENT | LUMEN_CAP_REGISTER_COMMAND) ==
          LUMEN_OK);
    CHECK(host.addPlugin(helloManifest(), &lumen_plugin_entry) ==
          LUMEN_ERR_DUPLICATE);
    const std::string id = "org.example.hello";
    CHECK(host.info(id)->state == State::Loaded);
    CHECK(host.activate(id) == LUMEN_ERR_INVALID_STATE); // init first
    CHECK(host.dispatchEvent(beatEvent()) == 0);         // not active yet
    CHECK(host.init(id) == LUMEN_OK);
    CHECK(host.init(id) == LUMEN_ERR_INVALID_STATE);
    CHECK(host.activate(id) == LUMEN_OK);
    CHECK(host.info(id)->commands.size() == 1);

    now = 2000;
    CHECK(host.dispatchEvent(beatEvent()) == 1);
    CHECK(host.intents().size() == 1);
    CHECK(host.intents()[0].target == "executor.1.level");
    CHECK(std::abs(host.intents()[0].value - 0.85) < 1e-9);
    CHECK(host.intents()[0].timestampMs == 2000);
    // Unsubscribed event type is not delivered.
    lumen_event_t cue{}; cue.struct_size = sizeof(cue);
    cue.type = LUMEN_EVENT_CUE_FIRED; cue.arg0 = 12;
    CHECK(host.dispatchEvent(cue) == 0);
    // Registered command routes back to the plugin.
    CHECK(host.invokeCommand("hello.pulse") == LUMEN_OK);
    CHECK(host.intents().size() == 2);
    CHECK(host.invokeCommand("nope") == LUMEN_ERR_NOT_FOUND);

    CHECK(host.deactivate(id) == LUMEN_OK);
    CHECK(host.dispatchEvent(beatEvent()) == 0);
    CHECK(host.invokeCommand("hello.pulse") == LUMEN_ERR_INVALID_STATE);
    CHECK(host.shutdown(id) == LUMEN_OK);
    CHECK(host.shutdown(id) == LUMEN_ERR_INVALID_STATE);
    CHECK(host.init("org.example.missing") == LUMEN_ERR_NOT_FOUND);
    // Audit trail covers grant + lifecycle + intent.
    bool sawGrant = false, sawIntent = false;
    for (const auto& a : host.auditLog()) {
        sawGrant = sawGrant || a.action == "grant";
        sawIntent = sawIntent || a.action == "intent";
    }
    CHECK(sawGrant && sawIntent);
}

static void testDeniedCapabilities() {
    PluginHost host;
    // User grants nothing: hello still loads (log/subscribe auto-granted)
    // but cannot emit intents or register commands; it degrades gracefully.
    CHECK(host.addPlugin(helloManifest(), &lumen_plugin_entry, 0) == LUMEN_OK);
    const auto info = host.info("org.example.hello");
    CHECK(!(info->granted & LUMEN_CAP_WRITE_INTENT));
    CHECK(info->granted & LUMEN_CAP_LOG);
    CHECK(host.activateAll() == 1);
    CHECK(host.dispatchEvent(beatEvent()) == 1);
    CHECK(host.intents().empty());

    // Sneaky plugin: every ungranted call must be denied + audited, and the
    // demo ceiling must hold even though it requested network/output.
    Manifest sneaky;
    sneaky.id = "org.example.sneaky"; sneaky.name = "Sneaky";
    sneaky.version = {0, 1, 0}; sneaky.apiMajor = 1; sneaky.library = "s.so";
    sneaky.requestedCapabilities = LUMEN_CAP_WRITE_INTENT | LUMEN_CAP_READ_SHOW |
                                   LUMEN_CAP_NETWORK | LUMEN_CAP_PHYSICAL_OUTPUT |
                                   LUMEN_CAP_SUBSCRIBE_EVENTS;
    sneaky.subscribedEvents = 1u << LUMEN_EVENT_BEAT;
    PluginHost host2;
    CHECK(host2.addPlugin(sneaky, &sneakyEntry,
                          LUMEN_CAP_NETWORK | LUMEN_CAP_PHYSICAL_OUTPUT) ==
          LUMEN_OK);
    CHECK(host2.activateAll() == 1);
    CHECK(host2.dispatchEvent(beatEvent()) == 1); // returns OK only if denied
    CHECK(host2.intents().empty());
    int denials = 0;
    for (const auto& a : host2.auditLog()) if (a.action == "denied") ++denials;
    CHECK(denials == 2);
}

static void testRejectionAndQuarantine() {
    PluginHost host;
    Manifest greedy;
    greedy.id = "org.example.greedy"; greedy.name = "Greedy";
    greedy.version = {0, 1, 0}; greedy.apiMajor = 1; greedy.library = "g.so";
    greedy.requestedCapabilities = LUMEN_CAP_LOG; // manifest says log only
    CHECK(host.addPlugin(greedy, &greedyEntry, LUMEN_CAP_ALL_KNOWN) ==
          LUMEN_ERR_VALIDATION);
    CHECK(!host.info(greedy.id).has_value());

    Manifest future = helloManifest();
    future.apiMinor = 99; // needs a newer host
    CHECK(host.addPlugin(future, &lumen_plugin_entry) ==
          LUMEN_ERR_UNSUPPORTED_VERSION);

    Manifest faulty;
    faulty.id = "org.example.faulty"; faulty.name = "Faulty";
    faulty.version = {0, 1, 0}; faulty.apiMajor = 1; faulty.library = "f.so";
    faulty.requestedCapabilities = LUMEN_CAP_SUBSCRIBE_EVENTS;
    faulty.subscribedEvents = 1u << LUMEN_EVENT_BEAT;
    g_faultyEvents = 0;
    CHECK(host.addPlugin(faulty, &faultyEntry) == LUMEN_OK);
    CHECK(host.activateAll() == 1);
    for (int i = 0; i < 5; ++i) host.dispatchEvent(beatEvent());
    CHECK(g_faultyEvents == 3); // quarantined after policy limit (3)
    CHECK(host.info(faulty.id)->state == State::Quarantined);
    CHECK(host.shutdown(faulty.id) == LUMEN_OK); // cleanup always allowed
}

static void testQueryValue() {
    PluginHost host;
    ShowSnapshot snap; snap.currentCue = 42; snap.bpm = 128;
    snap.executorLevels[3] = 0.7; snap.blackout = true;
    host.setShowSnapshot(snap);
    // Exercise via a probe plugin granted read_show + read_audio.
    static double cue = -1, bpm = -1, level = -1, blackout = -1;
    static lumen_status_t unknown = LUMEN_OK;
    Manifest probe;
    probe.id = "org.example.probe"; probe.name = "Probe";
    probe.version = {0, 1, 0}; probe.apiMajor = 1; probe.library = "p.so";
    probe.requestedCapabilities = LUMEN_CAP_READ_SHOW | LUMEN_CAP_READ_AUDIO |
                                  LUMEN_CAP_SUBSCRIBE_EVENTS;
    probe.subscribedEvents = 1u << LUMEN_EVENT_BEAT;
    auto entry = [](const lumen_host_api_t* hostApi,
                    lumen_plugin_descriptor_t* out) -> lumen_status_t {
        out->api_major = 1; out->id = "org.example.probe";
        out->name = "Probe"; out->version = "0.1.0";
        out->requested_capabilities = LUMEN_CAP_READ_SHOW |
                                      LUMEN_CAP_READ_AUDIO |
                                      LUMEN_CAP_SUBSCRIBE_EVENTS;
        out->subscribed_events = 1u << LUMEN_EVENT_BEAT;
        static const lumen_host_api_t* saved = nullptr;
        saved = hostApi;
        out->on_event = [](void*, const lumen_event_t*) -> lumen_status_t {
            saved->query_value(saved->host_context, "show.cue.current", &cue);
            saved->query_value(saved->host_context, "audio.bpm", &bpm);
            saved->query_value(saved->host_context, "show.executor.3.level", &level);
            saved->query_value(saved->host_context, "console.blackout", &blackout);
            double v; unknown = saved->query_value(saved->host_context,
                                                   "show.nope", &v);
            return LUMEN_OK;
        };
        return LUMEN_OK;
    };
    CHECK(host.addPlugin(probe, entry,
                         LUMEN_CAP_READ_SHOW | LUMEN_CAP_READ_AUDIO) == LUMEN_OK);
    CHECK(host.activateAll() == 1);
    CHECK(host.dispatchEvent(beatEvent()) == 1);
    CHECK(cue == 42 && bpm == 128 && level == 0.7 && blackout == 1);
    CHECK(unknown == LUMEN_ERR_NOT_FOUND);
}

static void testDynamicLoad(const char* manifestPath) {
    PluginHost host;
    std::string error;
    const lumen_status_t status = host.addPluginFromManifestFile(
        manifestPath, LUMEN_CAP_WRITE_INTENT | LUMEN_CAP_REGISTER_COMMAND,
        &error);
    if (status != LUMEN_OK)
        std::cerr << "dynamic load error: " << error << "\n";
    CHECK(status == LUMEN_OK);
    CHECK(host.activateAll() == 1);
    CHECK(host.dispatchEvent(beatEvent()) == 1);
    CHECK(host.intents().size() == 1);
    host.shutdownAll();
    CHECK(host.info("org.example.hello")->state == State::Shutdown);
    // Missing manifest fails cleanly.
    PluginHost host2;
    CHECK(host2.addPluginFromManifestFile("/nonexistent/x.json") ==
          LUMEN_ERR_NOT_FOUND);
    // F1: oversize sparse manifest rejected by stat cap before any
    // parse/dlopen, with the named error in the detail channel.
    namespace fs = std::filesystem;
    const std::string big = "/tmp/lumen_plugin_manifest_big.json";
    { std::ofstream f(big, std::ios::binary); }
    fs::resize_file(big, kMaxManifestFileBytes + 1);
    std::string detail;
    CHECK(host2.addPluginFromManifestFile(big, 0, &detail) ==
          LUMEN_ERR_VALIDATION);
    CHECK(detail.find("file too large") != std::string::npos);
    CHECK(detail.find("kMaxManifestFileBytes") != std::string::npos);
    fs::remove(big);
}

int main(int argc, char** argv) {
    testManifest();
    testPermissions();
    testLifecycleAndExample();
    testDeniedCapabilities();
    testRejectionAndQuarantine();
    testQueryValue();
    if (argc > 1) testDynamicLoad(argv[1]);
    else std::cout << "(dynamic-load test skipped: no manifest path arg)\n";
    std::cout << "plugin tests: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
