// LUMEN stage3 — layer stack. Demo/visualization only.
#include "lumen/stage3/layers.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::stage3 {
namespace {
std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower((unsigned char)c));
  return s;
}
std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace((unsigned char)s[a])) ++a;
  while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
  return s.substr(a, b - a);
}
bool contains(const std::string& hay, const char* needle) {
  return hay.find(needle) != std::string::npos;
}
} // namespace

const char* toString(LayerKind k) {
  switch (k) {
    case LayerKind::Venue: return "venue";
    case LayerKind::Stage: return "stage";
    case LayerKind::Truss: return "truss";
    case LayerKind::Fixtures: return "fixtures";
    case LayerKind::LedVideo: return "ledvideo";
    case LayerKind::Annotations: return "annotations";
    case LayerKind::Measurements: return "measurements";
    case LayerKind::PrintOnly: return "printonly";
    case LayerKind::Custom: return "custom";
  }
  return "custom";
}
std::optional<LayerKind> layerKindFromString(const std::string& sIn) {
  std::string s = lower(trim(sIn));
  for (auto k : {LayerKind::Venue, LayerKind::Stage, LayerKind::Truss, LayerKind::Fixtures,
                 LayerKind::LedVideo, LayerKind::Annotations, LayerKind::Measurements,
                 LayerKind::PrintOnly, LayerKind::Custom})
    if (s == toString(k)) return k;
  if (s == "palco") return LayerKind::Stage;
  if (s == "americane" || s == "strutture") return LayerKind::Truss;
  if (s == "fari" || s == "proiettori") return LayerKind::Fixtures;
  if (s == "annotazioni" || s == "note") return LayerKind::Annotations;
  if (s == "misure") return LayerKind::Measurements;
  if (s == "led" || s == "video") return LayerKind::LedVideo;
  return std::nullopt;
}

LayerStack LayerStack::standard() {
  LayerStack st;
  auto add = [&](const char* name, LayerKind kind, ColorRgb color, bool printable = true) {
    Layer l; l.name = name; l.kind = kind; l.color = color; l.printable = printable;
    st.addLayer(l);
  };
  add("Venue", LayerKind::Venue, {0.45, 0.47, 0.55});
  add("Stage", LayerKind::Stage, {0.35, 0.36, 0.42});
  add("Truss", LayerKind::Truss, {0.85, 0.65, 0.20});
  add("Fixtures", LayerKind::Fixtures, {0.39, 0.40, 0.95});
  add("LED/Video", LayerKind::LedVideo, {0.75, 0.30, 0.85});
  add("Annotations", LayerKind::Annotations, {0.95, 0.85, 0.30});
  add("Measurements", LayerKind::Measurements, {0.13, 0.83, 0.93}, false);
  add("Print Only", LayerKind::PrintOnly, {0.90, 0.90, 0.90});
  st.undo_.clear(); st.redo_.clear(); // construction is not an undoable edit
  return st;
}

LayerStack::Snapshot LayerStack::snap() const { return {layers_, items_, presets_, nextId_}; }
void LayerStack::restore(const Snapshot& s) {
  layers_ = s.layers; items_ = s.items; presets_ = s.presets; nextId_ = s.nextId;
}
void LayerStack::pushUndo() {
  undo_.push_back(snap());
  if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
  redo_.clear();
}
bool LayerStack::undo() {
  if (undo_.empty()) return false;
  redo_.push_back(snap());
  restore(undo_.back()); undo_.pop_back();
  return true;
}
bool LayerStack::redo() {
  if (redo_.empty()) return false;
  undo_.push_back(snap());
  restore(redo_.back()); redo_.pop_back();
  return true;
}

Layer* LayerStack::findMut(std::uint64_t id) {
  for (auto& l : layers_) if (l.id == id) return &l;
  return nullptr;
}
const Layer* LayerStack::find(std::uint64_t id) const {
  for (const auto& l : layers_) if (l.id == id) return &l;
  return nullptr;
}
const Layer* LayerStack::findByName(const std::string& name) const {
  std::string q = lower(trim(name));
  for (const auto& l : layers_) if (lower(l.name) == q) return &l;
  return nullptr;
}
std::vector<const Layer*> LayerStack::layersInDrawOrder() const {
  std::vector<const Layer*> out;
  for (const auto& l : layers_) out.push_back(&l);
  std::sort(out.begin(), out.end(), [](const Layer* a, const Layer* b) {
    return a->order != b->order ? a->order < b->order : a->id < b->id;
  });
  return out;
}
std::vector<const Layer*> LayerStack::searchLayers(const std::string& query) const {
  std::string q = lower(query);
  std::vector<const Layer*> out;
  for (const Layer* l : layersInDrawOrder())
    if (q.empty() || lower(l->name).find(q) != std::string::npos ||
        std::string(toString(l->kind)).find(q) != std::string::npos)
      out.push_back(l);
  return out;
}

std::optional<std::uint64_t> LayerStack::addLayer(Layer layer, std::string* error) {
  layer.name = trim(layer.name);
  if (layer.name.empty()) { if (error) *error = "layer name is empty"; return std::nullopt; }
  if (findByName(layer.name)) { if (error) *error = "duplicate layer name"; return std::nullopt; }
  if (layer.id != 0 && find(layer.id)) { if (error) *error = "duplicate layer id"; return std::nullopt; }
  pushUndo();
  if (layer.id == 0) layer.id = nextId_;
  nextId_ = std::max(nextId_, layer.id + 1);
  int maxOrder = -1;
  for (const auto& l : layers_) maxOrder = std::max(maxOrder, l.order);
  layer.order = maxOrder + 1;
  layer.opacity01 = modules::clamp01(layer.opacity01);
  layers_.push_back(layer);
  return layer.id;
}
bool LayerStack::removeLayer(std::uint64_t id, std::uint64_t fallbackLayerId) {
  if (!find(id) || layers_.size() <= 1) return false;
  if (fallbackLayerId == id) return false;
  if (fallbackLayerId != 0 && !find(fallbackLayerId)) return false;
  pushUndo();
  for (auto& item : items_) if (item.layerId == id) item.layerId = fallbackLayerId;
  layers_.erase(std::remove_if(layers_.begin(), layers_.end(),
                                [&](const Layer& l) { return l.id == id; }),
                layers_.end());
  return true;
}
bool LayerStack::renameLayer(std::uint64_t id, std::string name) {
  name = trim(name);
  Layer* l = findMut(id);
  if (!l || name.empty()) return false;
  const Layer* clash = findByName(name);
  if (clash && clash->id != id) return false;
  pushUndo();
  l->name = std::move(name);
  return true;
}
std::optional<std::uint64_t> LayerStack::duplicateLayer(std::uint64_t id, bool copyItems) {
  const Layer* src = find(id);
  if (!src) return std::nullopt;
  Layer copy = *src; copy.id = 0;
  std::string base = src->name + " copy";
  copy.name = base;
  for (int n = 2; findByName(copy.name); ++n) copy.name = base + " " + std::to_string(n);
  auto newId = addLayer(copy);
  if (!newId) return std::nullopt;
  if (copyItems) {
    // addLayer already pushed undo; item copies belong to the same edit.
    std::vector<LayerItem> copies;
    for (const auto& item : items_)
      if (item.layerId == id) { LayerItem c = item; c.layerId = *newId; copies.push_back(c); }
    // Copied items keep objectId identity out: they need fresh object ids to
    // avoid breaking the upsert-by-objectId invariant, so offset is caller's
    // job in the designer; here we only copy when ids can stay unique by
    // suffixing into a high range.
    std::uint64_t maxObj = 0;
    for (const auto& item : items_) maxObj = std::max(maxObj, item.objectId);
    for (auto& c : copies) { c.objectId = ++maxObj; items_.push_back(c); }
  }
  return newId;
}
bool LayerStack::moveLayerTo(std::uint64_t id, size_t index) {
  auto ordered = layersInDrawOrder();
  size_t from = ordered.size();
  for (size_t i = 0; i < ordered.size(); ++i) if (ordered[i]->id == id) from = i;
  if (from == ordered.size()) return false;
  index = std::min(index, ordered.size() - 1);
  if (index == from) return true;
  pushUndo();
  std::vector<std::uint64_t> ids;
  for (const Layer* l : ordered) ids.push_back(l->id);
  ids.erase(ids.begin() + long(from));
  ids.insert(ids.begin() + long(index), id);
  for (size_t i = 0; i < ids.size(); ++i) findMut(ids[i])->order = int(i);
  return true;
}
bool LayerStack::moveLayer(std::uint64_t id, int delta) {
  auto ordered = layersInDrawOrder();
  for (size_t i = 0; i < ordered.size(); ++i)
    if (ordered[i]->id == id) {
      long target = long(i) + delta;
      if (target < 0 || target >= long(ordered.size())) return false;
      return moveLayerTo(id, size_t(target));
    }
  return false;
}

bool LayerStack::setVisible(std::uint64_t id, bool v) {
  Layer* l = findMut(id); if (!l) return false;
  if (l->visible == v) return true;
  pushUndo(); l->visible = v; return true;
}
bool LayerStack::setLocked(std::uint64_t id, bool v) {
  Layer* l = findMut(id); if (!l) return false;
  if (l->locked == v) return true;
  pushUndo(); l->locked = v; return true;
}
bool LayerStack::setPrintable(std::uint64_t id, bool v) {
  Layer* l = findMut(id); if (!l) return false;
  if (l->printable == v) return true;
  pushUndo(); l->printable = v; return true;
}
bool LayerStack::setOpacity(std::uint64_t id, double opacity01) {
  Layer* l = findMut(id); if (!l || !std::isfinite(opacity01)) return false;
  double v = modules::clamp01(opacity01);
  if (l->opacity01 == v) return true;
  pushUndo(); l->opacity01 = v; return true;
}
bool LayerStack::setColor(std::uint64_t id, ColorRgb c) {
  Layer* l = findMut(id); if (!l) return false;
  pushUndo(); l->color = c.clamped(); return true;
}
void LayerStack::showAll() {
  pushUndo(); for (auto& l : layers_) l.visible = true;
}
void LayerStack::hideAll() {
  pushUndo(); for (auto& l : layers_) l.visible = false;
}
void LayerStack::unlockAll() {
  pushUndo(); for (auto& l : layers_) l.locked = false;
}
bool LayerStack::solo(std::uint64_t id) {
  if (!find(id)) return false;
  pushUndo();
  for (auto& l : layers_) l.visible = l.id == id;
  return true;
}
bool LayerStack::isolate(std::uint64_t id) {
  if (!find(id)) return false;
  pushUndo();
  for (auto& l : layers_)
    l.visible = l.id == id || l.kind == LayerKind::Annotations ||
                l.kind == LayerKind::Measurements;
  return true;
}
bool LayerStack::mergeLayers(std::uint64_t sourceId, std::uint64_t targetId) {
  if (sourceId == targetId || !find(sourceId) || !find(targetId)) return false;
  pushUndo();
  for (auto& item : items_) if (item.layerId == sourceId) item.layerId = targetId;
  layers_.erase(std::remove_if(layers_.begin(), layers_.end(),
                                [&](const Layer& l) { return l.id == sourceId; }),
                layers_.end());
  return true;
}

bool LayerStack::assignItem(LayerItem item) {
  if (item.objectId == 0) return false;
  if (item.layerId != 0 && !find(item.layerId)) return false;
  for (auto& e : items_)
    if (e.objectId == item.objectId) { e = std::move(item); return true; }
  items_.push_back(std::move(item));
  return true;
}
bool LayerStack::unassignItem(std::uint64_t objectId) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (items_[i].objectId == objectId) { items_.erase(items_.begin() + long(i)); return true; }
  return false;
}
bool LayerStack::moveItemToLayer(std::uint64_t objectId, std::uint64_t layerId) {
  if (layerId != 0 && !find(layerId)) return false;
  for (auto& e : items_)
    if (e.objectId == objectId) { e.layerId = layerId; return true; }
  return false;
}
const LayerItem* LayerStack::findItem(std::uint64_t objectId) const {
  for (const auto& e : items_) if (e.objectId == objectId) return &e;
  return nullptr;
}
std::vector<const LayerItem*> LayerStack::itemsInLayer(std::uint64_t layerId) const {
  std::vector<const LayerItem*> out;
  for (const auto& e : items_) if (e.layerId == layerId) out.push_back(&e);
  return out;
}
size_t LayerStack::itemCount(std::uint64_t layerId) const {
  size_t n = 0;
  for (const auto& e : items_) if (e.layerId == layerId) ++n;
  return n;
}
namespace {
bool layerShows(const Layer* l) { return l && l->visible && l->opacity01 > 0; }
} // namespace
std::vector<const LayerItem*> LayerStack::visibleItems() const {
  std::vector<const LayerItem*> out;
  for (const auto& e : items_) if (layerShows(find(e.layerId))) out.push_back(&e);
  return out;
}
std::vector<const LayerItem*> LayerStack::pickableItems() const {
  std::vector<const LayerItem*> out;
  for (const auto& e : items_) {
    const Layer* l = find(e.layerId);
    if (layerShows(l) && !l->locked) out.push_back(&e);
  }
  return out;
}
std::vector<const LayerItem*> LayerStack::printableItems() const {
  std::vector<const LayerItem*> out;
  for (const auto& e : items_) {
    const Layer* l = find(e.layerId);
    if (l && l->visible && l->printable && l->opacity01 > 0) out.push_back(&e);
  }
  return out;
}
bool LayerStack::isItemVisible(std::uint64_t objectId) const {
  const LayerItem* e = findItem(objectId);
  return e && layerShows(find(e->layerId));
}
bool LayerStack::isItemPickable(std::uint64_t objectId) const {
  const LayerItem* e = findItem(objectId);
  if (!e) return false;
  const Layer* l = find(e->layerId);
  return layerShows(l) && !l->locked;
}
Aabb LayerStack::layerBounds(std::uint64_t layerId) const {
  Aabb b;
  for (const auto& e : items_) if (e.layerId == layerId && e.bounds.valid) b.expand(e.bounds);
  return b;
}
Aabb LayerStack::visibleBounds() const {
  Aabb b;
  for (const LayerItem* e : visibleItems()) if (e->bounds.valid) b.expand(e->bounds);
  return b;
}

bool LayerStack::savePreset(std::string name) {
  name = trim(name);
  if (name.empty()) return false;
  LayerPreset p; p.name = name;
  for (const auto& l : layers_) p.entries.push_back({l.id, l.visible, l.locked, l.opacity01});
  for (auto& e : presets_) if (lower(e.name) == lower(name)) { e = p; return true; }
  presets_.push_back(std::move(p));
  return true;
}
bool LayerStack::applyPreset(const std::string& name) {
  for (const auto& p : presets_)
    if (lower(p.name) == lower(trim(name))) {
      pushUndo();
      for (const auto& e : p.entries)
        if (Layer* l = findMut(e.layerId)) {
          l->visible = e.visible; l->locked = e.locked;
          l->opacity01 = modules::clamp01(e.opacity01);
        }
      return true;
    }
  return false;
}
bool LayerStack::removePreset(const std::string& name) {
  for (size_t i = 0; i < presets_.size(); ++i)
    if (lower(presets_[i].name) == lower(trim(name))) {
      presets_.erase(presets_.begin() + long(i)); return true;
    }
  return false;
}
std::vector<std::string> LayerStack::presetNames() const {
  std::vector<std::string> out;
  for (const auto& p : presets_) out.push_back(p.name);
  return out;
}
bool LayerStack::applyBuiltinPreset(const std::string& nameIn) {
  std::string name = lower(trim(nameIn));
  auto kindVisible = [&](LayerKind k) -> std::optional<bool> {
    if (name == "plot" || name == "all") return true;
    if (name == "focus")
      return k == LayerKind::Fixtures || k == LayerKind::Stage ||
             k == LayerKind::Annotations || k == LayerKind::Venue;
    if (name == "rig" || name == "rigging")
      return k == LayerKind::Truss || k == LayerKind::Fixtures ||
             k == LayerKind::Measurements || k == LayerKind::Stage;
    if (name == "print")
      return k != LayerKind::Measurements && k != LayerKind::Annotations;
    if (name == "video")
      return k == LayerKind::LedVideo || k == LayerKind::Stage || k == LayerKind::Venue;
    return std::nullopt;
  };
  if (!kindVisible(LayerKind::Venue).has_value()) return false;
  pushUndo();
  for (auto& l : layers_) l.visible = *kindVisible(l.kind);
  return true;
}

std::vector<LayerDiagnostic> LayerStack::validate() const {
  std::vector<LayerDiagnostic> out;
  for (size_t i = 0; i < layers_.size(); ++i) {
    const Layer& l = layers_[i];
    if (trim(l.name).empty()) out.push_back({"empty-name", "layer has empty name", l.id});
    if (l.opacity01 < 0 || l.opacity01 > 1)
      out.push_back({"opacity-range", "layer '" + l.name + "' opacity out of range", l.id});
    if (l.visible && l.opacity01 == 0)
      out.push_back({"invisible-opacity", "layer '" + l.name + "' visible but opacity 0", l.id});
    if (itemCount(l.id) == 0)
      out.push_back({"empty-layer", "layer '" + l.name + "' has no items", l.id});
    for (size_t j = i + 1; j < layers_.size(); ++j)
      if (lower(layers_[j].name) == lower(l.name))
        out.push_back({"duplicate-name", "duplicate layer name '" + l.name + "'", l.id});
  }
  for (const auto& e : items_)
    if (e.layerId != 0 && !find(e.layerId))
      out.push_back({"orphan-item", "item " + std::to_string(e.objectId) +
                                     " references missing layer", e.objectId});
    else if (e.layerId == 0)
      out.push_back({"unassigned-item", "item " + std::to_string(e.objectId) +
                                        " is not on any layer", e.objectId});
  return out;
}

std::string LayerStack::toJson() const {
  using namespace detail;
  std::string s = "{\"version\":1,\"layers\":[";
  bool first = true;
  for (const Layer* l : layersInDrawOrder()) {
    if (!first) s += ',';
    first = false;
    s += "{\"id\":" + jsonNum(double(l->id)) + ",\"name\":" + jsonStr(l->name) +
         ",\"kind\":" + jsonStr(toString(l->kind)) +
         ",\"color\":[" + jsonNum(l->color.r) + "," + jsonNum(l->color.g) + "," +
         jsonNum(l->color.b) + "],\"visible\":" + (l->visible ? "true" : "false") +
         ",\"locked\":" + (l->locked ? "true" : "false") +
         ",\"printable\":" + (l->printable ? "true" : "false") +
         ",\"opacity\":" + jsonNum(l->opacity01) + ",\"order\":" + jsonNum(l->order) + "}";
  }
  s += "],\"items\":[";
  first = true;
  for (const auto& e : items_) {
    if (!first) s += ',';
    first = false;
    s += "{\"objectId\":" + jsonNum(double(e.objectId)) +
         ",\"layerId\":" + jsonNum(double(e.layerId)) +
         ",\"label\":" + jsonStr(e.label) + ",\"kind\":" + jsonStr(e.kind);
    if (e.bounds.valid)
      s += ",\"bounds\":[" + jsonNum(e.bounds.min.x) + "," + jsonNum(e.bounds.min.y) + "," +
           jsonNum(e.bounds.min.z) + "," + jsonNum(e.bounds.max.x) + "," +
           jsonNum(e.bounds.max.y) + "," + jsonNum(e.bounds.max.z) + "]";
    s += "}";
  }
  s += "],\"presets\":[";
  first = true;
  for (const auto& p : presets_) {
    if (!first) s += ',';
    first = false;
    s += "{\"name\":" + jsonStr(p.name) + ",\"entries\":[";
    bool fe = true;
    for (const auto& e : p.entries) {
      if (!fe) s += ',';
    fe = false;
      s += "{\"layerId\":" + jsonNum(double(e.layerId)) +
           ",\"visible\":" + (e.visible ? "true" : "false") +
           ",\"locked\":" + (e.locked ? "true" : "false") +
           ",\"opacity\":" + jsonNum(e.opacity01) + "}";
    }
    s += "]}";
  }
  return s + "]}";
}
bool LayerStack::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const auto* layers = root->find("layers");
  if (!layers || layers->type != detail::Json::Type::Arr) {
    if (error) *error = "missing layers array";
    return false;
  }
  LayerStack tmp;
  for (const auto& jl : layers->arr) {
    Layer l;
    l.id = std::uint64_t(jl.getNum("id"));
    l.name = jl.getStr("name");
    l.kind = layerKindFromString(jl.getStr("kind", "custom")).value_or(LayerKind::Custom);
    if (const auto* c = jl.find("color"); c && c->arr.size() == 3)
      l.color = {c->arr[0].num, c->arr[1].num, c->arr[2].num};
    l.visible = jl.getBool("visible", true);
    l.locked = jl.getBool("locked");
    l.printable = jl.getBool("printable", true);
    l.opacity01 = jl.getNum("opacity", 1);
    std::string e;
    auto id = tmp.addLayer(l, &e);
    if (!id) { if (error) *error = e; return false; }
    tmp.findMut(*id)->order = int(jl.getNum("order", tmp.find(*id)->order));
  }
  if (const auto* items = root->find("items"); items && items->type == detail::Json::Type::Arr)
    for (const auto& ji : items->arr) {
      LayerItem item;
      item.objectId = std::uint64_t(ji.getNum("objectId"));
      item.layerId = std::uint64_t(ji.getNum("layerId"));
      item.label = ji.getStr("label");
      item.kind = ji.getStr("kind");
      if (const auto* b = ji.find("bounds"); b && b->arr.size() == 6) {
        item.bounds.expand(modules::Vec3{b->arr[0].num, b->arr[1].num, b->arr[2].num});
        item.bounds.expand(modules::Vec3{b->arr[3].num, b->arr[4].num, b->arr[5].num});
      }
      if (!tmp.assignItem(item)) {
        if (error) *error = "item references missing layer or bad id";
    return false;
      }
    }
  if (const auto* presets = root->find("presets");
      presets && presets->type == detail::Json::Type::Arr)
    for (const auto& jp : presets->arr) {
      LayerPreset p; p.name = jp.getStr("name");
      if (const auto* entries = jp.find("entries");
          entries && entries->type == detail::Json::Type::Arr)
        for (const auto& je : entries->arr)
          p.entries.push_back({std::uint64_t(je.getNum("layerId")),
                               je.getBool("visible", true), je.getBool("locked"),
                               je.getNum("opacity", 1)});
      if (!p.name.empty()) tmp.presets_.push_back(std::move(p));
    }
  tmp.undo_.clear(); tmp.redo_.clear();
  *this = std::move(tmp);
  return true;
}

// ------------------------------------------------------------- AI hooks
LayerSuggestion suggestLayerFor(const LayerStack& stack, const std::string& kind,
                                const std::string& label) {
  std::string text = lower(kind + " " + label);
  struct Rule { LayerKind layer; double conf; std::vector<const char*> words; };
  static const std::vector<Rule> rules = {
      {LayerKind::Fixtures, 0.92, {"fixture", "moving", "spot", "wash", "beam", "strobe",
                                    "blinder", "faro", "proiettore", "testa mobile"}},
      {LayerKind::Truss, 0.92, {"truss", "americana", "rigging", "motor", "hoist", "paranco"}},
      {LayerKind::LedVideo, 0.90, {"led", "video", "screen", "schermo"}},
      {LayerKind::Stage, 0.88, {"riser", "pedana", "stage", "palco", "stairs", "scala",
                                 "ramp", "rampa", "backdrop", "fondale", "wing", "quinta"}},
      {LayerKind::Venue, 0.85, {"venue", "wall", "floor", "ceiling", "sala", "parete"}},
      {LayerKind::Measurements, 0.90, {"measure", "misura", "dimension", "quota"}},
      {LayerKind::Annotations, 0.85, {"note", "label", "annotation", "nota", "testo"}},
  };
  for (const Rule& r : rules)
    for (const char* w : r.words)
      if (contains(text, w)) {
        for (const Layer* l : stack.layersInDrawOrder())
          if (l->kind == r.layer)
            return {l->id, l->name, r.conf,
                    std::string("matched '") + w + "' -> " + toString(r.layer) + " layer"};
        return {0, "", r.conf * 0.5,
                std::string("matched '") + w + "' but no " + toString(r.layer) + " layer exists"};
      }
  return {0, "", 0.2, "no keyword match; leave unassigned or pick a custom layer"};
}
std::string explainItemState(const LayerStack& stack, std::uint64_t objectId) {
  const LayerItem* item = stack.findItem(objectId);
  if (!item) return "item " + std::to_string(objectId) + " not found";
  const Layer* l = stack.find(item->layerId);
  if (!l) return "item is unassigned: hidden, not pickable, not printable";
  std::string s = "layer '" + l->name + "': ";
  s += l->visible ? "visible" : "hidden";
  if (l->visible && l->opacity01 == 0) s += " but opacity 0 (effectively hidden)";
  else if (l->opacity01 < 1) s += ", opacity " + std::to_string(int(l->opacity01 * 100)) + "%";
  s += l->locked ? ", locked (not pickable)" : ", unlocked (pickable when visible)";
  s += l->printable ? ", printable" : ", not printable";
  return s;
}
IntentResult applyLayerIntent(LayerStack& stack, const LayerIntent& intent,
                              double minConfidence01) {
  if (intent.confidence01 < minConfidence01)
    return {false, "confidence below threshold; preview only, not applied"};
  bool ok = false;
  switch (intent.kind) {
    case LayerIntentKind::SetVisible: ok = stack.setVisible(intent.layerId, intent.flag); break;
    case LayerIntentKind::SetLocked: ok = stack.setLocked(intent.layerId, intent.flag); break;
    case LayerIntentKind::SetOpacity: ok = stack.setOpacity(intent.layerId, intent.value); break;
    case LayerIntentKind::Solo: ok = stack.solo(intent.layerId); break;
    case LayerIntentKind::ShowAll: stack.showAll(); ok = true; break;
    case LayerIntentKind::ApplyPreset: ok = stack.applyPreset(intent.presetName); break;
  }
  if (!ok) return {false, "intent rejected: unknown layer or preset"};
  return {true, "applied (undoable)" +
                    (intent.rationale.empty() ? std::string() : ": " + intent.rationale)};
}

} // namespace lumen::stage3
