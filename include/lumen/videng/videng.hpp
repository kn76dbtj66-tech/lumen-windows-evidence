// S20.01 Video/media engine — real frame-pipeline architecture, demo scope.
//
// A deterministic CPU raster pipeline graph: sources (procedural pattern,
// solid color, media-library-style clip STUB, capture STUB labelled
// unavailable) -> processing nodes (scale/crop, color adjust, blur/sharpen
// kernels, chroma key, luma key, mix/blend, transform) -> layer stack
// compositing (opacity + blend modes) -> virtual output surfaces with a
// resolution/fps model and frame-pacing/drop statistics.
//
// HONEST LIMITS: no video decoder, no Spout/NDI, no capture device, no GPU,
// no display/DMX/network output. The clip source is a procedural stand-in
// labelled as a stub; the capture source renders "unavailable". This is the
// pipeline architecture a decoder/GPU backend would plug into, proven on a
// small deterministic raster with checksums. Demo/virtual only.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::videng {

struct Pixel { double r = 0, g = 0, b = 0, a = 0; };
struct Raster {
  int w = 64, h = 36;
  std::vector<Pixel> px;  // row-major, size w*h
  Raster() : px(size_t(w) * h) {}
  Raster(int w_, int h_) : w(w_), h(h_), px(size_t(w_) * h_) {}
  Pixel& at(int x, int y) { return px[size_t(y) * w + x]; }
  const Pixel& at(int x, int y) const { return px[size_t(y) * w + x]; }
};

enum class NodeType {
  SourcePattern, SourceColor, SourceClipStub, SourceCaptureStub,
  ScaleCrop, ColorAdjust, Blur, Sharpen, ChromaKey, LumaKey, Mix, Transform
};
enum class BlendMode { Normal, Add, Multiply, Screen, Overlay, Difference };

const char* nodeTypeName(NodeType t);
bool nodeTypeFromName(const std::string& s, NodeType& out);
const char* blendName(BlendMode m);
bool blendFromName(const std::string& s, BlendMode& out);
// Valid parameter ranges (single source of truth for UI + validation).
const std::map<std::string, std::pair<double, double>>& paramRanges();

// Pure pixel math (unit-tested exactly).
double blendChannel(BlendMode m, double dst, double src);
Pixel compositePixel(const Pixel& dst, const Pixel& src, double opacity,
                     BlendMode m);
double chromaAlpha(const Pixel& p, double kr, double kg, double kb,
                   double threshold, double softness);
double lumaAlpha(const Pixel& p, double threshold, double softness,
                 bool invert);
Pixel colorAdjustPixel(const Pixel& p, double brightness, double contrast,
                       double saturation, double gamma);
uint64_t rasterChecksum(const Raster& r);

struct Node {
  int id = 0;
  std::string name;
  NodeType type = NodeType::SourceColor;
  std::vector<int> inputs;               // node ids, arity by type
  std::map<std::string, double> params;  // validated against paramRanges()
  bool enabled = true;
};
struct Layer {
  std::string name;
  int rootNode = -1;
  double opacity = 1.0;
  BlendMode blend = BlendMode::Normal;
  bool visible = true;
};
struct Output {
  std::string name;
  int width = 1920, height = 1080;
  double fps = 60.0;
  bool enabled = true;  // virtual surface only; nothing is transmitted
  double budgetMs() const { return fps > 0 ? 1000.0 / fps : 0.0; }
};
struct Pacing {
  long rendered = 0, dropped = 0, late = 0;
  double lastCostMs = 0, totalCostMs = 0, maxCostMs = 0;
  double avgCostMs() const {
    long n = rendered + late;
    return n ? totalCostMs / n : 0.0;
  }
};

class Engine {
 public:
  Engine() = default;
  static Engine demo();

  // Construction / validation. validate() is the graph gate: unique ids,
  // known inputs, correct arity, acyclic, params in range, layers/outputs
  // sane. Returns "" when valid, else a human-readable reason.
  bool addNode(const Node& n, std::string& err);
  bool addLayer(const Layer& l, std::string& err);
  bool addOutput(const Output& o, std::string& err);
  std::string validate() const;
  const std::vector<Node>& nodes() const { return nodes_; }
  const std::vector<Layer>& layers() const { return layers_; }
  const std::vector<Output>& outputs() const { return outputs_; }
  const Node* findNode(int id) const;

  // Deterministic render of the layer stack at a frame index.
  Raster renderFrame(long frame) const;
  Raster renderNode(int id, long frame) const;  // one node's raster

  // Frame pacing model: present one frame costing costMs against the
  // primary (first enabled) output budget. cost>budget => late, and every
  // whole extra budget period counts as a dropped frame.
  void presentFrame(double costMs);
  const Pacing& pacing() const { return pacing_; }
  long frame() const { return frame_; }
  double primaryBudgetMs() const;

  // Mutations (validated, undoable via JSON snapshots).
  bool setLayer(int i, double opacity, BlendMode blend, bool visible);
  bool moveLayer(int i, int dir);  // dir -1 down / +1 up in the stack
  bool setNodeParam(int id, const std::string& param, double value);
  bool setNodeEnabled(int id, bool enabled);
  bool setOutput(int i, int width, int height, double fps);
  bool applyPreset(int i);  // 0 chroma demo, 1 blend lab, 2 key+soft
  bool undo();
  bool redo();
  const std::string& lastError() const { return error_; }

  // Pipeline/preset JSON persistence. load() is atomic: parse + validate
  // into a temporary engine; on any error (unknown node type, cycle,
  // dangling input, out-of-range param) *this is untouched.
  std::string save() const;
  bool load(const std::string& json);
  std::string stateJson() const;  // UI state incl. preview pixels+checksum

 private:
  std::vector<Node> nodes_;
  std::vector<Layer> layers_;
  std::vector<Output> outputs_;
  Pacing pacing_;
  long frame_ = 0;
  std::string error_;
  std::vector<std::string> undo_, redo_;
  void snapshot();
  Raster evalNode(int id, long frame,
                  std::map<int, Raster>& memo) const;
};

}  // namespace lumen::videng

extern "C" {
void* lumen_videng_create_demo();
void lumen_videng_destroy(void* e);
const char* lumen_videng_state_json(void* e);
const char* lumen_videng_last_error(void* e);
const char* lumen_videng_save(void* e);
int lumen_videng_load(void* e, const char* json);
int lumen_videng_set_layer(void* e, int i, double opacity, int blend,
                           int visible);
int lumen_videng_move_layer(void* e, int i, int dir);
int lumen_videng_set_node_param(void* e, int id, const char* param,
                                double value);
int lumen_videng_set_node_enabled(void* e, int id, int enabled);
int lumen_videng_set_output(void* e, int i, int width, int height,
                            double fps);
int lumen_videng_apply_preset(void* e, int i);
int lumen_videng_tick(void* e, double cost_ms);  // advance frame + pacing
int lumen_videng_undo(void* e);
int lumen_videng_redo(void* e);
}
