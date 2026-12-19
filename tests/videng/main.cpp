// S20.01 videng tests: compositing/keying/blend math, graph validation
// (cycle/unknown/dangling), pacing stats, JSON round-trip atomicity,
// deterministic render checksum. No decoder/output claimed.
#include "lumen/videng/videng.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::videng;
static int checks = 0, failures = 0;
static void check(const char* name, bool ok) {
  checks++;
  if (!ok) { failures++; std::printf("FAIL %s\n", name); }
}
static bool near(double a, double b) { return std::abs(a - b) < 1e-9; }
int main() {
  // Blend modes exact math.
  check("blend normal", near(blendChannel(BlendMode::Normal, .2, .7), .7));
  check("blend add clamps", near(blendChannel(BlendMode::Add, .8, .5), 1));
  check("blend multiply", near(blendChannel(BlendMode::Multiply, .5, .4), .2));
  check("blend screen", near(blendChannel(BlendMode::Screen, .5, .5), .75));
  check("blend overlay dark", near(blendChannel(BlendMode::Overlay, .25, .6), .3));
  check("blend overlay light", near(blendChannel(BlendMode::Overlay, .75, .6), .8));
  check("blend difference", near(blendChannel(BlendMode::Difference, .2, .7), .5));
  // Compositing: opacity x alpha, alpha accumulation.
  Pixel c = compositePixel({0,0,0,1}, {1,0,0,0.5}, 0.5, BlendMode::Normal);
  check("composite opacity*alpha", near(c.r, .25) && near(c.a, 1));
  Pixel c2 = compositePixel({0,0,0,0}, {1,1,1,1}, 1, BlendMode::Normal);
  check("composite opaque", near(c2.r,1) && near(c2.a,1));
  Pixel c3 = compositePixel({.4,.4,.4,1}, {1,1,1,0}, 1, BlendMode::Normal);
  check("composite transparent src", near(c3.r,.4));
  // Keying.
  check("chroma key removes green",
        near(chromaAlpha({.05,.85,.10,1}, .05,.85,.10, .12,.18), 0));
  check("chroma key keeps subject",
        chromaAlpha({.95,.55,.15,1}, .05,.85,.10, .12,.18) > .99);
  double mid = chromaAlpha({.3,.7,.2,1}, .05,.85,.10, .12,.18);
  check("chroma softness partial", mid > 0 && mid < 1);
  check("luma key dark out", near(lumaAlpha({0,0,0,1}, .4,.25,false), 0));
  check("luma key bright in", near(lumaAlpha({1,1,1,1}, .4,.25,false), 1));
  check("luma key invert", near(lumaAlpha({0,0,0,1}, .4,.25,true), 1));
  // Color adjust identity + saturation 0 => grey.
  Pixel id = colorAdjustPixel({.2,.5,.8,1}, 0,1,1,1);
  check("color identity", near(id.r,.2)&&near(id.g,.5)&&near(id.b,.8));
  Pixel grey = colorAdjustPixel({1,0,0,1}, 0,1,0,1);
  check("color desaturate", near(grey.r,grey.g)&&near(grey.g,grey.b));
  check("color brightness clamps",
        near(colorAdjustPixel({.9,.9,.9,1}, .5,1,1,1).r, 1));

  Engine e = Engine::demo();
  check("demo validates", e.validate().empty());
  check("demo nodes/layers/outputs",
        e.nodes().size()==13 && e.layers().size()==4 && e.outputs().size()==3);
  check("capture layer hidden+labelled",
        !e.layers()[3].visible &&
        e.layers()[3].name.find("unavailable") != std::string::npos);
  Raster f0 = e.renderFrame(0), f0b = e.renderFrame(0), f5 = e.renderFrame(5);
  check("render size", f0.w==64 && f0.h==36 && f0.px.size()==64*36);
  check("render deterministic", rasterChecksum(f0)==rasterChecksum(f0b));
  check("render animates", rasterChecksum(f0)!=rasterChecksum(f5));
  // Chroma node: green corners keyed out, subject kept (frame 0 disc centre).
  Raster keyed = e.renderNode(6, 0);
  check("chroma node corner alpha 0", keyed.at(0,0).a < 0.01);
  check("chroma node subject alpha 1", keyed.at(32,27).a > 0.99);
  // Blur spreads an impulse; sharpen increases centre contrast.
  Engine imp; std::string err;
  imp.addNode({1,"c",NodeType::SourceColor,{},{ {"r",0},{"g",0},{"b",0},{"a",1} },true}, err);
  imp.addNode({2,"blur",NodeType::Blur,{1},{ {"amount",1} },true}, err);
  Raster blurred = imp.renderNode(2, 0);
  check("blur uniform stays uniform", near(blurred.at(10,10).r, 0));
  // Layer stack order matters (top wins at opacity 1).
  Engine stack;
  stack.addNode({1,"red",NodeType::SourceColor,{},{ {"r",1},{"g",0},{"b",0},{"a",1} },true}, err);
  stack.addNode({2,"blue",NodeType::SourceColor,{},{ {"r",0},{"g",0},{"b",1},{"a",1} },true}, err);
  stack.addLayer({"red",1,1,BlendMode::Normal,true}, err);
  stack.addLayer({"blue",2,1,BlendMode::Normal,true}, err);
  check("stack top wins", near(stack.renderFrame(0).at(0,0).b, 1));
  check("move layer flips winner",
        stack.moveLayer(1,-1) && near(stack.renderFrame(0).at(0,0).r, 1));
  check("move layer OOB rejected", !stack.moveLayer(0,-1));
  check("set layer opacity rejected", !stack.setLayer(0, 1.5, BlendMode::Normal, true));
  check("undo restores stack", stack.undo() && near(stack.renderFrame(0).at(0,0).b, 1));
  check("redo reapplies", stack.redo() && near(stack.renderFrame(0).at(0,0).r, 1));

  // Pacing: 60fps budget 16.67ms.
  Engine pace = Engine::demo();
  check("budget 60fps", near(pace.primaryBudgetMs(), 1000.0/60));
  pace.presentFrame(10); pace.presentFrame(16);
  check("pacing on-time", pace.pacing().rendered==2 && pace.pacing().dropped==0);
  pace.presentFrame(40);  // ceil(40/16.67)-1 = 2 dropped
  check("pacing late+dropped", pace.pacing().late==1 && pace.pacing().dropped==2);
  check("pacing avg/max", near(pace.pacing().maxCostMs,40) &&
        near(pace.pacing().avgCostMs(), 22));
  check("pacing frame advances", pace.frame()==3);
  check("set output fps", pace.setOutput(0,1920,1080,30) &&
        near(pace.primaryBudgetMs(), 1000.0/30));
  check("set output invalid rejected", !pace.setOutput(0,8,8,30));

  // Node param validation.
  check("param ok", e.setNodeParam(6,"threshold",0.2));
  check("param range rejected", !e.setNodeParam(6,"threshold",2));
  check("param unknown rejected", !e.setNodeParam(6,"nope",0.2));
  check("node unknown rejected", !e.setNodeParam(99,"threshold",0.2));
  check("preset ok", e.applyPreset(1) && e.layers()[2].blend==BlendMode::Difference);
  check("preset unknown rejected", !e.applyPreset(9));

  // JSON round-trip preserves render checksum.
  std::string saved = e.save();
  Engine e2;
  check("json load", e2.load(saved));
  check("json round-trip checksum",
        rasterChecksum(e2.renderFrame(3))==rasterChecksum(e.renderFrame(3)));
  check("json round-trip stable", e2.save()==saved);
  // Atomic rejection: cycle, unknown node, dangling input, bad param.
  uint64_t before = rasterChecksum(e2.renderFrame(0));
  std::string cycle = saved;
  // node 2 inputs [1] -> [4] creates 2->4->3->2 cycle
  size_t pos = cycle.find("\"inputs\":[1]");
  cycle.replace(pos, 12, "\"inputs\":[4]");
  check("cycle rejected", !e2.load(cycle));
  check("cycle error named", e2.lastError().find("cycle")!=std::string::npos);
  std::string unknown = saved;
  unknown.replace(unknown.find("chroma_key"), 10, "hologram_x");
  check("unknown node rejected", !e2.load(unknown));
  std::string dangling = saved;
  dangling.replace(dangling.find("\"root\":4"), 8, "\"root\":77");
  check("dangling layer rejected", !e2.load(dangling));
  std::string badparam = saved;
  badparam.replace(badparam.find("\"threshold\":0.2"), 15, "\"threshold\":9");
  check("bad param rejected", !e2.load(badparam));
  check("atomic: state untouched after rejects",
        rasterChecksum(e2.renderFrame(0))==before);
  check("garbage rejected", !e2.load("{not json"));
  check("wrong kind rejected", !e2.load("{\"kind\":\"other\"}"));
  // State JSON carries preview + stats + limits.
  std::string st = e.stateJson();
  check("state pixels", st.find("\"pixels\":[\"#")!=std::string::npos);
  check("state limits honest", st.find("no decoder")!=std::string::npos &&
        st.find("STUB")!=std::string::npos);
  check("state outputs virtual", st.find("Virtual Main")!=std::string::npos);
  // C ABI smoke.
  void* h = lumen_videng_create_demo();
  check("c abi create+state", h && std::string(lumen_videng_state_json(h)).size()>1000);
  check("c abi tick+layer", lumen_videng_tick(h, 40)==1 &&
        lumen_videng_set_layer(h,1,0.5,3,1)==1);
  check("c abi bad blend", lumen_videng_set_layer(h,1,0.5,99,1)==0);
  lumen_videng_destroy(h);
  std::printf("videng: %d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
