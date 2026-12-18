// LUMEN prog17 implementation. See include/lumen/prog17/prog17.hpp.
#include "lumen/prog17/prog17.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace lumen::prog17 {
namespace {

constexpr double kPi = 3.14159265358979323846;

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
bool finite(double v) { return std::isfinite(v); }
bool containsText(const std::string& haystack, const std::string& needle) {
    return needle.empty() ||
           lower(haystack).find(lower(needle)) != std::string::npos;
}
double clampRange(double v, double lo, double hi) {
    if (!finite(v)) return lo;
    return std::min(hi, std::max(lo, v));
}
ValueMap sanitiseValues(const ValueMap& values) {
    ValueMap out;
    for (const auto& [fixture, attrs] : values) {
        if (!prog2::validFixture(fixture)) continue;
        for (const auto& [attr, value] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (name.empty() || !finite(value)) continue;
            out[fixture][name] = prog2::clamp01(value);
        }
    }
    return out;
}
std::vector<FixtureId> dedupFixtures(
    const std::vector<FixtureId>& fixtures) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    for (FixtureId id : fixtures)
        if (prog2::validFixture(id) && seen.insert(id).second)
            out.push_back(id);
    return out;
}
template <typename T>
std::optional<int> nextFree(const std::map<int, T>& book, int from) {
    for (int id = std::max(1, from); id < std::numeric_limits<int>::max();
         ++id)
        if (!book.count(id)) return id;
    return std::nullopt;
}
EditReport17 fromReport14(const prog14::EditReport14& r) {
    EditReport17 out;
    out.applied = r.applied;
    out.skippedParked = r.skippedParked;
    out.skippedLocked = r.skippedLocked;
    out.skippedDenied = r.skippedDenied;
    out.skippedOther = r.skippedOther;
    out.removed = r.removed;
    out.shaped = r.shaped;
    out.blind = r.blind;
    return out;
}
EditReport17 fromReport16(const prog16::EditReport16& r) {
    EditReport17 out;
    out.applied = r.applied;
    out.skippedParked = r.skippedParked;
    out.skippedLocked = r.skippedLocked;
    out.skippedDenied = r.skippedDenied;
    out.skippedOther = r.skippedOther;
    out.removed = r.removed;
    out.shaped = r.shaped;
    out.blind = r.blind;
    return out;
}

} // namespace

// ====================================================== value layer stack
std::string blendModeName(BlendMode m) {
    switch (m) {
        case BlendMode::Normal: return "normal";
        case BlendMode::Add: return "add";
        case BlendMode::Multiply: return "multiply";
        case BlendMode::Screen: return "screen";
        case BlendMode::Max: return "max";
        case BlendMode::Min: return "min";
        case BlendMode::Difference: return "difference";
    }
    return "normal";
}
std::optional<BlendMode> blendModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (BlendMode m : {BlendMode::Normal, BlendMode::Add,
                        BlendMode::Multiply, BlendMode::Screen,
                        BlendMode::Max, BlendMode::Min,
                        BlendMode::Difference})
        if (blendModeName(m) == n) return m;
    return std::nullopt;
}
double blendValue(BlendMode mode, double base, double layer,
                  double opacity) {
    double b = prog2::clamp01(base);
    double l = prog2::clamp01(layer);
    double blended = l;
    switch (mode) {
        case BlendMode::Normal: blended = l; break;
        case BlendMode::Add: blended = prog2::clamp01(b + l); break;
        case BlendMode::Multiply: blended = b * l; break;
        case BlendMode::Screen: blended = 1.0 - (1.0 - b) * (1.0 - l); break;
        case BlendMode::Max: blended = std::max(b, l); break;
        case BlendMode::Min: blended = std::min(b, l); break;
        case BlendMode::Difference: blended = std::abs(b - l); break;
    }
    double o = clampRange(opacity, 0.0, 1.0);
    return prog2::clamp01(b + (blended - b) * o);
}

std::size_t ValueLayer::keyCount() const {
    std::size_t n = 0;
    for (const auto& [fixture, attrs] : values) n += attrs.size();
    return n;
}
std::vector<std::string> ValueLayer::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("layer with non-positive id");
    if (trim(name).empty()) problems.push_back("layer with empty name");
    if (!finite(opacity) || opacity < 0.0 || opacity > 1.0)
        problems.push_back("layer opacity outside 0..1: " + name);
    return problems;
}

ValueLayer* LayerBook::findMut(int id) {
    for (ValueLayer& layer : layers_)
        if (layer.id == id) return &layer;
    return nullptr;
}
const ValueLayer* LayerBook::find(int id) const {
    for (const ValueLayer& layer : layers_)
        if (layer.id == id) return &layer;
    return nullptr;
}
const ValueLayer* LayerBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const ValueLayer& layer : layers_)
        if (lower(layer.name) == wanted) return &layer;
    return nullptr;
}
std::optional<std::size_t> LayerBook::indexOf(int id) const {
    for (std::size_t i = 0; i < layers_.size(); ++i)
        if (layers_[i].id == id) return i;
    return std::nullopt;
}
bool LayerBook::prepare(ValueLayer& layer, bool replace, bool force) const {
    layer.name = trim(layer.name);
    if (layer.id <= 0 || layer.name.empty() || !finite(layer.opacity))
        return false;
    layer.opacity = clampRange(layer.opacity, 0.0, 1.0);
    layer.values = sanitiseValues(layer.values);
    if (const ValueLayer* existing = find(layer.id)) {
        if (!replace) return false;
        if (existing->locked && !force) return false;
    }
    if (const ValueLayer* clash = findByName(layer.name))
        if (clash->id != layer.id) return false;
    return true;
}
bool LayerBook::add(ValueLayer layer, bool replace, bool force) {
    return insertAt(layers_.size(), std::move(layer), replace, force);
}
bool LayerBook::insertAt(std::size_t index, ValueLayer layer, bool replace,
                         bool force) {
    if (!prepare(layer, replace, force)) return false;
    if (auto existing = indexOf(layer.id)) {
        layers_[*existing] = std::move(layer);  // replace keeps position
        return true;
    }
    index = std::min(index, layers_.size());
    layers_.insert(layers_.begin() + static_cast<std::ptrdiff_t>(index),
                   std::move(layer));
    return true;
}
bool LayerBook::remove(int id, bool force) {
    auto index = indexOf(id);
    if (!index) return false;
    if (layers_[*index].locked && !force) return false;
    layers_.erase(layers_.begin() + static_cast<std::ptrdiff_t>(*index));
    return true;
}
bool LayerBook::rename(int id, std::string name) {
    ValueLayer* layer = findMut(id);
    name = trim(name);
    if (layer == nullptr || name.empty()) return false;
    if (const ValueLayer* clash = findByName(name))
        if (clash->id != id) return false;
    layer->name = std::move(name);
    return true;
}
bool LayerBook::duplicate(int id, int newId, std::string name) {
    const ValueLayer* source = find(id);
    if (source == nullptr) return false;
    ValueLayer copy = *source;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    copy.solo = false;
    std::size_t at = *indexOf(id) + 1;  // directly above the source
    return insertAt(at, std::move(copy));
}
bool LayerBook::moveLayer(std::size_t from, std::size_t to) {
    if (from >= layers_.size() || to >= layers_.size()) return false;
    if (from == to) return true;
    ValueLayer layer = std::move(layers_[from]);
    layers_.erase(layers_.begin() + static_cast<std::ptrdiff_t>(from));
    layers_.insert(layers_.begin() + static_cast<std::ptrdiff_t>(to),
                   std::move(layer));
    return true;
}
bool LayerBook::moveUp(int id) {
    auto index = indexOf(id);
    if (!index || *index + 1 >= layers_.size()) return false;
    return moveLayer(*index, *index + 1);
}
bool LayerBook::moveDown(int id) {
    auto index = indexOf(id);
    if (!index || *index == 0) return false;
    return moveLayer(*index, *index - 1);
}
bool LayerBook::setMode(int id, BlendMode mode, bool force) {
    ValueLayer* layer = findMut(id);
    if (layer == nullptr || (layer->locked && !force)) return false;
    layer->mode = mode;
    return true;
}
bool LayerBook::setOpacity(int id, double opacity, bool force) {
    ValueLayer* layer = findMut(id);
    if (layer == nullptr || !finite(opacity) ||
        (layer->locked && !force))
        return false;
    layer->opacity = clampRange(opacity, 0.0, 1.0);
    return true;
}
bool LayerBook::setMuted(int id, bool muted) {
    ValueLayer* layer = findMut(id);
    if (layer == nullptr) return false;
    layer->muted = muted;
    return true;
}
bool LayerBook::setSolo(int id, bool solo) {
    ValueLayer* layer = findMut(id);
    if (layer == nullptr) return false;
    layer->solo = solo;
    return true;
}
bool LayerBook::setLocked(int id, bool locked) {
    ValueLayer* layer = findMut(id);
    if (layer == nullptr) return false;
    layer->locked = locked;
    return true;
}
bool LayerBook::setValues(int id, ValueMap values, bool force) {
    ValueLayer* layer = findMut(id);
    if (layer == nullptr || (layer->locked && !force)) return false;
    layer->values = sanitiseValues(values);
    return true;
}
void LayerBook::clearSolos() {
    for (ValueLayer& layer : layers_) layer.solo = false;
}
std::vector<ValueLayer> LayerBook::search(const std::string& needle) const {
    std::vector<ValueLayer> out;
    for (const ValueLayer& layer : layers_)
        if (containsText(layer.name, needle) ||
            containsText(layer.notes, needle) ||
            containsText(blendModeName(layer.mode), needle))
            out.push_back(layer);
    return out;
}
std::optional<int> LayerBook::nextFreeId(int from) const {
    for (int id = std::max(1, from); id < std::numeric_limits<int>::max();
         ++id)
        if (find(id) == nullptr) return id;
    return std::nullopt;
}
bool LayerBook::contributes(const ValueLayer& layer) const {
    if (layer.muted) return false;
    bool anySolo = false;
    for (const ValueLayer& other : layers_) anySolo = anySolo || other.solo;
    return !anySolo || layer.solo;
}
std::size_t LayerBook::contributingCount() const {
    std::size_t n = 0;
    for (const ValueLayer& layer : layers_)
        if (contributes(layer)) ++n;
    return n;
}
ValueMap LayerBook::composite(const ValueMap& base,
                              bool onlyTouched) const {
    ValueMap out = sanitiseValues(base);
    std::set<std::pair<FixtureId, std::string>> touched;
    for (const ValueLayer& layer : layers_) {
        if (!contributes(layer)) continue;
        for (const auto& [fixture, attrs] : layer.values)
            for (const auto& [attr, value] : attrs) {
                double current = 0.0;
                auto fi = out.find(fixture);
                if (fi != out.end()) {
                    auto ai = fi->second.find(attr);
                    if (ai != fi->second.end()) current = ai->second;
                }
                out[fixture][attr] =
                    blendValue(layer.mode, current, value, layer.opacity);
                touched.insert({fixture, attr});
            }
    }
    if (!onlyTouched) return out;
    ValueMap filtered;
    for (const auto& [fixture, attr] : touched)
        filtered[fixture][attr] = out[fixture][attr];
    return filtered;
}
std::vector<std::string> LayerBook::validate() const {
    std::vector<std::string> problems;
    std::set<int> ids;
    std::set<std::string> names;
    for (const ValueLayer& layer : layers_) {
        for (const std::string& p : layer.validate())
            problems.push_back(p);
        if (!ids.insert(layer.id).second)
            problems.push_back("duplicate layer id " +
                               std::to_string(layer.id));
        if (!names.insert(lower(layer.name)).second)
            problems.push_back("duplicate layer name: " + layer.name);
    }
    return problems;
}
void LayerBook::setAll(std::vector<ValueLayer> layers) {
    layers_.clear();
    for (ValueLayer& layer : layers) add(std::move(layer), true, true);
}

// ================================================================ XY pads
std::string padCornerName(PadCorner c) {
    switch (c) {
        case PadCorner::BottomLeft: return "bottom-left";
        case PadCorner::BottomRight: return "bottom-right";
        case PadCorner::TopLeft: return "top-left";
        case PadCorner::TopRight: return "top-right";
    }
    return "bottom-left";
}
std::optional<PadCorner> padCornerFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (PadCorner c : {PadCorner::BottomLeft, PadCorner::BottomRight,
                        PadCorner::TopLeft, PadCorner::TopRight})
        if (padCornerName(c) == n) return c;
    return std::nullopt;
}
bool XyPad::hasCorners() const {
    for (const ValueMap& corner : corners)
        if (!corner.empty()) return true;
    return false;
}
std::pair<double, double> XyPad::axisValues(double px, double py) const {
    double tx = clampRange(px, 0.0, 1.0);
    double ty = clampRange(py, 0.0, 1.0);
    if (invertX) tx = 1.0 - tx;
    if (invertY) ty = 1.0 - ty;
    return {prog2::clamp01(lowX + tx * (highX - lowX)),
            prog2::clamp01(lowY + ty * (highY - lowY))};
}
std::vector<std::string> XyPad::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("pad with non-positive id");
    if (trim(name).empty()) problems.push_back("pad with empty name");
    if (prog2::normalizeAttr(attrX).empty() ||
        prog2::normalizeAttr(attrY).empty())
        problems.push_back("pad with empty axis attribute: " + name);
    if (prog2::normalizeAttr(attrX) == prog2::normalizeAttr(attrY) &&
        !attrX.empty())
        problems.push_back("pad axes share an attribute: " + name);
    for (double v : {lowX, highX, lowY, highY, x, y})
        if (!finite(v) || v < 0.0 || v > 1.0) {
            problems.push_back("pad range/position outside 0..1: " + name);
            break;
        }
    if (lowX > highX || lowY > highY)
        problems.push_back("pad axis low above high: " + name);
    return problems;
}

XyPad* PadBook::findMut(int id) {
    auto it = pads_.find(id);
    return it == pads_.end() ? nullptr : &it->second;
}
const XyPad* PadBook::find(int id) const {
    auto it = pads_.find(id);
    return it == pads_.end() ? nullptr : &it->second;
}
const XyPad* PadBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, pad] : pads_)
        if (lower(pad.name) == wanted) return &pad;
    return nullptr;
}
bool PadBook::add(XyPad pad, bool replace, bool force) {
    pad.name = trim(pad.name);
    pad.attrX = prog2::normalizeAttr(pad.attrX);
    pad.attrY = prog2::normalizeAttr(pad.attrY);
    if (pad.id <= 0 || pad.name.empty() || pad.attrX.empty() ||
        pad.attrY.empty() || pad.attrX == pad.attrY)
        return false;
    for (double v : {pad.lowX, pad.highX, pad.lowY, pad.highY, pad.x,
                     pad.y})
        if (!finite(v)) return false;
    pad.lowX = clampRange(pad.lowX, 0.0, 1.0);
    pad.highX = clampRange(pad.highX, 0.0, 1.0);
    pad.lowY = clampRange(pad.lowY, 0.0, 1.0);
    pad.highY = clampRange(pad.highY, 0.0, 1.0);
    if (pad.lowX > pad.highX || pad.lowY > pad.highY) return false;
    pad.x = clampRange(pad.x, 0.0, 1.0);
    pad.y = clampRange(pad.y, 0.0, 1.0);
    std::set<FixtureId> scope;
    for (FixtureId fixture : pad.fixtures)
        if (prog2::validFixture(fixture)) scope.insert(fixture);
    pad.fixtures = std::move(scope);
    for (ValueMap& corner : pad.corners) corner = sanitiseValues(corner);
    if (const XyPad* existing = find(pad.id)) {
        if (!replace) return false;
        if (existing->locked && !force) return false;
    }
    if (const XyPad* clash = findByName(pad.name))
        if (clash->id != pad.id) return false;
    pads_[pad.id] = std::move(pad);
    return true;
}
bool PadBook::remove(int id, bool force) {
    const XyPad* pad = find(id);
    if (pad == nullptr || (pad->locked && !force)) return false;
    pads_.erase(id);
    return true;
}
bool PadBook::rename(int id, std::string name) {
    XyPad* pad = findMut(id);
    name = trim(name);
    if (pad == nullptr || name.empty()) return false;
    if (const XyPad* clash = findByName(name))
        if (clash->id != id) return false;
    pad->name = std::move(name);
    return true;
}
bool PadBook::duplicate(int id, int newId, std::string name) {
    const XyPad* source = find(id);
    if (source == nullptr) return false;
    XyPad copy = *source;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
bool PadBook::setPosition(int id, double x, double y, bool force) {
    XyPad* pad = findMut(id);
    if (pad == nullptr || !finite(x) || !finite(y) ||
        (pad->locked && !force))
        return false;
    pad->x = clampRange(x, 0.0, 1.0);
    pad->y = clampRange(y, 0.0, 1.0);
    return true;
}
bool PadBook::nudge(int id, double dx, double dy, bool force) {
    const XyPad* pad = find(id);
    if (pad == nullptr || !finite(dx) || !finite(dy)) return false;
    return setPosition(id, pad->x + dx, pad->y + dy, force);
}
bool PadBook::setCorner(int id, PadCorner corner, ValueMap values,
                        bool force) {
    XyPad* pad = findMut(id);
    if (pad == nullptr || (pad->locked && !force)) return false;
    pad->corners[static_cast<std::size_t>(corner)] =
        sanitiseValues(values);
    return true;
}
bool PadBook::clearCorner(int id, PadCorner corner, bool force) {
    return setCorner(id, corner, {}, force);
}
bool PadBook::setLocked(int id, bool locked) {
    XyPad* pad = findMut(id);
    if (pad == nullptr) return false;
    pad->locked = locked;
    return true;
}
std::vector<XyPad> PadBook::list() const {
    std::vector<XyPad> out;
    for (const auto& [id, pad] : pads_) out.push_back(pad);
    return out;
}
std::vector<XyPad> PadBook::search(const std::string& needle) const {
    std::vector<XyPad> out;
    for (const auto& [id, pad] : pads_)
        if (containsText(pad.name, needle) ||
            containsText(pad.notes, needle) ||
            containsText(pad.attrX, needle) ||
            containsText(pad.attrY, needle))
            out.push_back(pad);
    return out;
}
std::optional<int> PadBook::nextFreeId(int from) const {
    return nextFree(pads_, from);
}
ValueMap PadBook::cornerBlend(int id, double px, double py) const {
    ValueMap out;
    const XyPad* pad = find(id);
    if (pad == nullptr || !finite(px) || !finite(py)) return out;
    double tx = clampRange(px, 0.0, 1.0);
    double ty = clampRange(py, 0.0, 1.0);
    // Bilinear weights: BL, BR, TL, TR.
    std::array<double, 4> w = {(1 - tx) * (1 - ty), tx * (1 - ty),
                               (1 - tx) * ty, tx * ty};
    std::set<std::pair<FixtureId, std::string>> keys;
    for (const ValueMap& corner : pad->corners)
        for (const auto& [fixture, attrs] : corner)
            for (const auto& [attr, value] : attrs)
                keys.insert({fixture, attr});
    for (const auto& [fixture, attr] : keys) {
        double sum = 0.0;
        for (std::size_t c = 0; c < 4; ++c) {
            double value = 0.0;
            auto fi = pad->corners[c].find(fixture);
            if (fi != pad->corners[c].end()) {
                auto ai = fi->second.find(attr);
                if (ai != fi->second.end()) value = ai->second;
            }
            sum += w[c] * value;
        }
        out[fixture][attr] = prog2::clamp01(sum);
    }
    return out;
}
ValueMap PadBook::planAt(int id, const std::vector<FixtureId>& fixtures,
                         std::optional<double> px,
                         std::optional<double> py,
                         bool includeCorners) const {
    ValueMap out;
    const XyPad* pad = find(id);
    if (pad == nullptr) return out;
    double useX = px.value_or(pad->x);
    double useY = py.value_or(pad->y);
    if (!finite(useX) || !finite(useY)) return out;
    std::vector<FixtureId> targets = dedupFixtures(fixtures);
    if (targets.empty())
        targets.assign(pad->fixtures.begin(), pad->fixtures.end());
    std::set<FixtureId> targetSet;
    for (FixtureId fixture : targets)
        if (pad->appliesTo(fixture)) targetSet.insert(fixture);
    if (includeCorners && pad->hasCorners()) {
        ValueMap blend = cornerBlend(id, useX, useY);
        for (const auto& [fixture, attrs] : blend)
            if (targetSet.count(fixture))
                for (const auto& [attr, value] : attrs)
                    out[fixture][attr] = value;
    }
    auto [valueX, valueY] = pad->axisValues(useX, useY);
    for (FixtureId fixture : targetSet) {
        out[fixture][pad->attrX] = valueX;  // axes win over corners
        out[fixture][pad->attrY] = valueY;
    }
    return out;
}
std::vector<std::string> PadBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, pad] : pads_) {
        for (const std::string& p : pad.validate()) problems.push_back(p);
        if (!names.insert(lower(pad.name)).second)
            problems.push_back("duplicate pad name: " + pad.name);
    }
    return problems;
}
void PadBook::setAll(std::map<int, XyPad> all) {
    pads_.clear();
    for (auto& [id, pad] : all) add(std::move(pad), true, true);
}

// ========================================================== formula spread
namespace {

struct FormulaParser {
    const std::string& text;
    FormulaVars vars;
    bool parseOnly = false;
    std::size_t pos = 0;
    std::string error{};
    std::size_t errorPos = 0;
    int depth = 0;

    void fail(const std::string& message, std::size_t at) {
        if (error.empty()) {
            error = message;
            errorPos = at;
        }
    }
    void ws() {
        while (pos < text.size() &&
               std::isspace(static_cast<unsigned char>(text[pos])))
            ++pos;
    }
    bool consume(char c) {
        ws();
        if (pos < text.size() && text[pos] == c) {
            ++pos;
            return true;
        }
        return false;
    }
    double runtime(double value, const std::string& what, std::size_t at) {
        if (parseOnly) return finite(value) ? value : 0.0;
        if (!finite(value)) fail(what, at);
        return value;
    }

    double parseExpr() {
        double value = parseTerm();
        while (error.empty()) {
            if (consume('+')) {
                value += parseTerm();
            } else if (consume('-')) {
                value -= parseTerm();
            } else {
                break;
            }
        }
        return value;
    }
    double parseTerm() {
        double value = parseFactor();
        while (error.empty()) {
            std::size_t at = pos;
            if (consume('*')) {
                value *= parseFactor();
            } else if (consume('/')) {
                double divisor = parseFactor();
                if (divisor == 0.0) {
                    if (!parseOnly) fail("division by zero", at);
                    value = 0.0;
                } else {
                    value /= divisor;
                }
            } else if (consume('%')) {
                double divisor = parseFactor();
                if (divisor == 0.0) {
                    if (!parseOnly) fail("modulo by zero", at);
                    value = 0.0;
                } else {
                    value = std::fmod(value, divisor);
                }
            } else {
                break;
            }
        }
        return value;
    }
    double parseFactor() {
        if (++depth > 128) {
            fail("expression nested too deeply", pos);
            --depth;
            return 0.0;
        }
        double value;
        if (consume('-')) {
            value = -parseFactor();
        } else if (consume('+')) {
            value = parseFactor();
        } else {
            value = parsePower();
        }
        --depth;
        return value;
    }
    double parsePower() {
        double base = parseAtom();
        if (error.empty() && consume('^')) {
            std::size_t at = pos;
            double exponent = parseFactor();  // right-associative
            return runtime(std::pow(base, exponent), "invalid power", at);
        }
        return base;
    }
    double parseAtom() {
        ws();
        std::size_t at = pos;
        if (pos >= text.size()) {
            fail("unexpected end of expression", at);
            return 0.0;
        }
        char c = text[pos];
        if (c == '(') {
            ++pos;
            double value = parseExpr();
            if (!consume(')')) fail("missing closing parenthesis", pos);
            return value;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
            const char* begin = text.c_str() + pos;
            char* tail = nullptr;
            double value = std::strtod(begin, &tail);
            if (tail == begin) {
                fail("invalid number", at);
                return 0.0;
            }
            pos += static_cast<std::size_t>(tail - begin);
            return value;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            std::size_t begin = pos;
            while (pos < text.size() &&
                   (std::isalnum(static_cast<unsigned char>(text[pos])) ||
                    text[pos] == '_'))
                ++pos;
            std::string name = lower(text.substr(begin, pos - begin));
            if (consume('(')) return parseCall(name, at);
            if (name == "i") return vars.i;
            if (name == "n") return vars.n;
            if (name == "x") return vars.x;
            if (name == "v") return vars.v;
            if (name == "f") return vars.f;
            if (name == "pi") return kPi;
            if (name == "e") return 2.71828182845904523536;
            fail("unknown name: " + name, at);
            return 0.0;
        }
        fail(std::string("unexpected character: ") + c, at);
        return 0.0;
    }
    double parseCall(const std::string& name, std::size_t at) {
        std::vector<double> args;
        if (!consume(')')) {
            while (error.empty()) {
                args.push_back(parseExpr());
                if (consume(',')) continue;
                if (consume(')')) break;
                fail("missing closing parenthesis", pos);
            }
        }
        auto arity = [&](std::size_t expected) {
            if (args.size() != expected) {
                fail(name + " expects " + std::to_string(expected) +
                         " argument(s)",
                     at);
                return false;
            }
            return true;
        };
        if (name == "sin" && arity(1)) return std::sin(args[0]);
        if (name == "cos" && arity(1)) return std::cos(args[0]);
        if (name == "tan" && arity(1))
            return runtime(std::tan(args[0]), "tan out of range", at);
        if (name == "asin" && arity(1))
            return runtime(std::asin(args[0]), "asin out of range", at);
        if (name == "acos" && arity(1))
            return runtime(std::acos(args[0]), "acos out of range", at);
        if (name == "atan" && arity(1)) return std::atan(args[0]);
        if (name == "sqrt" && arity(1))
            return runtime(std::sqrt(args[0]), "sqrt of negative", at);
        if (name == "abs" && arity(1)) return std::abs(args[0]);
        if (name == "floor" && arity(1)) return std::floor(args[0]);
        if (name == "ceil" && arity(1)) return std::ceil(args[0]);
        if (name == "round" && arity(1)) return std::round(args[0]);
        if (name == "exp" && arity(1))
            return runtime(std::exp(args[0]), "exp overflow", at);
        if (name == "log" && arity(1))
            return runtime(std::log(args[0]), "log out of range", at);
        if (name == "min" && arity(2)) return std::min(args[0], args[1]);
        if (name == "max" && arity(2)) return std::max(args[0], args[1]);
        if (name == "pow" && arity(2))
            return runtime(std::pow(args[0], args[1]), "invalid power",
                           at);
        if (name == "atan2" && arity(2))
            return std::atan2(args[0], args[1]);
        if (name == "clamp" && arity(3)) {
            if (args[1] > args[2]) {
                if (!parseOnly) fail("clamp low above high", at);
                return args[1];
            }
            return clampRange(args[0], args[1], args[2]);
        }
        if (error.empty()) fail("unknown function: " + name, at);
        return 0.0;
    }
};

FormulaResult runFormula(const std::string& expression,
                         const FormulaVars& vars, bool parseOnly) {
    FormulaResult result;
    if (trim(expression).empty()) {
        result.error = "empty expression";
        return result;
    }
    if (expression.size() > 512) {
        result.error = "expression too long";
        result.errorPos = 512;
        return result;
    }
    FormulaParser parser{expression, vars, parseOnly};
    double value = parser.parseExpr();
    parser.ws();
    if (parser.error.empty() && parser.pos < expression.size())
        parser.fail("trailing characters", parser.pos);
    if (!parser.error.empty()) {
        result.error = parser.error;
        result.errorPos = parser.errorPos;
        return result;
    }
    if (!parseOnly && !finite(value)) {
        result.error = "non-finite result";
        return result;
    }
    result.ok = true;
    result.value = finite(value) ? value : 0.0;
    return result;
}

} // namespace

FormulaResult evaluateFormula(const std::string& expression,
                              const FormulaVars& vars) {
    return runFormula(expression, vars, false);
}
FormulaResult checkFormula(const std::string& expression) {
    FormulaVars vars;
    vars.i = 0.0;
    vars.n = 2.0;
    vars.x = 0.0;
    vars.v = 0.5;
    vars.f = 1.0;
    return runFormula(expression, vars, true);
}
FormulaPlan planFormula(const std::string& expression,
                        const std::vector<FixtureId>& fixtures,
                        const std::string& attribute,
                        const ValueMap& current) {
    FormulaPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    FormulaResult check = checkFormula(expression);
    if (!check.ok) {
        plan.error = check.error;
        plan.errorPos = check.errorPos;
        return plan;
    }
    if (attr.empty()) {
        plan.error = "empty attribute";
        return plan;
    }
    std::vector<FixtureId> ordered = dedupFixtures(fixtures);
    for (std::size_t index = 0; index < ordered.size(); ++index) {
        FormulaVars vars;
        vars.i = static_cast<double>(index);
        vars.n = static_cast<double>(ordered.size());
        vars.x = ordered.size() < 2
                     ? 0.0
                     : static_cast<double>(index) /
                           static_cast<double>(ordered.size() - 1);
        vars.f = static_cast<double>(ordered[index]);
        auto fi = current.find(ordered[index]);
        if (fi != current.end()) {
            auto ai = fi->second.find(attr);
            if (ai != fi->second.end() && finite(ai->second))
                vars.v = ai->second;
        }
        FormulaResult result = evaluateFormula(expression, vars);
        if (!result.ok) {
            plan.failed.push_back(ordered[index]);
            continue;
        }
        plan.values[ordered[index]][attr] = prog2::clamp01(result.value);
    }
    return plan;
}

std::vector<std::string> FormulaPreset::validate() const {
    std::vector<std::string> problems;
    if (trim(name).empty()) problems.push_back("formula with empty name");
    FormulaResult check = checkFormula(expression);
    if (!check.ok)
        problems.push_back("formula does not parse: " + name + " (" +
                           check.error + ")");
    return problems;
}
bool FormulaBook::add(FormulaPreset preset, bool replace) {
    preset.name = trim(preset.name);
    preset.expression = trim(preset.expression);
    preset.attribute = prog2::normalizeAttr(preset.attribute);
    if (preset.name.empty() || !checkFormula(preset.expression).ok)
        return false;
    std::string key = lower(preset.name);
    if (presets_.count(key) && !replace) return false;
    presets_[key] = std::move(preset);
    return true;
}
bool FormulaBook::add(const std::string& name,
                      const std::string& expression,
                      const std::string& attribute, bool replace) {
    FormulaPreset preset;
    preset.name = name;
    preset.expression = expression;
    preset.attribute = attribute;
    return add(std::move(preset), replace);
}
bool FormulaBook::remove(const std::string& name) {
    return presets_.erase(lower(trim(name))) > 0;
}
bool FormulaBook::rename(const std::string& name, std::string newName) {
    auto it = presets_.find(lower(trim(name)));
    newName = trim(newName);
    if (it == presets_.end() || newName.empty()) return false;
    std::string key = lower(newName);
    if (presets_.count(key) && key != it->first) return false;
    FormulaPreset preset = it->second;
    presets_.erase(it);
    preset.name = newName;
    presets_[key] = std::move(preset);
    return true;
}
bool FormulaBook::duplicate(const std::string& name,
                            std::string newName) {
    const FormulaPreset* source = find(name);
    if (source == nullptr) return false;
    FormulaPreset copy = *source;
    copy.name = std::move(newName);
    return add(std::move(copy));
}
const FormulaPreset* FormulaBook::find(const std::string& name) const {
    auto it = presets_.find(lower(trim(name)));
    return it == presets_.end() ? nullptr : &it->second;
}
std::vector<FormulaPreset> FormulaBook::list() const {
    std::vector<FormulaPreset> out;
    for (const auto& [key, preset] : presets_) out.push_back(preset);
    return out;
}
std::vector<FormulaPreset> FormulaBook::search(
    const std::string& needle) const {
    std::vector<FormulaPreset> out;
    for (const auto& [key, preset] : presets_)
        if (containsText(preset.name, needle) ||
            containsText(preset.expression, needle) ||
            containsText(preset.attribute, needle) ||
            containsText(preset.notes, needle))
            out.push_back(preset);
    return out;
}
std::size_t FormulaBook::useStarterPresets(bool replace) {
    std::size_t added = 0;
    const std::array<std::pair<const char*, const char*>, 6> starters = {{
        {"Ramp up", "x"},
        {"Ramp down", "1-x"},
        {"Sine wave", "0.5+0.5*sin(2*pi*x)"},
        {"Alternate", "i%2"},
        {"Centre bump", "1-abs(2*x-1)"},
        {"Edges", "abs(2*x-1)"},
    }};
    for (const auto& [name, expression] : starters)
        if (add(name, expression, "", replace)) ++added;
    return added;
}
std::vector<std::string> FormulaBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [key, preset] : presets_)
        for (const std::string& p : preset.validate())
            problems.push_back(p);
    return problems;
}
void FormulaBook::setAll(std::map<std::string, FormulaPreset> all) {
    presets_.clear();
    for (auto& [key, preset] : all) add(std::move(preset), true);
}

// =========================================================== focus aiming
std::vector<std::string> FixturePose::validate() const {
    std::vector<std::string> problems;
    if (!prog2::validFixture(fixture))
        problems.push_back("pose with invalid fixture");
    for (double v : {position.x, position.y, position.z, panRangeDeg,
                     tiltRangeDeg, panHomeDeg, tiltHomeDeg})
        if (!finite(v)) {
            problems.push_back("pose with non-finite value");
            break;
        }
    if (panRangeDeg <= 0.0 || panRangeDeg > 1440.0)
        problems.push_back("pose pan range outside (0,1440]");
    if (tiltRangeDeg <= 0.0 || tiltRangeDeg > 720.0)
        problems.push_back("pose tilt range outside (0,720]");
    if (std::abs(panHomeDeg) > 180.0 || std::abs(tiltHomeDeg) > 180.0)
        problems.push_back("pose home offset outside -180..180");
    if (prog2::normalizeAttr(panAttr).empty() ||
        prog2::normalizeAttr(tiltAttr).empty() ||
        prog2::normalizeAttr(panAttr) == prog2::normalizeAttr(tiltAttr))
        problems.push_back("pose pan/tilt attributes invalid");
    return problems;
}
std::vector<std::string> FocusTarget::validate() const {
    std::vector<std::string> problems;
    if (trim(name).empty()) problems.push_back("target with empty name");
    if (!finite(position.x) || !finite(position.y) || !finite(position.z))
        problems.push_back("target with non-finite position: " + name);
    return problems;
}

bool FocusBook::setPose(FixturePose pose, bool replace) {
    pose.panAttr = prog2::normalizeAttr(pose.panAttr);
    pose.tiltAttr = prog2::normalizeAttr(pose.tiltAttr);
    if (!pose.validate().empty()) return false;
    if (poses_.count(pose.fixture) && !replace) return false;
    poses_[pose.fixture] = pose;
    return true;
}
bool FocusBook::removePose(FixtureId fixture) {
    return poses_.erase(fixture) > 0;
}
const FixturePose* FocusBook::pose(FixtureId fixture) const {
    auto it = poses_.find(fixture);
    return it == poses_.end() ? nullptr : &it->second;
}
std::vector<FixturePose> FocusBook::poses() const {
    std::vector<FixturePose> out;
    for (const auto& [fixture, pose] : poses_) out.push_back(pose);
    return out;
}
bool FocusBook::addTarget(FocusTarget target, bool replace) {
    target.name = trim(target.name);
    if (!target.validate().empty()) return false;
    std::string key = lower(target.name);
    if (targets_.count(key) && !replace) return false;
    targets_[key] = std::move(target);
    return true;
}
bool FocusBook::addTarget(const std::string& name, Vec3 position,
                          bool replace) {
    FocusTarget target;
    target.name = name;
    target.position = position;
    return addTarget(std::move(target), replace);
}
bool FocusBook::removeTarget(const std::string& name) {
    return targets_.erase(lower(trim(name))) > 0;
}
bool FocusBook::renameTarget(const std::string& name,
                             std::string newName) {
    auto it = targets_.find(lower(trim(name)));
    newName = trim(newName);
    if (it == targets_.end() || newName.empty()) return false;
    std::string key = lower(newName);
    if (targets_.count(key) && key != it->first) return false;
    FocusTarget target = it->second;
    targets_.erase(it);
    target.name = newName;
    targets_[key] = std::move(target);
    return true;
}
bool FocusBook::moveTarget(const std::string& name, Vec3 position) {
    auto it = targets_.find(lower(trim(name)));
    if (it == targets_.end() || !finite(position.x) ||
        !finite(position.y) || !finite(position.z))
        return false;
    it->second.position = position;
    return true;
}
const FocusTarget* FocusBook::target(const std::string& name) const {
    auto it = targets_.find(lower(trim(name)));
    return it == targets_.end() ? nullptr : &it->second;
}
std::vector<FocusTarget> FocusBook::targets() const {
    std::vector<FocusTarget> out;
    for (const auto& [key, target] : targets_) out.push_back(target);
    return out;
}
std::vector<FocusTarget> FocusBook::searchTargets(
    const std::string& needle) const {
    std::vector<FocusTarget> out;
    for (const auto& [key, target] : targets_)
        if (containsText(target.name, needle) ||
            containsText(target.notes, needle))
            out.push_back(target);
    return out;
}
std::optional<AimResult> FocusBook::aim(FixtureId fixture,
                                        Vec3 point) const {
    const FixturePose* pose = this->pose(fixture);
    if (pose == nullptr || !finite(point.x) || !finite(point.y) ||
        !finite(point.z))
        return std::nullopt;
    AimResult result;
    result.fixture = fixture;
    double dx = point.x - pose->position.x;
    double dy = point.y - pose->position.y;
    double dz = point.z - pose->position.z;
    result.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (result.distance < 1e-9) {
        result.coincident = true;
        result.panInTravel = false;
        result.tiltInTravel = false;
        return result;  // pan/tilt stay home (0.5)
    }
    constexpr double kRadToDeg = 180.0 / kPi;
    double yawDeg = std::atan2(dx, -dz) * kRadToDeg;
    double panDeg = yawDeg - pose->panHomeDeg;
    while (panDeg <= -180.0) panDeg += 360.0;
    while (panDeg > 180.0) panDeg -= 360.0;
    double elevationDeg =
        std::atan2(dy, std::hypot(dx, dz)) * kRadToDeg;
    double tiltDeg = elevationDeg - pose->tiltHomeDeg;
    result.panDeg = panDeg;
    result.tiltDeg = tiltDeg;
    result.panInTravel = std::abs(panDeg) <= pose->panRangeDeg / 2.0;
    result.tiltInTravel = std::abs(tiltDeg) <= pose->tiltRangeDeg / 2.0;
    result.pan = prog2::clamp01(0.5 + panDeg / pose->panRangeDeg);
    result.tilt = prog2::clamp01(0.5 + tiltDeg / pose->tiltRangeDeg);
    return result;
}
std::optional<AimResult> FocusBook::aimAt(
    FixtureId fixture, const std::string& targetName) const {
    const FocusTarget* target = this->target(targetName);
    if (target == nullptr) return std::nullopt;
    return aim(fixture, target->position);
}
FocusBook::AimPlan FocusBook::planAim(
    const std::vector<FixtureId>& fixtures, Vec3 point) const {
    AimPlan plan;
    for (FixtureId fixture : dedupFixtures(fixtures)) {
        std::optional<AimResult> result = aim(fixture, point);
        if (!result) {
            plan.unposed.push_back(fixture);
            continue;
        }
        const FixturePose* pose = this->pose(fixture);
        plan.values[fixture][pose->panAttr] = result->pan;
        plan.values[fixture][pose->tiltAttr] = result->tilt;
        if (!result->inTravel()) ++plan.outOfTravel;
        plan.results.push_back(*result);
    }
    return plan;
}
FocusBook::AimPlan FocusBook::planAimAt(
    const std::vector<FixtureId>& fixtures,
    const std::string& targetName) const {
    const FocusTarget* target = this->target(targetName);
    if (target == nullptr) {
        AimPlan plan;
        plan.unposed = dedupFixtures(fixtures);
        return plan;
    }
    return planAim(fixtures, target->position);
}
std::vector<std::string> FocusBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [fixture, pose] : poses_)
        for (const std::string& p : pose.validate())
            problems.push_back(p);
    for (const auto& [key, target] : targets_)
        for (const std::string& p : target.validate())
            problems.push_back(p);
    return problems;
}
void FocusBook::setAll(std::map<FixtureId, FixturePose> poses,
                       std::map<std::string, FocusTarget> targets) {
    poses_.clear();
    targets_.clear();
    for (auto& [fixture, pose] : poses) setPose(pose, true);
    for (auto& [key, target] : targets) addTarget(std::move(target), true);
}

// ============================================================ falloff edits
std::string falloffProfileName(FalloffProfile p) {
    switch (p) {
        case FalloffProfile::Linear: return "linear";
        case FalloffProfile::Cosine: return "cosine";
        case FalloffProfile::Gaussian: return "gaussian";
        case FalloffProfile::InverseSquare: return "inverse-square";
        case FalloffProfile::Exponential: return "exponential";
    }
    return "cosine";
}
std::optional<FalloffProfile> falloffProfileFromName(
    const std::string& name) {
    std::string n = lower(trim(name));
    for (FalloffProfile p :
         {FalloffProfile::Linear, FalloffProfile::Cosine,
          FalloffProfile::Gaussian, FalloffProfile::InverseSquare,
          FalloffProfile::Exponential})
        if (falloffProfileName(p) == n) return p;
    return std::nullopt;
}
double falloffWeight(FalloffProfile profile, double distance,
                     double radius) {
    if (!finite(distance) || !finite(radius) || distance < 0.0) return 0.0;
    if (radius <= 0.0) return distance == 0.0 ? 1.0 : 0.0;
    double t = distance / radius;
    switch (profile) {
        case FalloffProfile::Linear:
            return t >= 1.0 ? 0.0 : 1.0 - t;
        case FalloffProfile::Cosine:
            return t >= 1.0 ? 0.0 : 0.5 * (1.0 + std::cos(kPi * t));
        case FalloffProfile::Gaussian: {
            if (t > 3.0) return 0.0;
            double sigmaT = 2.0 * t;  // sigma = radius/2
            return std::exp(-sigmaT * sigmaT);
        }
        case FalloffProfile::InverseSquare:
            return t > 3.0 ? 0.0 : 1.0 / (1.0 + t * t);
        case FalloffProfile::Exponential:
            return t > 3.0 ? 0.0 : std::exp(-t);
    }
    return 0.0;
}
std::vector<std::string> FalloffSpec::validate() const {
    std::vector<std::string> problems;
    if (!finite(radius) || radius < 0.0 || radius > 512.0)
        problems.push_back("falloff radius outside 0..512");
    if (!finite(strength) || strength < 0.0 || strength > 2.0)
        problems.push_back("falloff strength outside 0..2");
    return problems;
}
std::map<FixtureId, double> falloffWeights(
    const std::vector<FixtureId>& fixtures, std::size_t centerIndex,
    const FalloffSpec& spec, bool includeZero) {
    std::map<FixtureId, double> out;
    std::vector<FixtureId> ordered = dedupFixtures(fixtures);
    if (ordered.empty() || !spec.validate().empty()) return out;
    std::size_t center = std::min(centerIndex, ordered.size() - 1);
    double strength = clampRange(spec.strength, 0.0, 2.0);
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        double distance = std::abs(static_cast<double>(i) -
                                   static_cast<double>(center));
        if (spec.wrap && ordered.size() > 1)
            distance = std::min(
                distance,
                static_cast<double>(ordered.size()) - distance);
        double weight = prog2::clamp01(
            falloffWeight(spec.profile, distance, spec.radius) *
            strength);
        if (weight > 0.0 || includeZero) out[ordered[i]] = weight;
    }
    return out;
}
std::map<FixtureId, double> falloffWeightsAt(
    const std::vector<FixtureId>& fixtures, FixtureId center,
    const FalloffSpec& spec, bool includeZero) {
    std::vector<FixtureId> ordered = dedupFixtures(fixtures);
    for (std::size_t i = 0; i < ordered.size(); ++i)
        if (ordered[i] == center)
            return falloffWeights(ordered, i, spec, includeZero);
    return {};
}
namespace {
ValueMap planFalloff(const std::vector<FixtureId>& fixtures,
                     std::size_t centerIndex,
                     const std::string& attribute, double amount,
                     bool blend, const FalloffSpec& spec,
                     const ValueMap& current, bool createMissing) {
    ValueMap out;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || !finite(amount)) return out;
    for (const auto& [fixture, weight] :
         falloffWeights(fixtures, centerIndex, spec)) {
        double base = 0.0;
        bool present = false;
        auto fi = current.find(fixture);
        if (fi != current.end()) {
            auto ai = fi->second.find(attr);
            if (ai != fi->second.end() && finite(ai->second)) {
                base = ai->second;
                present = true;
            }
        }
        if (!present && !createMissing) continue;
        double value = blend ? base + (prog2::clamp01(amount) - base) *
                                          weight
                             : base + amount * weight;
        out[fixture][attr] = prog2::clamp01(value);
    }
    return out;
}
} // namespace
ValueMap planFalloffDelta(const std::vector<FixtureId>& fixtures,
                          std::size_t centerIndex,
                          const std::string& attribute, double delta,
                          const FalloffSpec& spec,
                          const ValueMap& current, bool createMissing) {
    return planFalloff(fixtures, centerIndex, attribute, delta, false,
                       spec, current, createMissing);
}
ValueMap planFalloffBlend(const std::vector<FixtureId>& fixtures,
                          std::size_t centerIndex,
                          const std::string& attribute, double target,
                          const FalloffSpec& spec,
                          const ValueMap& current, bool createMissing) {
    return planFalloff(fixtures, centerIndex, attribute, target, true,
                       spec, current, createMissing);
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog17Desk::desk() {
    return prog16.prog15.prog14.prog13.prog12.prog11.prog10.prog9.prog8
        .prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog17Desk::desk() const {
    return prog16.prog15.prog14.prog13.prog12.prog11.prog10.prog9.prog8
        .prog7.prog6.prog5.prog4.prog3.desk;
}
void Prog17Desk::journal(const std::string& kind,
                         const std::string& label, std::size_t applied,
                         std::size_t skipped, bool ok) {
    prog16.prog15.prog14.prog13.prog12.prog11.prog10.prog9.prog8.prog7
        .prog6.prog5.journal.record(kind, label, "", applied, skipped, ok);
}
EditReport17 Prog17Desk::writePlan(const ValueMap& plan,
                                   prog14::ProvenanceSource source,
                                   const std::string& label, bool merge) {
    EditReport17 report;
    report.blind = desk().blind();
    if (plan.empty()) {
        report.skippedOther = 1;
        return report;
    }
    return fromReport14(
        prog16.prog15.prog14.applyValues(plan, merge, source, label));
}
std::vector<FixtureId> Prog17Desk::selectionIds() const {
    return desk().activeProgrammer().selection().ids();
}
ValueMap Prog17Desk::activeValues() const {
    return desk().activeProgrammer().activeValues();
}
EditReport17 Prog17Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    return fromReport16(prog16.setAttribute(attribute, value, fade, delay));
}
EditReport17 Prog17Desk::applyValues(const ValueMap& values, bool merge) {
    return fromReport16(prog16.applyValues(values, merge));
}

ValueMap Prog17Desk::previewLayers() const {
    return layers.composite(activeValues(), true);
}
EditReport17 Prog17Desk::bakeLayers() {
    EditReport17 report = writePlan(previewLayers(),
                                    prog14::ProvenanceSource::Manual,
                                    "layer bake");
    journal("layers", "bake", report.applied, report.skipped(),
            report.applied > 0);
    return report;
}
bool Prog17Desk::captureLayer(const std::string& name, BlendMode mode,
                              double opacity) {
    auto id = layers.nextFreeId();
    if (!id) return false;
    ValueLayer layer;
    layer.id = *id;
    layer.name = name;
    layer.values = activeValues();
    layer.mode = mode;
    layer.opacity = opacity;
    bool ok = layers.add(std::move(layer));
    journal("layers", "capture " + trim(name), ok ? 1 : 0, ok ? 0 : 1, ok);
    return ok;
}

EditReport17 Prog17Desk::applyPad(int id, bool includeCorners) {
    const XyPad* pad = pads.find(id);
    std::vector<FixtureId> selection = selectionIds();
    ValueMap plan = pads.planAt(id, selection, std::nullopt, std::nullopt,
                                includeCorners);
    EditReport17 report =
        writePlan(plan, prog14::ProvenanceSource::Manual,
                  pad != nullptr ? pad->name : "pad");
    if (!selection.empty() && pad != nullptr) {
        std::size_t applicable = 0;
        for (FixtureId fixture : dedupFixtures(selection))
            if (pad->appliesTo(fixture)) ++applicable;
        report.skippedOther +=
            dedupFixtures(selection).size() - applicable;
    }
    journal("pads",
            "apply " + (pad != nullptr ? pad->name : std::to_string(id)),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
EditReport17 Prog17Desk::movePad(int id, double x, double y,
                                 bool includeCorners) {
    if (!pads.setPosition(id, x, y)) {
        EditReport17 report;
        report.blind = desk().blind();
        report.skippedOther = 1;
        journal("pads", "move " + std::to_string(id), 0, 1, false);
        return report;
    }
    return applyPad(id, includeCorners);
}

EditReport17 Prog17Desk::applyFormulaSelection(
    const std::string& expression, const std::string& attribute) {
    FormulaPlan plan = planFormula(expression, selectionIds(), attribute,
                                   activeValues());
    EditReport17 report;
    if (!plan.error.empty()) {
        report.blind = desk().blind();
        report.skippedOther = 1;
    } else {
        report = writePlan(plan.values, prog14::ProvenanceSource::Effect,
                           "formula " + prog2::normalizeAttr(attribute));
        report.skippedOther += plan.failed.size();
    }
    journal("formula",
            "apply " + prog2::normalizeAttr(attribute) + " = " +
                trim(expression),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
EditReport17 Prog17Desk::applyFormulaPreset(
    const std::string& presetName, const std::string& attribute) {
    const FormulaPreset* preset = formulas.find(presetName);
    if (preset == nullptr) {
        EditReport17 report;
        report.blind = desk().blind();
        report.skippedOther = 1;
        journal("formula", "preset " + trim(presetName), 0, 1, false);
        return report;
    }
    std::string attr = attribute.empty() ? preset->attribute : attribute;
    if (attr.empty()) {
        EditReport17 report;
        report.blind = desk().blind();
        report.skippedOther = 1;
        journal("formula", "preset " + preset->name + " (no attribute)",
                0, 1, false);
        return report;
    }
    return applyFormulaSelection(preset->expression, attr);
}

namespace {
std::vector<FixtureId> aimFixtures(const Prog17Desk& desk,
                                   const std::vector<FixtureId>& selection) {
    if (!selection.empty()) return selection;
    std::vector<FixtureId> posed;
    for (const FixturePose& pose : desk.focus.poses())
        posed.push_back(pose.fixture);
    return posed;
}
} // namespace
EditReport17 Prog17Desk::aimSelectionAtPoint(Vec3 point) {
    FocusBook::AimPlan plan =
        focus.planAim(aimFixtures(*this, selectionIds()), point);
    EditReport17 report = writePlan(plan.values,
                                    prog14::ProvenanceSource::Manual,
                                    "focus aim");
    report.skippedOther += plan.unposed.size();
    journal("focus", "aim point", report.applied, report.skipped(),
            report.applied > 0);
    return report;
}
EditReport17 Prog17Desk::aimSelectionAt(const std::string& targetName) {
    if (focus.target(targetName) == nullptr) {
        EditReport17 report;
        report.blind = desk().blind();
        report.skippedOther = 1;
        journal("focus", "aim " + trim(targetName), 0, 1, false);
        return report;
    }
    FocusBook::AimPlan plan = focus.planAimAt(
        aimFixtures(*this, selectionIds()), targetName);
    EditReport17 report = writePlan(plan.values,
                                    prog14::ProvenanceSource::Manual,
                                    "focus " + trim(targetName));
    report.skippedOther += plan.unposed.size();
    journal("focus", "aim " + trim(targetName), report.applied,
            report.skipped(), report.applied > 0);
    return report;
}
FocusBook::AimPlan Prog17Desk::previewAim(
    const std::string& targetName) const {
    return focus.planAimAt(aimFixtures(*this, selectionIds()), targetName);
}

namespace {
std::size_t resolveCenter(const std::vector<FixtureId>& selection,
                          int center) {
    if (selection.empty()) return 0;
    if (center < 0) return selection.size() / 2;
    return std::min(static_cast<std::size_t>(center),
                    selection.size() - 1);
}
} // namespace
std::map<FixtureId, double> Prog17Desk::selectionWeights(
    int center) const {
    std::vector<FixtureId> selection = selectionIds();
    return falloffWeights(selection, resolveCenter(selection, center),
                          falloff);
}
EditReport17 Prog17Desk::falloffDeltaSelection(
    const std::string& attribute, double delta, int center) {
    std::vector<FixtureId> selection = selectionIds();
    ValueMap plan = planFalloffDelta(
        selection, resolveCenter(selection, center), attribute, delta,
        falloff, activeValues());
    EditReport17 report =
        writePlan(plan, prog14::ProvenanceSource::Relative,
                  "falloff " + prog2::normalizeAttr(attribute));
    journal("falloff", "delta " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
EditReport17 Prog17Desk::falloffBlendSelection(
    const std::string& attribute, double target, int center) {
    std::vector<FixtureId> selection = selectionIds();
    ValueMap plan = planFalloffBlend(
        selection, resolveCenter(selection, center), attribute, target,
        falloff, activeValues());
    EditReport17 report =
        writePlan(plan, prog14::ProvenanceSource::Relative,
                  "falloff " + prog2::normalizeAttr(attribute));
    journal("falloff", "blend " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

std::vector<std::string> Prog17Desk::validateAll(
    double loopDuration) const {
    std::vector<std::string> problems = prog16.validateAll(loopDuration);
    for (const std::string& p : layers.validate())
        problems.push_back("layers: " + p);
    for (const std::string& p : pads.validate())
        problems.push_back("pads: " + p);
    for (const std::string& p : formulas.validate())
        problems.push_back("formulas: " + p);
    for (const std::string& p : focus.validate())
        problems.push_back("focus: " + p);
    for (const std::string& p : falloff.validate())
        problems.push_back("falloff: " + p);
    return problems;
}

// ------------------------------------------------------------- persistence
namespace {
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<Json> array;
    std::map<std::string, Json> object;
    static Json makeBool(bool b) {
        Json j; j.type = Type::Bool; j.boolean = b; return j;
    }
    static Json makeNumber(double n) {
        Json j; j.type = Type::Number; j.number = n; return j;
    }
    static Json makeString(std::string s) {
        Json j; j.type = Type::String; j.str = std::move(s); return j;
    }
    static Json makeArray(std::vector<Json> a = {}) {
        Json j; j.type = Type::Array; j.array = std::move(a); return j;
    }
    static Json makeObject() {
        Json j; j.type = Type::Object; return j;
    }
    [[nodiscard]] const Json* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    [[nodiscard]] double num(double fallback = 0.0) const {
        return type == Type::Number && finite(number) ? number : fallback;
    }
    [[nodiscard]] bool flag(bool fallback = false) const {
        return type == Type::Bool ? boolean : fallback;
    }
    [[nodiscard]] std::string text(const std::string& fallback = "") const {
        return type == Type::String ? str : fallback;
    }
};
struct JsonParser {
    const char* p;
    const char* end;
    bool fail = false;
    void ws() {
        while (p < end && std::isspace(static_cast<unsigned char>(*p))) ++p;
    }
    bool consume(char c) {
        ws();
        if (p < end && *p == c) { ++p; return true; }
        return false;
    }
    Json value() {
        ws();
        if (p >= end) { fail = true; return {}; }
        if (*p == '{') return objectValue();
        if (*p == '[') return arrayValue();
        if (*p == '"') {
            Json j = Json::makeString(stringValue());
            return fail ? Json{} : j;
        }
        if (p + 4 <= end && std::strncmp(p, "true", 4) == 0) {
            p += 4; return Json::makeBool(true);
        }
        if (p + 5 <= end && std::strncmp(p, "false", 5) == 0) {
            p += 5; return Json::makeBool(false);
        }
        if (p + 4 <= end && std::strncmp(p, "null", 4) == 0) {
            p += 4; return {};
        }
        char* tail = nullptr;
        double number = std::strtod(p, &tail);
        if (tail == p || tail > end) { fail = true; return {}; }
        p = tail;
        return Json::makeNumber(number);
    }
    std::string stringValue() {
        std::string out;
        if (!consume('"')) { fail = true; return out; }
        while (p < end && *p != '"') {
            if (*p == '\\' && p + 1 < end) {
                ++p;
                switch (*p) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'u': {
                        if (p + 4 >= end) { fail = true; return out; }
                        unsigned code = 0;
                        for (int i = 1; i <= 4; ++i) {
                            char c = p[i];
                            code <<= 4;
                            if (c >= '0' && c <= '9') code += c - '0';
                            else if (c >= 'a' && c <= 'f')
                                code += 10 + c - 'a';
                            else if (c >= 'A' && c <= 'F')
                                code += 10 + c - 'A';
                            else { fail = true; return out; }
                        }
                        p += 4;
                        if (code < 0x80) {
                            out += static_cast<char>(code);
                        } else if (code < 0x800) {
                            out += static_cast<char>(0xc0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        } else {
                            out += static_cast<char>(0xe0 | (code >> 12));
                            out += static_cast<char>(
                                0x80 | ((code >> 6) & 0x3f));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        }
                        break;
                    }
                    default: out += *p; break;
                }
                ++p;
            } else {
                out += *p++;
            }
        }
        if (p >= end) { fail = true; return out; }
        ++p;
        return out;
    }
    Json objectValue() {
        Json j = Json::makeObject();
        consume('{');
        if (consume('}')) return j;
        while (true) {
            ws();
            std::string key = stringValue();
            if (fail || !consume(':')) { fail = true; return {}; }
            j.object[key] = value();
            if (fail) return {};
            if (consume('}')) return j;
            if (!consume(',')) { fail = true; return {}; }
        }
    }
    Json arrayValue() {
        Json j = Json::makeArray();
        consume('[');
        if (consume(']')) return j;
        while (true) {
            j.array.push_back(value());
            if (fail) return {};
            if (consume(']')) return j;
            if (!consume(',')) { fail = true; return {}; }
        }
    }
};
std::optional<Json> parseJson(const std::string& text) {
    JsonParser parser{text.data(), text.data() + text.size()};
    Json value = parser.value();
    parser.ws();
    if (parser.fail || parser.p != parser.end) return std::nullopt;
    return value;
}
void dumpJsonInto(const Json& json, std::string& out) {
    switch (json.type) {
        case Json::Type::Null: out += "null"; break;
        case Json::Type::Bool: out += json.boolean ? "true" : "false"; break;
        case Json::Type::Number: {
            if (!finite(json.number)) { out += "0"; break; }
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.17g", json.number);
            out += buf;
            break;
        }
        case Json::Type::String: {
            out += '"';
            for (char c : json.str) {
                switch (c) {
                    case '"': out += "\\\""; break;
                    case '\\': out += "\\\\"; break;
                    case '\n': out += "\\n"; break;
                    case '\t': out += "\\t"; break;
                    case '\r': out += "\\r"; break;
                    default:
                        if (static_cast<unsigned char>(c) < 0x20) {
                            char buf[8];
                            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                            out += buf;
                        } else {
                            out += c;
                        }
                }
            }
            out += '"';
            break;
        }
        case Json::Type::Array: {
            out += '[';
            for (std::size_t i = 0; i < json.array.size(); ++i) {
                if (i) out += ',';
                dumpJsonInto(json.array[i], out);
            }
            out += ']';
            break;
        }
        case Json::Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& [key, value] : json.object) {
                if (!first) out += ',';
                first = false;
                dumpJsonInto(Json::makeString(key), out);
                out += ':';
                dumpJsonInto(value, out);
            }
            out += '}';
            break;
        }
    }
}
Json valuesJson(const ValueMap& values) {
    Json list = Json::makeArray();
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs) {
            Json j = Json::makeObject();
            j.object["fixture"] = Json::makeNumber(fixture);
            j.object["attribute"] = Json::makeString(attr);
            j.object["value"] = Json::makeNumber(value);
            list.array.push_back(std::move(j));
        }
    return list;
}
ValueMap valuesFromJson(const Json* list) {
    ValueMap out;
    if (list == nullptr || list->type != Json::Type::Array) return out;
    for (const Json& item : list->array) {
        FixtureId fixture = 0;
        std::string attr;
        double value = 0.0;
        if (const Json* v = item.find("fixture"))
            fixture = static_cast<FixtureId>(v->num());
        if (const Json* v = item.find("attribute")) attr = v->text();
        if (const Json* v = item.find("value")) value = v->num();
        if (prog2::validFixture(fixture) &&
            !prog2::normalizeAttr(attr).empty())
            out[fixture][prog2::normalizeAttr(attr)] = value;
    }
    return out;
}
Json idArrayJson(const std::set<FixtureId>& ids) {
    Json list = Json::makeArray();
    for (FixtureId id : ids) list.array.push_back(Json::makeNumber(id));
    return list;
}
std::set<FixtureId> idSetFromJson(const Json* list) {
    std::set<FixtureId> out;
    if (list == nullptr || list->type != Json::Type::Array) return out;
    for (const Json& id : list->array)
        out.insert(static_cast<FixtureId>(id.num()));
    return out;
}
Json vecJson(const Vec3& v) {
    Json j = Json::makeObject();
    j.object["x"] = Json::makeNumber(v.x);
    j.object["y"] = Json::makeNumber(v.y);
    j.object["z"] = Json::makeNumber(v.z);
    return j;
}
Vec3 vecFromJson(const Json* j) {
    Vec3 v;
    if (j == nullptr) return v;
    if (const Json* x = j->find("x")) v.x = x->num();
    if (const Json* y = j->find("y")) v.y = y->num();
    if (const Json* z = j->find("z")) v.z = z->num();
    return v;
}
} // namespace

std::string Prog17Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(17);
    root.object["prog16"] = Json::makeString(prog16.toJson());

    Json layersJson = Json::makeArray();
    for (const ValueLayer& layer : layers.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(layer.id);
        j.object["name"] = Json::makeString(layer.name);
        j.object["values"] = valuesJson(layer.values);
        j.object["mode"] = Json::makeString(blendModeName(layer.mode));
        j.object["opacity"] = Json::makeNumber(layer.opacity);
        j.object["muted"] = Json::makeBool(layer.muted);
        j.object["solo"] = Json::makeBool(layer.solo);
        j.object["locked"] = Json::makeBool(layer.locked);
        j.object["notes"] = Json::makeString(layer.notes);
        layersJson.array.push_back(std::move(j));
    }
    root.object["layers"] = std::move(layersJson);

    Json padsJson = Json::makeArray();
    for (const XyPad& pad : pads.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(pad.id);
        j.object["name"] = Json::makeString(pad.name);
        j.object["attrX"] = Json::makeString(pad.attrX);
        j.object["attrY"] = Json::makeString(pad.attrY);
        j.object["lowX"] = Json::makeNumber(pad.lowX);
        j.object["highX"] = Json::makeNumber(pad.highX);
        j.object["lowY"] = Json::makeNumber(pad.lowY);
        j.object["highY"] = Json::makeNumber(pad.highY);
        j.object["invertX"] = Json::makeBool(pad.invertX);
        j.object["invertY"] = Json::makeBool(pad.invertY);
        j.object["fixtures"] = idArrayJson(pad.fixtures);
        j.object["x"] = Json::makeNumber(pad.x);
        j.object["y"] = Json::makeNumber(pad.y);
        Json corners = Json::makeArray();
        for (const ValueMap& corner : pad.corners)
            corners.array.push_back(valuesJson(corner));
        j.object["corners"] = std::move(corners);
        j.object["locked"] = Json::makeBool(pad.locked);
        j.object["notes"] = Json::makeString(pad.notes);
        padsJson.array.push_back(std::move(j));
    }
    root.object["pads"] = std::move(padsJson);

    Json formulasJson = Json::makeArray();
    for (const FormulaPreset& preset : formulas.list()) {
        Json j = Json::makeObject();
        j.object["name"] = Json::makeString(preset.name);
        j.object["expression"] = Json::makeString(preset.expression);
        j.object["attribute"] = Json::makeString(preset.attribute);
        j.object["notes"] = Json::makeString(preset.notes);
        formulasJson.array.push_back(std::move(j));
    }
    root.object["formulas"] = std::move(formulasJson);

    Json focusJson = Json::makeObject();
    Json posesJson = Json::makeArray();
    for (const FixturePose& pose : focus.poses()) {
        Json j = Json::makeObject();
        j.object["fixture"] = Json::makeNumber(pose.fixture);
        j.object["position"] = vecJson(pose.position);
        j.object["panRangeDeg"] = Json::makeNumber(pose.panRangeDeg);
        j.object["tiltRangeDeg"] = Json::makeNumber(pose.tiltRangeDeg);
        j.object["panHomeDeg"] = Json::makeNumber(pose.panHomeDeg);
        j.object["tiltHomeDeg"] = Json::makeNumber(pose.tiltHomeDeg);
        j.object["panAttr"] = Json::makeString(pose.panAttr);
        j.object["tiltAttr"] = Json::makeString(pose.tiltAttr);
        posesJson.array.push_back(std::move(j));
    }
    focusJson.object["poses"] = std::move(posesJson);
    Json targetsJson = Json::makeArray();
    for (const FocusTarget& target : focus.targets()) {
        Json j = Json::makeObject();
        j.object["name"] = Json::makeString(target.name);
        j.object["position"] = vecJson(target.position);
        j.object["notes"] = Json::makeString(target.notes);
        targetsJson.array.push_back(std::move(j));
    }
    focusJson.object["targets"] = std::move(targetsJson);
    root.object["focus"] = std::move(focusJson);

    Json falloffJson = Json::makeObject();
    falloffJson.object["profile"] =
        Json::makeString(falloffProfileName(falloff.profile));
    falloffJson.object["radius"] = Json::makeNumber(falloff.radius);
    falloffJson.object["strength"] = Json::makeNumber(falloff.strength);
    falloffJson.object["wrap"] = Json::makeBool(falloff.wrap);
    root.object["falloff"] = std::move(falloffJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog17Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog17: malformed JSON");
    const Json* prog16Json = root->find("prog16");
    if (prog16Json == nullptr || prog16Json->type != Json::Type::String)
        return fail("prog17: missing prog16 document");

    // Build into a scratch desk first: malformed input (including
    // a malformed nested prog16 document) mutates nothing.
    Prog17Desk scratch;
    std::string nestedError;
    if (!scratch.prog16.fromJson(prog16Json->str, &nestedError))
        return fail("prog17: nested prog16 invalid: " + nestedError);

    if (const Json* list = root->find("layers");
        list && list->type == Json::Type::Array) {
        std::vector<ValueLayer> all;
        for (const Json& item : list->array) {
            ValueLayer layer;
            if (const Json* v = item.find("id"))
                layer.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) layer.name = v->text();
            layer.values = valuesFromJson(item.find("values"));
            if (const Json* v = item.find("mode"))
                if (auto parsed = blendModeFromName(v->text()))
                    layer.mode = *parsed;
            if (const Json* v = item.find("opacity"))
                layer.opacity = v->num(1.0);
            if (const Json* v = item.find("muted"))
                layer.muted = v->flag();
            if (const Json* v = item.find("solo")) layer.solo = v->flag();
            if (const Json* v = item.find("locked"))
                layer.locked = v->flag();
            if (const Json* v = item.find("notes"))
                layer.notes = v->text();
            all.push_back(std::move(layer));
        }
        scratch.layers.setAll(std::move(all));
    }
    if (const Json* list = root->find("pads");
        list && list->type == Json::Type::Array) {
        std::map<int, XyPad> all;
        for (const Json& item : list->array) {
            XyPad pad;
            if (const Json* v = item.find("id"))
                pad.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) pad.name = v->text();
            if (const Json* v = item.find("attrX"))
                pad.attrX = v->text();
            if (const Json* v = item.find("attrY"))
                pad.attrY = v->text();
            if (const Json* v = item.find("lowX")) pad.lowX = v->num();
            if (const Json* v = item.find("highX"))
                pad.highX = v->num(1.0);
            if (const Json* v = item.find("lowY")) pad.lowY = v->num();
            if (const Json* v = item.find("highY"))
                pad.highY = v->num(1.0);
            if (const Json* v = item.find("invertX"))
                pad.invertX = v->flag();
            if (const Json* v = item.find("invertY"))
                pad.invertY = v->flag();
            pad.fixtures = idSetFromJson(item.find("fixtures"));
            if (const Json* v = item.find("x")) pad.x = v->num(0.5);
            if (const Json* v = item.find("y")) pad.y = v->num(0.5);
            if (const Json* corners = item.find("corners");
                corners && corners->type == Json::Type::Array)
                for (std::size_t c = 0;
                     c < corners->array.size() && c < pad.corners.size();
                     ++c)
                    pad.corners[c] = valuesFromJson(&corners->array[c]);
            if (const Json* v = item.find("locked"))
                pad.locked = v->flag();
            if (const Json* v = item.find("notes")) pad.notes = v->text();
            all[pad.id] = std::move(pad);
        }
        scratch.pads.setAll(std::move(all));
    }
    if (const Json* list = root->find("formulas");
        list && list->type == Json::Type::Array) {
        std::map<std::string, FormulaPreset> all;
        for (const Json& item : list->array) {
            FormulaPreset preset;
            if (const Json* v = item.find("name"))
                preset.name = v->text();
            if (const Json* v = item.find("expression"))
                preset.expression = v->text();
            if (const Json* v = item.find("attribute"))
                preset.attribute = v->text();
            if (const Json* v = item.find("notes"))
                preset.notes = v->text();
            all[lower(preset.name)] = std::move(preset);
        }
        scratch.formulas.setAll(std::move(all));
    }
    if (const Json* focusJson = root->find("focus");
        focusJson && focusJson->type == Json::Type::Object) {
        std::map<FixtureId, FixturePose> poses;
        if (const Json* list = focusJson->find("poses");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                FixturePose pose;
                if (const Json* v = item.find("fixture"))
                    pose.fixture = static_cast<FixtureId>(v->num());
                pose.position = vecFromJson(item.find("position"));
                if (const Json* v = item.find("panRangeDeg"))
                    pose.panRangeDeg = v->num(540.0);
                if (const Json* v = item.find("tiltRangeDeg"))
                    pose.tiltRangeDeg = v->num(270.0);
                if (const Json* v = item.find("panHomeDeg"))
                    pose.panHomeDeg = v->num();
                if (const Json* v = item.find("tiltHomeDeg"))
                    pose.tiltHomeDeg = v->num();
                if (const Json* v = item.find("panAttr"))
                    pose.panAttr = v->text("pan");
                if (const Json* v = item.find("tiltAttr"))
                    pose.tiltAttr = v->text("tilt");
                poses[pose.fixture] = pose;
            }
        std::map<std::string, FocusTarget> targets;
        if (const Json* list = focusJson->find("targets");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                FocusTarget target;
                if (const Json* v = item.find("name"))
                    target.name = v->text();
                target.position = vecFromJson(item.find("position"));
                if (const Json* v = item.find("notes"))
                    target.notes = v->text();
                targets[lower(target.name)] = std::move(target);
            }
        scratch.focus.setAll(std::move(poses), std::move(targets));
    }
    if (const Json* falloffJson = root->find("falloff");
        falloffJson && falloffJson->type == Json::Type::Object) {
        if (const Json* v = falloffJson->find("profile"))
            if (auto parsed = falloffProfileFromName(v->text()))
                scratch.falloff.profile = *parsed;
        if (const Json* v = falloffJson->find("radius"))
            scratch.falloff.radius = clampRange(v->num(4.0), 0.0, 512.0);
        if (const Json* v = falloffJson->find("strength"))
            scratch.falloff.strength = clampRange(v->num(1.0), 0.0, 2.0);
        if (const Json* v = falloffJson->find("wrap"))
            scratch.falloff.wrap = v->flag();
    }

    *this = std::move(scratch);
    if (error) error->clear();
    return true;
}

} // namespace lumen::prog17
