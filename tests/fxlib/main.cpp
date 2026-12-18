// S15.02 fxlib tests: catalog/search/instantiate/custom/JSON/eval. Demo only.
#include "lumen/fxlib/fxlib.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::fxlib;
static int checks = 0, fails = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++fails; \
    std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)
static bool near(double a, double b, double eps = 1e-9) { return std::abs(a - b) < eps; }

int main() {
    Library lib;
    // catalog: all required categories, typed ports/params, simulated audio
    CHECK(lib.catalog().size() >= 20);
    for (const char* cat : {"Oscillators", "Noise", "Math", "Color",
                            "Envelope", "Step", "Audio", "Output"}) {
        bool found = false;
        for (const auto& d : lib.catalog()) if (d.category == cat) found = true;
        CHECK(found);
    }
    const NodeTypeDef* sine = lib.findType("osc.sine");
    CHECK(sine && sine->outputs.size() == 1
          && sine->outputs[0].type == PortType::Scalar);
    CHECK(sine && sine->params.size() == 4 && sine->params[0].name == "freq"
          && near(sine->params[0].def, 0.5) && sine->params[0].max == 20);
    const NodeTypeDef* audio = lib.findType("audio.level");
    CHECK(audio && audio->simulated
          && audio->name.find("SIMULATED") != std::string::npos);
    const NodeTypeDef* hsv = lib.findType("color.hsv");
    CHECK(hsv && hsv->outputs[0].type == PortType::Color
          && hsv->inputs[0].type == PortType::Scalar);
    CHECK(lib.findType("nope") == nullptr);

    // search/filter
    CHECK(lib.search("", "All").size() == lib.catalog().size());
    CHECK(lib.search("oscillator", "").size() == 4);
    CHECK(lib.search("", "Color").size() == 5);
    CHECK(lib.search("SIMULATED", "Audio").size() == 2);
    CHECK(lib.search("zzz", "").empty());
    CHECK(lib.search("SINE", "Oscillators").size() == 1);

    // demo graph deterministic eval: sine(0.5Hz)@0.5 = 0.5+0.4 = 0.9
    CHECK(lib.graphNodes().size() == 9 && lib.graphEdges().size() == 6);
    EvalResult ev = lib.evaluate(0.5, 0, 16);
    CHECK(ev.hasDimmer && near(ev.dimmer, 0.9));
    CHECK(ev.hasColor && ev.rgb[2] > ev.rgb[0]);  // hue 0.58 -> blue-ish
    EvalResult ev2 = lib.evaluate(0.5, 0, 16);
    CHECK(near(ev.dimmer, ev2.dimmer) && near(ev.rgb[0], ev2.rgb[0]));
    CHECK(near(lib.evaluate(0.0, 0, 16).dimmer, 0.5));

    // instantiate + typed connect + param validation
    int tri = lib.instantiate("osc.triangle");
    CHECK(tri > 0 && lib.graphNodes().size() == 10);
    CHECK(lib.instantiate("bogus.type") == -1);
    int colOut = lib.instantiate("output.color");
    CHECK(!lib.connect(tri, 0, colOut, 0));  // scalar -> color rejected
    CHECK(lib.lastError().find("type mismatch") != std::string::npos);
    int dimOut = lib.instantiate("output.dimmer");
    CHECK(lib.connect(tri, 0, dimOut, 0));
    CHECK(!lib.connect(tri, 0, tri, 0));  // no input port / self
    int add1 = lib.instantiate("math.add"), add2 = lib.instantiate("math.add");
    CHECK(lib.connect(add1, 0, add2, 0));
    CHECK(!lib.connect(add2, 0, add1, 0));  // cycle
    CHECK(lib.lastError().find("cycle") != std::string::npos);
    CHECK(lib.setParam(tri, "freq", 2.0));
    CHECK(!lib.setParam(tri, "freq", 999));       // out of range
    CHECK(!lib.setParam(tri, "nope", 1));         // unknown param
    int seq = lib.instantiate("step.sequencer");
    CHECK(!lib.setParam(seq, "steps", 4.5));      // integer param
    CHECK(lib.setParam(seq, "steps", 4));
    int dup = lib.duplicateInstance(tri);
    CHECK(dup > 0 && dup != tri);
    CHECK(lib.renameInstance(dup, "Tri copia"));
    CHECK(lib.removeInstance(dup));

    // custom node from demo sine+clamp group
    lib.resetDemo();
    std::vector<int> group;
    for (const auto& n : lib.graphNodes())
        if (n.typeId == "osc.sine" || n.typeId == "math.clamp") group.push_back(n.id);
    std::string cid = lib.saveAsCustom("Pulse wash", group);
    CHECK(!cid.empty() && lib.customs().size() == 1);
    CHECK(lib.customs()[0].nodes.size() == 2 && lib.customs()[0].edges.size() == 1);
    CHECK(lib.customs()[0].outputs.size() == 1
          && lib.customs()[0].outputs[0].type == PortType::Scalar);
    CHECK(lib.saveAsCustom("Pulse wash", group).empty());  // duplicate name
    CHECK(lib.search("pulse", "Custom").size() == 1);
    int customInst = lib.instantiate("custom:" + cid);
    CHECK(customInst > 0);
    int dim2 = lib.instantiate("output.dimmer");
    CHECK(lib.connect(customInst, 0, dim2, 0));
    // custom evaluates like its subgraph (last dimmer output wins: 0.9)
    CHECK(near(lib.evaluate(0.5, 0, 16).dimmer, 0.9));
    CHECK(!lib.deleteCustom(cid));  // instantiated: refused
    CHECK(lib.renameCustom(cid, "Pulse wash 2"));
    std::string cid2 = lib.duplicateCustom(cid);
    CHECK(!cid2.empty() && lib.customs().size() == 2);
    CHECK(lib.deleteCustom(cid2) && lib.customs().size() == 1);
    CHECK(lib.removeInstance(customInst));
    CHECK(lib.deleteCustom(cid) && lib.customs().empty());

    // custom with exposed input: scale node alone (unconnected input)
    int scale = lib.instantiate("math.scale");
    lib.setParam(scale, "factor", 2.0);
    std::string sid = lib.saveAsCustom("Double", {scale});
    CHECK(!sid.empty() && lib.customs()[0].inputs.size() == 1
          && lib.customs()[0].outputs.size() == 1);
    int dbl = lib.instantiate("custom:" + sid);
    int konst = lib.instantiate("math.constant");
    lib.setParam(konst, "value", 0.3);
    int dim3 = lib.instantiate("output.dimmer");
    CHECK(lib.connect(konst, 0, dbl, 0) && lib.connect(dbl, 0, dim3, 0));
    CHECK(near(lib.evaluate(0.5, 0, 16).dimmer, 0.6));  // 0.3*2 via custom

    // JSON round-trip + atomic rejection
    std::string json = lib.saveJson();
    CHECK(json.find("\"format\":\"lumen-fxlib\"") != std::string::npos);
    CHECK(json.find("\"version\":1") != std::string::npos);
    Library lib2;
    CHECK(lib2.loadJson(json));
    CHECK(lib2.customs().size() == 1 && lib2.graphNodes().size() == lib.graphNodes().size());
    CHECK(near(lib2.evaluate(0.5, 0, 16).dimmer, 0.6));
    size_t before = lib2.graphNodes().size();
    CHECK(!lib2.loadJson("garbage") && lib2.graphNodes().size() == before);
    std::string badVersion = json;
    badVersion.replace(badVersion.find("\"version\":1"), 11, "\"version\":2");
    CHECK(!lib2.loadJson(badVersion) && lib2.graphNodes().size() == before);
    std::string badType = json;
    badType.replace(badType.find("osc.sine"), 8, "osc.nope");
    CHECK(!lib2.loadJson(badType));
    CHECK(lib2.lastError().find("unknown node type") != std::string::npos);
    CHECK(lib2.graphNodes().size() == before);  // atomic
    std::string badParam = json;
    size_t fp = badParam.find("\"freq\":");
    badParam.replace(fp, badParam.find(',', fp) - fp, "\"freq\":999");
    CHECK(!lib2.loadJson(badParam) && lib2.graphNodes().size() == before);

    // state/search JSON shape for the bridge
    CHECK(lib.stateJson().find("\"catalog\"") != std::string::npos);
    CHECK(lib.searchJson("sine", "").find("osc.sine") != std::string::npos);

    // C ABI smoke
    void* h = lumen_fxlib_create_demo();
    CHECK(h != nullptr);
    char buf[65536];
    CHECK(lumen_fxlib_state_json(h, buf, sizeof buf) > 100);
    CHECK(lumen_fxlib_instantiate(h, "env.adsr") > 0);
    CHECK(lumen_fxlib_save_as_custom_demo(h, "Demo pulse") == 1);
    CHECK(lumen_fxlib_save_json(h, buf, sizeof buf) > 100);
    CHECK(lumen_fxlib_load_json(h, buf) == 1);
    CHECK(lumen_fxlib_load_json(h, "{}") == 0);
    lumen_fxlib_destroy(h);
    lumen_fxlib_destroy(nullptr);

    std::printf("%s %d/%d checks\n", fails ? "FAIL" : "PASS", checks - fails, checks);
    return fails ? 1 : 0;
}
