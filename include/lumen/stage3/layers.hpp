#pragma once
// LUMEN stage3 — layer stack depth (Stage Designer).
// Named layers with visibility/lock/opacity/printability, item assignment,
// solo/isolate, reorder, presets (visibility snapshots), undo/redo,
// diagnostics and AI-hook helpers (suggest/explain as data, never mutation
// back doors: intents are validated by applyIntent()).
// Demo/visualization only. No physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage3 {
using modules::Aabb;
using modules::ColorRgb;

enum class LayerKind { Venue, Stage, Truss, Fixtures, LedVideo, Annotations,
                       Measurements, PrintOnly, Custom };
const char* toString(LayerKind k);
std::optional<LayerKind> layerKindFromString(const std::string& s);

struct Layer {
  std::uint64_t id = 0;
  std::string name;
  LayerKind kind = LayerKind::Custom;
  ColorRgb color{0.39, 0.40, 0.95}; // indigo
  bool visible = true;
  bool locked = false;
  bool printable = true;
  double opacity01 = 1.0;
  int order = 0;                    // draw order, ascending = bottom first
};

struct LayerItem {
  std::uint64_t objectId = 0;
  std::uint64_t layerId = 0;
  std::string label;
  std::string kind;                 // free-form: "fixture","truss","riser",...
  Aabb bounds;
};

struct LayerDiagnostic { std::string code; std::string message; std::uint64_t id = 0; };

struct LayerPreset {                // visibility/lock/opacity snapshot by name
  std::string name;
  struct Entry { std::uint64_t layerId; bool visible; bool locked; double opacity01; };
  std::vector<Entry> entries;
};

class LayerStack {
 public:
  // Creates the standard designer stack (Venue..Measurements + PrintOnly).
  static LayerStack standard();

  // --- layers -----------------------------------------------------------
  // Unique name (case-insensitive); returns id or nullopt + error.
  std::optional<std::uint64_t> addLayer(Layer layer, std::string* error = nullptr);
  // Removing a layer moves its items to fallbackLayerId (0 = unassign);
  // refuses when it is the last layer. Undoable.
  bool removeLayer(std::uint64_t id, std::uint64_t fallbackLayerId = 0);
  bool renameLayer(std::uint64_t id, std::string name);       // unique, non-empty
  std::optional<std::uint64_t> duplicateLayer(std::uint64_t id, bool copyItems = false);
  bool moveLayer(std::uint64_t id, int delta);                // reorder in draw order
  bool moveLayerTo(std::uint64_t id, size_t index);
  const Layer* find(std::uint64_t id) const;
  const Layer* findByName(const std::string& name) const;     // ci exact
  std::vector<const Layer*> layersInDrawOrder() const;
  std::vector<const Layer*> searchLayers(const std::string& query) const;
  size_t layerCount() const { return layers_.size(); }

  bool setVisible(std::uint64_t id, bool v);
  bool setLocked(std::uint64_t id, bool v);
  bool setPrintable(std::uint64_t id, bool v);
  bool setOpacity(std::uint64_t id, double opacity01);        // clamped 0..1
  bool setColor(std::uint64_t id, ColorRgb c);
  void showAll(); void hideAll(); void unlockAll();
  // Solo: only this layer visible. Isolate: this + Annotations/Measurements.
  bool solo(std::uint64_t id);
  bool isolate(std::uint64_t id);
  // Merge source into target (items move, source removed). Undoable.
  bool mergeLayers(std::uint64_t sourceId, std::uint64_t targetId);

  // --- items ------------------------------------------------------------
  bool assignItem(LayerItem item);            // upsert by objectId; layer must exist
  bool unassignItem(std::uint64_t objectId);
  bool moveItemToLayer(std::uint64_t objectId, std::uint64_t layerId);
  const LayerItem* findItem(std::uint64_t objectId) const;
  std::vector<const LayerItem*> itemsInLayer(std::uint64_t layerId) const;
  size_t itemCount(std::uint64_t layerId) const;
  // Effective-state queries (the ones the canvas/print actually use).
  std::vector<const LayerItem*> visibleItems() const;   // layer visible, opacity>0
  std::vector<const LayerItem*> pickableItems() const;  // visible + not locked
  std::vector<const LayerItem*> printableItems() const; // visible + printable layer
  bool isItemVisible(std::uint64_t objectId) const;
  bool isItemPickable(std::uint64_t objectId) const;
  Aabb layerBounds(std::uint64_t layerId) const;
  Aabb visibleBounds() const;

  // --- presets ----------------------------------------------------------
  bool savePreset(std::string name);          // upsert by name
  bool applyPreset(const std::string& name);  // unknown layers skipped
  bool removePreset(const std::string& name);
  std::vector<std::string> presetNames() const;
  // Built-in visibility presets over the standard kinds:
  // "Plot" (all), "Focus" (fixtures+stage+annotations), "Rig" (truss+fixtures
  // +measurements), "Print" (printable only, annotations off).
  bool applyBuiltinPreset(const std::string& name);

  // --- undo/redo (bounded snapshots of layers+items+presets) ------------
  bool undo(); bool redo();
  bool canUndo() const { return !undo_.empty(); }
  bool canRedo() const { return !redo_.empty(); }

  // --- diagnostics / persistence ---------------------------------------
  std::vector<LayerDiagnostic> validate() const; // dup names, orphans, empty, opacity
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);

 private:
  struct Snapshot { std::vector<Layer> layers; std::vector<LayerItem> items;
                    std::vector<LayerPreset> presets; std::uint64_t nextId; };
  void pushUndo();
  Snapshot snap() const; void restore(const Snapshot& s);
  Layer* findMut(std::uint64_t id);
  std::vector<Layer> layers_;
  std::vector<LayerItem> items_;
  std::vector<LayerPreset> presets_;
  std::vector<Snapshot> undo_, redo_;
  std::uint64_t nextId_ = 1;
  static constexpr size_t kMaxUndo = 64;
};

// ------------------------------------------------------------- AI hooks
// Read/suggest/explain as pure data. Applying goes through applyLayerIntent,
// which validates and uses the same undoable operations as the UI.
struct LayerSuggestion {
  std::uint64_t layerId = 0; std::string layerName; double confidence01 = 0;
  std::string rationale;
};
// Suggest a layer for an object kind/label ("moving head" -> Fixtures, ...).
LayerSuggestion suggestLayerFor(const LayerStack& stack, const std::string& kind,
                                const std::string& label = "");
// Why is this item (not) visible/pickable/printable? Human-readable chain.
std::string explainItemState(const LayerStack& stack, std::uint64_t objectId);

enum class LayerIntentKind { SetVisible, SetLocked, SetOpacity, Solo, ShowAll, ApplyPreset };
struct LayerIntent {
  LayerIntentKind kind = LayerIntentKind::SetVisible;
  std::uint64_t layerId = 0; bool flag = true; double value = 1.0;
  std::string presetName; double confidence01 = 1.0; std::string rationale;
};
struct IntentResult { bool applied = false; std::string message; };
// Validated, undoable application; rejects unknown layer/preset and
// confidence below minConfidence (AI safety envelope).
IntentResult applyLayerIntent(LayerStack& stack, const LayerIntent& intent,
                              double minConfidence01 = 0.5);

} // namespace lumen::stage3
