// S20.05 genvis tests: determinism, reactivity, crossfade, presets.
#include "lumen/genvis/genvis.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::genvis;
static int total = 0, failed = 0;
#define CHECK(name, cond) do { ++total; \
    if (!(cond)) { ++failed; std::printf("FAIL %s\n", name); } \
    else std::printf("PASS %s\n", name); } while (0)
static double mean(const Frame& f) {
    double s = 0; for (uint8_t c : f.rgb) s += c;
    return f.rgb.empty() ? 0 : s / f.rgb.size();
}
int main() {
    Params p; Bands quiet{0, 0, 0, 0}, loud{1, 1, 1, 1};
    // Determinism: same seed/params/time -> identical checksum, all scenes.
    for (int i = 0; i < kSceneCount; ++i) {
        auto a = renderScene(Scene(i), p, loud, 0.5, 1.25);
        auto b = renderScene(Scene(i), p, loud, 0.5, 1.25);
        CHECK((std::string("determinism ") + sceneName(Scene(i))).c_str(),
              a.checksum() == b.checksum() && a.rgb.size() == 64u * 36 * 3);
        auto c = renderScene(Scene(i), p, loud, 0.5, 1.75);
        CHECK((std::string("animates ") + sceneName(Scene(i))).c_str(),
              c.checksum() != a.checksum());
    }
    Params p2 = p; p2.seed = 99;
    CHECK("seed changes particles",
          renderScene(Scene::Particles, p, quiet, 0, 1).checksum() !=
          renderScene(Scene::Particles, p2, quiet, 0, 1).checksum());
    // Scenes distinct from each other.
    bool distinct = true;
    for (int i = 0; i < kSceneCount; ++i)
        for (int j = i + 1; j < kSceneCount; ++j)
            distinct &= renderScene(Scene(i), p, loud, 0.4, 0.8).checksum() !=
                        renderScene(Scene(j), p, loud, 0.4, 0.8).checksum();
    CHECK("5 scenes pairwise distinct", distinct);
    // Reactivity monotonicity of the mapping.
    bool mono = true; double prevS = -1, prevH = -1, prevV = -1, prevB = -1;
    for (double v = 0; v <= 1.001; v += 0.1) {
        Derived d = derive(p, {v, v, v, v}, v);
        mono &= d.scale > prevS && d.hue > prevH && d.speed > prevV &&
                d.burst > prevB;
        prevS = d.scale; prevH = d.hue; prevV = d.speed; prevB = d.burst;
    }
    CHECK("derived scale/hue/speed/burst monotone in bands", mono);
    Params deaf = p; deaf.reactivity = 0;
    CHECK("reactivity 0 ignores bands",
          derive(deaf, loud, 1).scale == p.scale &&
          derive(deaf, loud, 1).burst == 0);
    CHECK("loud brighter than quiet (spectrum)",
          mean(renderScene(Scene::Spectrum, p, loud, 0.8, 1)) >
          mean(renderScene(Scene::Spectrum, p, quiet, 0, 1)));
    CHECK("beat burst changes frame",
          renderScene(Scene::Particles, p, quiet, 0, 1).checksum() !=
          renderScene(Scene::Particles, p, quiet, 1, 1).checksum());
    // Simulated bands deterministic + in range.
    Bands s1 = simulatedBands(2.5, 124), s2 = simulatedBands(2.5, 124);
    CHECK("simulated bands deterministic/range",
          s1.bass == s2.bass && s1.bass >= 0 && s1.bass <= 1 &&
          s1.level >= 0 && s1.level <= 1);
    // Perf guard: particle budget clamp.
    Params many = p; many.particles = 100000;
    CHECK("particle budget clamp", many.effectiveParticles() == kMaxParticles);
    Params atBudget = p; atBudget.particles = kMaxParticles;
    CHECK("over-budget request renders as budget",
          renderScene(Scene::Particles, many, quiet, 0, 1).checksum() ==
          renderScene(Scene::Particles, atBudget, quiet, 0, 1).checksum());
    // Param validation.
    std::string why; Params bad = p; bad.speed = 99;
    CHECK("invalid params rejected", !bad.valid(why) && !why.empty());
    bad = p; bad.palette = 9;
    CHECK("invalid palette rejected", !bad.valid(why));
    // Crossfade: mid differs from both, end equals direct target.
    Engine a, b;
    a.setSimAudio(false, 124); b.setSimAudio(false, 124);
    a.setBands(quiet); b.setBands(quiet);
    uint64_t startSum = a.render().checksum();
    CHECK("crossfade starts", a.setScene(Scene::Tunnel, 1.0));
    a.tick(0.5);
    uint64_t midSum = a.render().checksum();
    b.setScene(Scene::Tunnel, 0); b.tick(0.5);
    CHECK("crossfade mid != endpoints",
          midSum != startSum && midSum != b.render().checksum() &&
          a.fadeProgress() > 0.49 && a.fadeProgress() < 0.51);
    a.tick(0.5); b.tick(0.5);
    CHECK("crossfade end == direct scene",
          a.fadeProgress() == 1 &&
          a.render().checksum() == b.render().checksum());
    // Beat envelope decay.
    Engine e; e.setSimAudio(false, 124); e.triggerBeat(1);
    double p0 = e.beatPulse(); e.tick(0.2); double p1 = e.beatPulse();
    e.tick(0.5);
    CHECK("beat pulse decays", p0 == 1 && p1 < p0 && e.beatPulse() < p1);
    // Presets: defaults, apply, save/delete, duplicate rejection.
    Engine g;
    CHECK("default preset bank", g.presets().size() == 6);
    CHECK("apply preset", g.applyPreset(3, 0) && g.scene() == Scene::Tunnel &&
          g.params().palette == 1);
    CHECK("save preset", g.savePreset("Mine") && g.presets().size() == 7);
    CHECK("duplicate preset rejected", !g.savePreset("Mine") &&
          g.presets().size() == 7);
    CHECK("delete preset", g.deletePreset(6) && g.presets().size() == 6);
    CHECK("bad preset index rejected", !g.applyPreset(99, 0));
    // JSON round-trip.
    g.setScene(Scene::Ribbon, 0);
    Params gp = g.params(); gp.seed = 1234; gp.reactivity = 1.7;
    g.setParams(gp);
    std::string json = g.saveJson();
    Engine h;
    CHECK("json round-trip", h.loadJson(json) && h.scene() == Scene::Ribbon &&
          h.params().seed == 1234 &&
          std::abs(h.params().reactivity - 1.7) < 1e-9 &&
          h.presets().size() == g.presets().size() &&
          h.render().checksum() == g.render().checksum());
    // Invalid JSON rejected atomically (state unchanged).
    uint64_t before = h.render().checksum();
    size_t bankBefore = h.presets().size();
    CHECK("malformed json rejected", !h.loadJson("{nope"));
    CHECK("wrong format rejected",
          !h.loadJson("{\"format\":\"x\",\"version\":1}"));
    std::string tampered = json;
    auto pos = tampered.find("\"reactivity\":1.7");
    if (pos != std::string::npos) tampered.replace(pos, 16, "\"reactivity\":99");
    CHECK("out-of-range in json rejected", pos != std::string::npos &&
          !h.loadJson(tampered));
    std::string badScene = json;
    pos = badScene.find("\"ribbon\"");
    if (pos != std::string::npos) badScene.replace(pos, 8, "\"nope!!\"");
    CHECK("unknown scene in json rejected", !h.loadJson(badScene));
    CHECK("atomic: state unchanged after failures",
          h.render().checksum() == before &&
          h.presets().size() == bankBefore && h.scene() == Scene::Ribbon);
    // Engine-level validation.
    CHECK("bad bands rejected", !h.setBands({2, 0, 0, 0}));
    CHECK("bad bpm rejected", !h.setSimAudio(true, 999));
    CHECK("bad fade rejected", !h.setScene(Scene::Ribbon, -1));
    // State JSON shape for bridge.
    std::string st = h.stateJson();
    CHECK("state json has frame+checksum+sim label fields",
          st.find("\"frame\":[") != std::string::npos &&
          st.find("\"checksum\":\"") != std::string::npos &&
          st.find("\"simAudio\":") != std::string::npos &&
          st.find("\"particleBudget\":400") != std::string::npos);
    // C ABI smoke.
    void* c = lumen_genvis_create_demo();
    CHECK("C ABI create/state/scene",
          c && std::string(lumen_genvis_state_json(c)).size() > 100 &&
          lumen_genvis_set_scene(c, 2, 0.5) == 1 &&
          lumen_genvis_set_param(c, 3, 1.5) == 1 &&
          lumen_genvis_set_param(c, 3, 99) == 0 &&
          lumen_genvis_set_bands(c, 0.8, 0.5, 0.3) == 1);
    lumen_genvis_tick(c, 0.1); lumen_genvis_beat(c, 1);
    std::string saved = lumen_genvis_save(c);
    CHECK("C ABI save/load", lumen_genvis_load(c, saved.c_str()) == 1 &&
          lumen_genvis_load(c, "junk") == 0);
    lumen_genvis_destroy(c);
    std::printf("%d/%d passed\n", total - failed, total);
    return failed ? 1 : 0;
}
