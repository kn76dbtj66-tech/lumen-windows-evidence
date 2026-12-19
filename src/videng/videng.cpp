// S20.01 video/media engine implementation. See videng.hpp for scope and
// honest limits (CPU raster, stubs labelled, no decoder/output).
#include "lumen/videng/videng.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace lumen::videng {
namespace {
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double param(const Node& n, const char* k, double dflt) {
  auto it = n.params.find(k);
  return it == n.params.end() ? dflt : it->second;
}
std::string esc(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if (c >= 0x20) o += c;
  }
  return o;
}
std::string num(double v) {
  char buf[40];
  std::snprintf(buf, sizeof buf, "%.6g", v);
  return buf;
}
}  // namespace

const char* nodeTypeName(NodeType t) {
  switch (t) {
    case NodeType::SourcePattern: return "source_pattern";
    case NodeType::SourceColor: return "source_color";
    case NodeType::SourceClipStub: return "source_clip_stub";
    case NodeType::SourceCaptureStub: return "source_capture_stub";
    case NodeType::ScaleCrop: return "scale_crop";
    case NodeType::ColorAdjust: return "color_adjust";
    case NodeType::Blur: return "blur";
    case NodeType::Sharpen: return "sharpen";
    case NodeType::ChromaKey: return "chroma_key";
    case NodeType::LumaKey: return "luma_key";
    case NodeType::Mix: return "mix";
    case NodeType::Transform: return "transform";
  }
  return "unknown";
}
bool nodeTypeFromName(const std::string& s, NodeType& out) {
  for (int i = 0; i <= int(NodeType::Transform); i++)
    if (s == nodeTypeName(NodeType(i))) { out = NodeType(i); return true; }
  return false;
}
const char* blendName(BlendMode m) {
  switch (m) {
    case BlendMode::Normal: return "normal";
    case BlendMode::Add: return "add";
    case BlendMode::Multiply: return "multiply";
    case BlendMode::Screen: return "screen";
    case BlendMode::Overlay: return "overlay";
    case BlendMode::Difference: return "difference";
  }
  return "normal";
}
bool blendFromName(const std::string& s, BlendMode& out) {
  for (int i = 0; i <= int(BlendMode::Difference); i++)
    if (s == blendName(BlendMode(i))) { out = BlendMode(i); return true; }
  return false;
}
const std::map<std::string, std::pair<double, double>>& paramRanges() {
  static const std::map<std::string, std::pair<double, double>> r = {
      {"pattern", {0, 3}}, {"speed", {0, 4}},
      {"r", {0, 1}}, {"g", {0, 1}}, {"b", {0, 1}}, {"a", {0, 1}},
      {"kr", {0, 1}}, {"kg", {0, 1}}, {"kb", {0, 1}},
      {"zoom", {0.25, 4}}, {"offsetX", {-1, 1}}, {"offsetY", {-1, 1}},
      {"brightness", {-1, 1}}, {"contrast", {0, 2}},
      {"saturation", {0, 2}}, {"gamma", {0.2, 3}},
      {"amount", {0, 1}}, {"threshold", {0, 1}}, {"softness", {0.001, 1}},
      {"invert", {0, 1}}, {"mode", {0, 5}},
      {"tx", {-1, 1}}, {"ty", {-1, 1}}, {"scale", {0.1, 4}},
      {"rotation", {-180, 180}}};
  return r;
}

// ---------------------------------------------------------------- pixel math
double blendChannel(BlendMode m, double d, double s) {
  switch (m) {
    case BlendMode::Normal: return s;
    case BlendMode::Add: return clamp01(d + s);
    case BlendMode::Multiply: return d * s;
    case BlendMode::Screen: return 1 - (1 - d) * (1 - s);
    case BlendMode::Overlay:
      return d < 0.5 ? 2 * d * s : 1 - 2 * (1 - d) * (1 - s);
    case BlendMode::Difference: return std::abs(d - s);
  }
  return s;
}
Pixel compositePixel(const Pixel& dst, const Pixel& src, double opacity,
                     BlendMode m) {
  double a = clamp01(src.a * clamp01(opacity));
  Pixel o;
  o.r = dst.r * (1 - a) + blendChannel(m, dst.r, src.r) * a;
  o.g = dst.g * (1 - a) + blendChannel(m, dst.g, src.g) * a;
  o.b = dst.b * (1 - a) + blendChannel(m, dst.b, src.b) * a;
  o.a = dst.a + a * (1 - dst.a);
  return o;
}
double chromaAlpha(const Pixel& p, double kr, double kg, double kb,
                   double threshold, double softness) {
  double dist = std::sqrt((p.r - kr) * (p.r - kr) + (p.g - kg) * (p.g - kg) +
                          (p.b - kb) * (p.b - kb)) /
                std::sqrt(3.0);
  return clamp01((dist - threshold) / std::max(softness, 1e-6)) * p.a;
}
double lumaAlpha(const Pixel& p, double threshold, double softness,
                 bool invert) {
  double luma = 0.2126 * p.r + 0.7152 * p.g + 0.0722 * p.b;
  double a = clamp01((luma - threshold) / std::max(softness, 1e-6));
  return (invert ? 1 - a : a) * p.a;
}
Pixel colorAdjustPixel(const Pixel& p, double brightness, double contrast,
                       double saturation, double gamma) {
  auto adj = [&](double v) {
    v = (v - 0.5) * contrast + 0.5 + brightness;
    return clamp01(std::pow(clamp01(v), 1.0 / std::max(gamma, 0.01)));
  };
  Pixel o{adj(p.r), adj(p.g), adj(p.b), p.a};
  double luma = 0.2126 * o.r + 0.7152 * o.g + 0.0722 * o.b;
  o.r = clamp01(luma + (o.r - luma) * saturation);
  o.g = clamp01(luma + (o.g - luma) * saturation);
  o.b = clamp01(luma + (o.b - luma) * saturation);
  return o;
}
uint64_t rasterChecksum(const Raster& r) {
  uint64_t h = 1469598103934665603ull;  // FNV-1a over quantized RGBA
  for (const Pixel& p : r.px)
    for (double v : {p.r, p.g, p.b, p.a}) {
      h ^= uint64_t(std::lround(clamp01(v) * 255));
      h *= 1099511628211ull;
    }
  return h;
}

// ------------------------------------------------------------------- sources
namespace {
Raster sourcePattern(const Node& n, long frame) {
  Raster out;
  int pattern = int(std::lround(param(n, "pattern", 0)));
  double t = frame * 0.02 * param(n, "speed", 1);
  for (int y = 0; y < out.h; y++)
    for (int x = 0; x < out.w; x++) {
      double u = double(x) / (out.w - 1), v = double(y) / (out.h - 1);
      Pixel p;
      if (pattern == 0) {        // gradient sweep
        p = {clamp01(u + 0.2 * std::sin(t)), clamp01(v),
             clamp01(1 - u * 0.7), 1};
      } else if (pattern == 1) { // color bars
        static const double bars[7][3] = {{.75,.75,.75},{.75,.75,0},{0,.75,.75},
            {0,.75,0},{.75,0,.75},{.75,0,0},{0,0,.75}};
        int i = std::min(6, int(u * 7));
        p = {bars[i][0], bars[i][1], bars[i][2], 1};
      } else if (pattern == 2) { // checker
        double c = ((x / 8 + y / 8) % 2) ? 0.9 : 0.1;
        p = {c, c, c, 1};
      } else {                   // plasma
        double s = 0.5 + 0.5 * std::sin(6 * u + t) * std::cos(5 * v - t);
        p = {s, clamp01(0.5 + 0.5 * std::sin(4 * (u + v) + t)), 1 - s, 1};
      }
      out.at(x, y) = p;
    }
  return out;
}
Raster sourceClipStub(const Node& n, long frame) {
  // Media-library-style clip STUB: procedural stand-in (green-screen scene
  // with a moving disc) so keying/compositing are provable. No decoder.
  Raster out;
  double t = frame * 0.03 * param(n, "speed", 1);
  double cx = 0.5 + 0.32 * std::sin(t), cy = 0.5 + 0.25 * std::cos(t * 1.3);
  for (int y = 0; y < out.h; y++)
    for (int x = 0; x < out.w; x++) {
      double u = double(x) / out.w, v = double(y) / out.h;
      double d = std::hypot((u - cx) * 1.78, v - cy);
      out.at(x, y) = d < 0.22 ? Pixel{0.95, 0.55, 0.15, 1}   // subject
                              : Pixel{0.05, 0.85, 0.10, 1};  // green screen
    }
  return out;
}
Raster sourceCaptureStub() {
  // Capture STUB: no device exists in demo scope — labelled unavailable
  // magenta/black checker at low alpha, never presented as a real feed.
  Raster out;
  for (int y = 0; y < out.h; y++)
    for (int x = 0; x < out.w; x++) {
      bool on = ((x / 8 + y / 8) % 2) == 0;
      out.at(x, y) = on ? Pixel{0.8, 0.1, 0.8, 0.35} : Pixel{0, 0, 0, 0.35};
    }
  return out;
}
Pixel sample(const Raster& r, double u, double v) {  // nearest, transparent OOB
  int x = int(std::floor(u * r.w)), y = int(std::floor(v * r.h));
  if (x < 0 || y < 0 || x >= r.w || y >= r.h) return Pixel{};
  return r.at(x, y);
}
Raster kernel3x3(const Raster& in, double center, double edge,
                 double amount) {
  Raster out = in;
  for (int y = 0; y < in.h; y++)
    for (int x = 0; x < in.w; x++) {
      Pixel acc{};
      for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
          int sx = std::clamp(x + dx, 0, in.w - 1);
          int sy = std::clamp(y + dy, 0, in.h - 1);
          double w = (dx == 0 && dy == 0) ? center : edge;
          const Pixel& p = in.at(sx, sy);
          acc.r += p.r * w; acc.g += p.g * w;
          acc.b += p.b * w; acc.a += p.a * w;
        }
      const Pixel& src = in.at(x, y);
      Pixel& o = out.at(x, y);
      o.r = clamp01(src.r + (acc.r - src.r) * amount);
      o.g = clamp01(src.g + (acc.g - src.g) * amount);
      o.b = clamp01(src.b + (acc.b - src.b) * amount);
      o.a = clamp01(src.a + (acc.a - src.a) * amount);
    }
  return out;
}
}  // namespace

Raster Engine::evalNode(int id, long frame,
                        std::map<int, Raster>& memo) const {
  auto it = memo.find(id);
  if (it != memo.end()) return it->second;
  const Node* n = findNode(id);
  Raster out;
  if (!n || !n->enabled) { memo[id] = out; return out; }
  auto in = [&](int i) { return evalNode(n->inputs[i], frame, memo); };
  switch (n->type) {
    case NodeType::SourcePattern: out = sourcePattern(*n, frame); break;
    case NodeType::SourceColor:
      for (Pixel& p : out.px)
        p = {param(*n, "r", 0), param(*n, "g", 0), param(*n, "b", 0),
             param(*n, "a", 1)};
      break;
    case NodeType::SourceClipStub: out = sourceClipStub(*n, frame); break;
    case NodeType::SourceCaptureStub: out = sourceCaptureStub(); break;
    case NodeType::ScaleCrop: {
      Raster s = in(0);
      double zoom = param(*n, "zoom", 1);
      for (int y = 0; y < out.h; y++)
        for (int x = 0; x < out.w; x++) {
          double u = 0.5 + (double(x) / out.w - 0.5) / zoom +
                     param(*n, "offsetX", 0);
          double v = 0.5 + (double(y) / out.h - 0.5) / zoom +
                     param(*n, "offsetY", 0);
          out.at(x, y) = sample(s, u, v);
        }
      break;
    }
    case NodeType::ColorAdjust:
      out = in(0);
      for (Pixel& p : out.px)
        p = colorAdjustPixel(p, param(*n, "brightness", 0),
                             param(*n, "contrast", 1),
                             param(*n, "saturation", 1),
                             param(*n, "gamma", 1));
      break;
    case NodeType::Blur:  // 3x3 box
      out = kernel3x3(in(0), 1.0 / 9, 1.0 / 9, param(*n, "amount", 1));
      break;
    case NodeType::Sharpen:  // unsharp-style kernel: 5c - neighbours
      out = kernel3x3(in(0), 5.0 / 1, -0.5, param(*n, "amount", 0.5) * 0.5);
      break;
    case NodeType::ChromaKey:
      out = in(0);
      for (Pixel& p : out.px)
        p.a = chromaAlpha(p, param(*n, "kr", 0.05), param(*n, "kg", 0.85),
                          param(*n, "kb", 0.10), param(*n, "threshold", 0.12),
                          param(*n, "softness", 0.18));
      break;
    case NodeType::LumaKey:
      out = in(0);
      for (Pixel& p : out.px)
        p.a = lumaAlpha(p, param(*n, "threshold", 0.4),
                        param(*n, "softness", 0.25),
                        param(*n, "invert", 0) > 0.5);
      break;
    case NodeType::Mix: {
      Raster a = in(0), b = in(1);
      double f = param(*n, "amount", 0.5);
      BlendMode m = BlendMode(int(std::lround(param(*n, "mode", 0))));
      for (size_t i = 0; i < out.px.size(); i++)
        out.px[i] = compositePixel(a.px[i], b.px[i], f, m);
      break;
    }
    case NodeType::Transform: {
      Raster s = in(0);
      double sc = param(*n, "scale", 1);
      double rad = param(*n, "rotation", 0) * 3.141592653589793 / 180.0;
      double cs = std::cos(rad), sn = std::sin(rad);
      for (int y = 0; y < out.h; y++)
        for (int x = 0; x < out.w; x++) {
          double du = (double(x) / out.w - 0.5 - param(*n, "tx", 0)) / sc;
          double dv = ((double(y) / out.h - 0.5 - param(*n, "ty", 0)) / sc) *
                      (double(out.h) / out.w);
          double u = 0.5 + du * cs + dv * sn;
          double v = 0.5 + (-du * sn + dv * cs) * (double(out.w) / out.h);
          out.at(x, y) = sample(s, u, v);
        }
      break;
    }
  }
  memo[id] = out;
  return out;
}

Raster Engine::renderNode(int id, long frame) const {
  std::map<int, Raster> memo;
  return evalNode(id, frame, memo);
}
Raster Engine::renderFrame(long frame) const {
  Raster out;
  for (Pixel& p : out.px) p = {0.03, 0.03, 0.05, 1};  // virtual black
  std::map<int, Raster> memo;
  for (const Layer& l : layers_) {  // bottom -> top
    if (!l.visible) continue;
    Raster r = evalNode(l.rootNode, frame, memo);
    for (size_t i = 0; i < out.px.size(); i++)
      out.px[i] = compositePixel(out.px[i], r.px[i], l.opacity, l.blend);
  }
  return out;
}

// ------------------------------------------------------------ graph / demo
const Node* Engine::findNode(int id) const {
  for (const Node& n : nodes_) if (n.id == id) return &n;
  return nullptr;
}
static int arity(NodeType t) {
  if (int(t) <= int(NodeType::SourceCaptureStub)) return 0;
  return t == NodeType::Mix ? 2 : 1;
}
std::string Engine::validate() const {
  std::set<int> ids;
  for (const Node& n : nodes_) {
    if (!ids.insert(n.id).second) return "duplicate node id";
    if (int(n.inputs.size()) != arity(n.type))
      return "node '" + n.name + "' wrong input count";
    for (auto& [k, v] : n.params) {
      auto it = paramRanges().find(k);
      if (it == paramRanges().end()) return "unknown param '" + k + "'";
      if (!std::isfinite(v) || v < it->second.first || v > it->second.second)
        return "param '" + k + "' out of range";
    }
  }
  for (const Node& n : nodes_)
    for (int in : n.inputs)
      if (!ids.count(in)) return "node '" + n.name + "' dangling input";
  // Cycle detection (iterative DFS colouring).
  std::map<int, int> colour;
  for (const Node& start : nodes_) {
    if (colour[start.id]) continue;
    std::vector<std::pair<int, size_t>> stack{{start.id, 0}};
    colour[start.id] = 1;
    while (!stack.empty()) {
      auto& [id, idx] = stack.back();
      const Node* n = findNode(id);
      if (idx < n->inputs.size()) {
        int next = n->inputs[idx++];
        if (colour[next] == 1) return "pipeline cycle detected";
        if (!colour[next]) { colour[next] = 1; stack.push_back({next, 0}); }
      } else { colour[id] = 2; stack.pop_back(); }
    }
  }
  for (const Layer& l : layers_) {
    if (!ids.count(l.rootNode)) return "layer '" + l.name + "' bad root";
    if (l.opacity < 0 || l.opacity > 1) return "layer opacity out of range";
  }
  for (const Output& o : outputs_)
    if (o.width < 16 || o.width > 7680 || o.height < 16 || o.height > 4320 ||
        o.fps < 1 || o.fps > 240)
      return "output '" + o.name + "' resolution/fps out of range";
  return "";
}
bool Engine::addNode(const Node& n, std::string& err) {
  nodes_.push_back(n);
  err = validate();
  // Inputs may be added later during construction; only hard errors reject.
  if (err == "duplicate node id" || err.rfind("unknown param", 0) == 0 ||
      err.find("out of range") != std::string::npos ||
      err.find("wrong input") != std::string::npos) {
    nodes_.pop_back();
    return false;
  }
  err.clear();
  return true;
}
bool Engine::addLayer(const Layer& l, std::string& err) {
  layers_.push_back(l);
  err = validate();
  if (!err.empty()) { layers_.pop_back(); return false; }
  return true;
}
bool Engine::addOutput(const Output& o, std::string& err) {
  outputs_.push_back(o);
  err = validate();
  if (!err.empty()) { outputs_.pop_back(); return false; }
  return true;
}

Engine Engine::demo() {
  Engine e;
  std::string err;
  auto node = [&](int id, const char* name, NodeType t,
                  std::vector<int> in,
                  std::map<std::string, double> p) {
    e.addNode(Node{id, name, t, in, p, true}, err);
  };
  node(1, "Pattern gradient", NodeType::SourcePattern, {},
       {{"pattern", 0}, {"speed", 1}});
  node(2, "Scale/crop", NodeType::ScaleCrop, {1},
       {{"zoom", 1.15}, {"offsetX", 0}, {"offsetY", 0}});
  node(3, "Blur soft", NodeType::Blur, {2}, {{"amount", 0.35}});
  node(4, "Color grade", NodeType::ColorAdjust, {3},
       {{"brightness", 0.02}, {"contrast", 1.08}, {"saturation", 1.15},
        {"gamma", 1}});
  node(5, "Clip stub (no decoder)", NodeType::SourceClipStub, {},
       {{"speed", 1}});
  node(6, "Chroma key", NodeType::ChromaKey, {5},
       {{"kr", 0.05}, {"kg", 0.85}, {"kb", 0.10}, {"threshold", 0.12},
        {"softness", 0.18}});
  node(7, "Sharpen", NodeType::Sharpen, {6}, {{"amount", 0.5}});
  node(8, "Transform", NodeType::Transform, {7},
       {{"tx", 0}, {"ty", 0}, {"scale", 1}, {"rotation", 0}});
  node(9, "Indigo color", NodeType::SourceColor, {},
       {{"r", 0.39}, {"g", 0.40}, {"b", 0.95}, {"a", 1}});
  node(10, "Plasma pattern", NodeType::SourcePattern, {},
       {{"pattern", 3}, {"speed", 0.7}});
  node(11, "Mix screen", NodeType::Mix, {10, 9},
       {{"amount", 0.45}, {"mode", 3}});
  node(12, "Luma key", NodeType::LumaKey, {11},
       {{"threshold", 0.35}, {"softness", 0.3}, {"invert", 0}});
  node(13, "Capture stub (unavailable)", NodeType::SourceCaptureStub, {}, {});
  e.addLayer({"Background pattern", 4, 1.0, BlendMode::Normal, true}, err);
  e.addLayer({"Clip chroma (stub)", 8, 0.95, BlendMode::Normal, true}, err);
  e.addLayer({"Plasma mix + luma", 12, 0.55, BlendMode::Screen, true}, err);
  e.addLayer({"Capture (unavailable)", 13, 0.5, BlendMode::Normal, false},
             err);
  e.addOutput({"Virtual Main", 1920, 1080, 60, true}, err);
  e.addOutput({"Virtual LED wall", 1280, 720, 50, true}, err);
  e.addOutput({"Preview raster", 64, 36, 30, true}, err);
  return e;
}

// ------------------------------------------------------------------ pacing
double Engine::primaryBudgetMs() const {
  for (const Output& o : outputs_)
    if (o.enabled) return o.budgetMs();
  return 1000.0 / 60;
}
void Engine::presentFrame(double costMs) {
  if (!std::isfinite(costMs) || costMs < 0) costMs = 0;
  frame_++;
  pacing_.lastCostMs = costMs;
  pacing_.totalCostMs += costMs;
  pacing_.maxCostMs = std::max(pacing_.maxCostMs, costMs);
  double budget = primaryBudgetMs();
  if (costMs <= budget) {
    pacing_.rendered++;
  } else {
    pacing_.late++;
    pacing_.dropped += long(std::ceil(costMs / budget)) - 1;
  }
}

// --------------------------------------------------------------- mutations
void Engine::snapshot() {
  undo_.push_back(save());
  if (undo_.size() > 64) undo_.erase(undo_.begin());
  redo_.clear();
}
bool Engine::setLayer(int i, double opacity, BlendMode blend, bool visible) {
  if (i < 0 || i >= int(layers_.size()) || opacity < 0 || opacity > 1) {
    error_ = "layer edit out of range";
    return false;
  }
  snapshot();
  layers_[i].opacity = opacity;
  layers_[i].blend = blend;
  layers_[i].visible = visible;
  error_.clear();
  return true;
}
bool Engine::moveLayer(int i, int dir) {
  int j = i + (dir > 0 ? 1 : -1);
  if (i < 0 || i >= int(layers_.size()) || j < 0 ||
      j >= int(layers_.size())) {
    error_ = "layer move out of range";
    return false;
  }
  snapshot();
  std::swap(layers_[i], layers_[j]);
  error_.clear();
  return true;
}
bool Engine::setNodeParam(int id, const std::string& param, double value) {
  auto range = paramRanges().find(param);
  Node* n = nullptr;
  for (Node& c : nodes_) if (c.id == id) n = &c;
  if (!n || range == paramRanges().end() || !std::isfinite(value) ||
      value < range->second.first || value > range->second.second) {
    error_ = "node param rejected (unknown or out of range)";
    return false;
  }
  snapshot();
  n->params[param] = value;
  error_.clear();
  return true;
}
bool Engine::setNodeEnabled(int id, bool enabled) {
  for (Node& n : nodes_)
    if (n.id == id) {
      snapshot();
      n.enabled = enabled;
      error_.clear();
      return true;
    }
  error_ = "unknown node";
  return false;
}
bool Engine::setOutput(int i, int width, int height, double fps) {
  if (i < 0 || i >= int(outputs_.size())) {
    error_ = "output out of range";
    return false;
  }
  Output probe = outputs_[i];
  probe.width = width; probe.height = height; probe.fps = fps;
  Engine tmp = *this;
  tmp.outputs_[i] = probe;
  std::string err = tmp.validate();
  if (!err.empty()) { error_ = err; return false; }
  snapshot();
  outputs_[i] = probe;
  error_.clear();
  return true;
}
bool Engine::applyPreset(int i) {
  if (layers_.size() < 3) { error_ = "preset needs demo layers"; return false; }
  snapshot();
  if (i == 0) {          // chroma demo
    layers_[0].opacity = 1; layers_[0].visible = true;
    layers_[1].opacity = 0.95; layers_[1].visible = true;
    layers_[1].blend = BlendMode::Normal;
    layers_[2].opacity = 0.35; layers_[2].visible = true;
  } else if (i == 1) {   // blend lab
    layers_[1].opacity = 0.8; layers_[1].blend = BlendMode::Overlay;
    layers_[2].opacity = 0.8; layers_[2].blend = BlendMode::Difference;
    layers_[2].visible = true;
  } else if (i == 2) {   // key + soft
    layers_[1].opacity = 1; layers_[1].blend = BlendMode::Screen;
    layers_[2].opacity = 0.65; layers_[2].blend = BlendMode::Add;
    layers_[2].visible = true;
  } else {
    undo_.pop_back();
    error_ = "unknown preset";
    return false;
  }
  error_.clear();
  return true;
}
bool Engine::undo() {
  if (undo_.empty()) { error_ = "nothing to undo"; return false; }
  std::string cur = save(), prev = undo_.back();
  undo_.pop_back();
  if (!load(prev)) return false;
  redo_.push_back(cur);
  return true;
}
bool Engine::redo() {
  if (redo_.empty()) { error_ = "nothing to redo"; return false; }
  std::string cur = save(), next = redo_.back();
  redo_.pop_back();
  if (!load(next)) return false;
  undo_.push_back(cur);
  return true;
}

// --------------------------------------------------------------------- JSON
namespace {
struct Json {
  enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
  bool b = false;
  double num = 0;
  std::string str;
  std::vector<Json> arr;
  std::map<std::string, Json> obj;
  const Json* get(const char* k) const {
    if (kind != Obj) return nullptr;
    auto it = obj.find(k);
    return it == obj.end() ? nullptr : &it->second;
  }
};
struct Parser {
  const char* p;
  bool fail = false;
  void ws() { while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') p++; }
  Json value() {
    ws();
    Json j;
    if (*p == '{') {
      j.kind = Json::Obj; p++; ws();
      if (*p == '}') { p++; return j; }
      while (true) {
        Json k = value();
        if (k.kind != Json::Str) { fail = true; return j; }
        ws();
        if (*p != ':') { fail = true; return j; }
        p++;
        j.obj[k.str] = value();
        ws();
        if (*p == ',') { p++; continue; }
        if (*p == '}') { p++; return j; }
        fail = true; return j;
      }
    }
    if (*p == '[') {
      j.kind = Json::Arr; p++; ws();
      if (*p == ']') { p++; return j; }
      while (true) {
        j.arr.push_back(value());
        ws();
        if (*p == ',') { p++; continue; }
        if (*p == ']') { p++; return j; }
        fail = true; return j;
      }
    }
    if (*p == '"') {
      j.kind = Json::Str; p++;
      while (*p && *p != '"') {
        if (*p == '\\' && p[1]) p++;
        j.str += *p++;
      }
      if (*p != '"') fail = true; else p++;
      return j;
    }
    if (std::string(p, 4) == "true") { j.kind = Json::Bool; j.b = true; p += 4; return j; }
    if (std::string(p, 5) == "false") { j.kind = Json::Bool; p += 5; return j; }
    if (std::string(p, 4) == "null") { p += 4; return j; }
    char* end = nullptr;
    j.num = std::strtod(p, &end);
    if (end == p) { fail = true; return j; }
    j.kind = Json::Num; p = end;
    return j;
  }
};
}  // namespace

std::string Engine::save() const {
  std::string s = "{\"kind\":\"lumen-videng-pipeline\",\"version\":1,\"nodes\":[";
  bool first = true;
  for (const Node& n : nodes_) {
    if (!first) s += ",";
    first = false;
    s += "{\"id\":" + std::to_string(n.id) + ",\"name\":\"" + esc(n.name) +
         "\",\"type\":\"" + nodeTypeName(n.type) + "\",\"inputs\":[";
    for (size_t i = 0; i < n.inputs.size(); i++)
      s += (i ? "," : "") + std::to_string(n.inputs[i]);
    s += "],\"enabled\":" + std::string(n.enabled ? "true" : "false") +
         ",\"params\":{";
    bool pf = true;
    for (auto& [k, v] : n.params) {
      s += (pf ? "" : ",") + std::string("\"") + k + "\":" + num(v);
      pf = false;
    }
    s += "}}";
  }
  s += "],\"layers\":[";
  first = true;
  for (const Layer& l : layers_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":\"" + esc(l.name) + "\",\"root\":" +
         std::to_string(l.rootNode) + ",\"opacity\":" + num(l.opacity) +
         ",\"blend\":\"" + blendName(l.blend) + "\",\"visible\":" +
         (l.visible ? "true" : "false") + "}";
  }
  s += "],\"outputs\":[";
  first = true;
  for (const Output& o : outputs_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":\"" + esc(o.name) + "\",\"width\":" +
         std::to_string(o.width) + ",\"height\":" + std::to_string(o.height) +
         ",\"fps\":" + num(o.fps) + ",\"enabled\":" +
         (o.enabled ? "true" : "false") + "}";
  }
  return s + "]}";
}

bool Engine::load(const std::string& json) {
  Parser parser{json.c_str()};
  Json root = parser.value();
  parser.ws();
  if (parser.fail || *parser.p != '\0' || root.kind != Json::Obj) {
    error_ = "pipeline JSON parse error";
    return false;
  }
  const Json* kind = root.get("kind");
  if (!kind || kind->str != "lumen-videng-pipeline") {
    error_ = "not a lumen-videng pipeline";
    return false;
  }
  Engine tmp;
  const Json* nodes = root.get("nodes");
  const Json* layers = root.get("layers");
  const Json* outputs = root.get("outputs");
  if (!nodes || nodes->kind != Json::Arr || !layers ||
      layers->kind != Json::Arr || !outputs || outputs->kind != Json::Arr) {
    error_ = "pipeline JSON missing nodes/layers/outputs";
    return false;
  }
  for (const Json& jn : nodes->arr) {
    Node n;
    const Json *id = jn.get("id"), *name = jn.get("name"),
               *type = jn.get("type"), *inputs = jn.get("inputs"),
               *params = jn.get("params"), *enabled = jn.get("enabled");
    if (!id || id->kind != Json::Num || !type ||
        !nodeTypeFromName(type->str, n.type)) {
      error_ = "unknown node type rejected";
      return false;
    }
    n.id = int(id->num);
    n.name = name ? name->str : "";
    n.enabled = !enabled || enabled->b;
    if (inputs && inputs->kind == Json::Arr)
      for (const Json& i : inputs->arr) n.inputs.push_back(int(i.num));
    if (params && params->kind == Json::Obj)
      for (auto& [k, v] : params->obj) {
        if (v.kind != Json::Num) { error_ = "param not a number"; return false; }
        n.params[k] = v.num;
      }
    tmp.nodes_.push_back(n);
  }
  for (const Json& jl : layers->arr) {
    Layer l;
    const Json *name = jl.get("name"), *rootId = jl.get("root"),
               *opacity = jl.get("opacity"), *blend = jl.get("blend"),
               *visible = jl.get("visible");
    if (!rootId || !blend || !blendFromName(blend->str, l.blend)) {
      error_ = "layer blend/root rejected";
      return false;
    }
    l.name = name ? name->str : "";
    l.rootNode = int(rootId->num);
    l.opacity = opacity ? opacity->num : 1;
    l.visible = !visible || visible->b;
    tmp.layers_.push_back(l);
  }
  for (const Json& jo : outputs->arr) {
    Output o;
    const Json *name = jo.get("name"), *w = jo.get("width"),
               *h = jo.get("height"), *fps = jo.get("fps"),
               *enabled = jo.get("enabled");
    if (!w || !h || !fps) { error_ = "output fields missing"; return false; }
    o.name = name ? name->str : "";
    o.width = int(w->num); o.height = int(h->num); o.fps = fps->num;
    o.enabled = !enabled || enabled->b;
    tmp.outputs_.push_back(o);
  }
  std::string err = tmp.validate();  // cycle/arity/range gate, atomic
  if (!err.empty()) { error_ = err; return false; }
  tmp.pacing_ = pacing_;
  tmp.frame_ = frame_;
  tmp.undo_ = undo_;
  tmp.redo_ = redo_;
  *this = tmp;
  error_.clear();
  return true;
}

std::string Engine::stateJson() const {
  Raster r = renderFrame(frame_);
  std::string s = "{\"width\":" + std::to_string(r.w) +
                  ",\"height\":" + std::to_string(r.h) +
                  ",\"frame\":" + std::to_string(frame_) +
                  ",\"checksum\":\"" +
                  std::to_string(rasterChecksum(r)) + "\",\"pixels\":[";
  for (size_t i = 0; i < r.px.size(); i++) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "\"#%02x%02x%02x\"",
                  int(std::lround(clamp01(r.px[i].r) * 255)),
                  int(std::lround(clamp01(r.px[i].g) * 255)),
                  int(std::lround(clamp01(r.px[i].b) * 255)));
    s += (i ? "," : "") + std::string(buf);
  }
  s += "],\"layers\":[";
  for (size_t i = 0; i < layers_.size(); i++) {
    const Layer& l = layers_[i];
    s += (i ? "," : "") + std::string("{\"name\":\"") + esc(l.name) +
         "\",\"root\":" + std::to_string(l.rootNode) +
         ",\"opacity\":" + num(l.opacity) + ",\"blend\":\"" +
         blendName(l.blend) + "\",\"visible\":" +
         (l.visible ? "true" : "false") + "}";
  }
  s += "],\"nodes\":[";
  for (size_t i = 0; i < nodes_.size(); i++) {
    const Node& n = nodes_[i];
    s += (i ? "," : "") + std::string("{\"id\":") + std::to_string(n.id) +
         ",\"name\":\"" + esc(n.name) + "\",\"type\":\"" +
         nodeTypeName(n.type) + "\",\"enabled\":" +
         (n.enabled ? "true" : "false") + ",\"inputs\":[";
    for (size_t j = 0; j < n.inputs.size(); j++)
      s += (j ? "," : "") + std::to_string(n.inputs[j]);
    s += "],\"params\":{";
    bool pf = true;
    for (auto& [k, v] : n.params) {
      s += (pf ? "" : ",") + std::string("\"") + k + "\":" + num(v);
      pf = false;
    }
    s += "}}";
  }
  s += "],\"outputs\":[";
  for (size_t i = 0; i < outputs_.size(); i++) {
    const Output& o = outputs_[i];
    s += (i ? "," : "") + std::string("{\"name\":\"") + esc(o.name) +
         "\",\"width\":" + std::to_string(o.width) +
         ",\"height\":" + std::to_string(o.height) +
         ",\"fps\":" + num(o.fps) + ",\"budgetMs\":" + num(o.budgetMs()) +
         ",\"enabled\":" + (o.enabled ? "true" : "false") + "}";
  }
  s += "],\"stats\":{\"rendered\":" + std::to_string(pacing_.rendered) +
       ",\"late\":" + std::to_string(pacing_.late) +
       ",\"dropped\":" + std::to_string(pacing_.dropped) +
       ",\"budgetMs\":" + num(primaryBudgetMs()) +
       ",\"lastCostMs\":" + num(pacing_.lastCostMs) +
       ",\"avgCostMs\":" + num(pacing_.avgCostMs()) +
       ",\"maxCostMs\":" + num(pacing_.maxCostMs) +
       "},\"limits\":\"CPU raster 64x36 · clip/capture STUB · no decoder/"
       "Spout/NDI/GPU · virtual outputs only\"}";
  return s;
}

}  // namespace lumen::videng

// --------------------------------------------------------------------- C ABI
using lumen::videng::BlendMode;
using lumen::videng::Engine;
static Engine* eng(void* e) { return static_cast<Engine*>(e); }
extern "C" {
void* lumen_videng_create_demo() { return new Engine(Engine::demo()); }
void lumen_videng_destroy(void* e) { delete eng(e); }
const char* lumen_videng_state_json(void* e) {
  static thread_local std::string buf;
  buf = e ? eng(e)->stateJson() : "{}";
  return buf.c_str();
}
const char* lumen_videng_last_error(void* e) {
  return e ? eng(e)->lastError().c_str() : "no engine";
}
const char* lumen_videng_save(void* e) {
  static thread_local std::string buf;
  buf = e ? eng(e)->save() : "";
  return buf.c_str();
}
int lumen_videng_load(void* e, const char* json) {
  return e && json && eng(e)->load(json) ? 1 : 0;
}
int lumen_videng_set_layer(void* e, int i, double opacity, int blend,
                           int visible) {
  if (!e || blend < 0 || blend > int(BlendMode::Difference)) return 0;
  return eng(e)->setLayer(i, opacity, BlendMode(blend), visible != 0);
}
int lumen_videng_move_layer(void* e, int i, int dir) {
  return e && eng(e)->moveLayer(i, dir);
}
int lumen_videng_set_node_param(void* e, int id, const char* param,
                                double value) {
  return e && param && eng(e)->setNodeParam(id, param, value);
}
int lumen_videng_set_node_enabled(void* e, int id, int enabled) {
  return e && eng(e)->setNodeEnabled(id, enabled != 0);
}
int lumen_videng_set_output(void* e, int i, int width, int height,
                            double fps) {
  return e && eng(e)->setOutput(i, width, height, fps);
}
int lumen_videng_apply_preset(void* e, int i) {
  return e && eng(e)->applyPreset(i);
}
int lumen_videng_tick(void* e, double cost_ms) {
  if (!e) return 0;
  eng(e)->presentFrame(cost_ms);
  return 1;
}
int lumen_videng_undo(void* e) { return e && eng(e)->undo(); }
int lumen_videng_redo(void* e) { return e && eng(e)->redo(); }
}
