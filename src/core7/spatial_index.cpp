#include "lumen/core7/spatial_index.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>

namespace lumen::core7 {
namespace {
namespace json = lumen::core::json;
constexpr double kMaxExactId = 9007199254740992.0; // 2^53

void requireFinite(double v, const char* what) {
    if (!std::isfinite(v)) throw std::invalid_argument(std::string("spatial: non-finite ") + what);
}
void requirePoint(double x, double y) { requireFinite(x, "x"); requireFinite(y, "y"); }
double dist(double ax, double ay, double bx, double by) {
    return std::hypot(ax - bx, ay - by);
}
bool hitOrder(const SpatialHit& a, const SpatialHit& b) {
    if (a.distance != b.distance) return a.distance < b.distance;
    return a.id < b.id;
}
} // namespace

SpatialIndex::SpatialIndex(double cellSize) : cellSize_(cellSize) {
    if (!std::isfinite(cellSize) || cellSize <= 0.0)
        throw std::invalid_argument("spatial: cellSize must be finite and > 0");
}

SpatialIndex::Cell SpatialIndex::cellOf(double x, double y) const {
    const double fx = std::floor(x / cellSize_);
    const double fy = std::floor(y / cellSize_);
    constexpr double kLimit = 4.0e18; // safely inside int64
    if (std::abs(fx) > kLimit || std::abs(fy) > kLimit)
        throw std::invalid_argument("spatial: coordinate/cellSize out of range");
    return Cell{static_cast<std::int64_t>(fx), static_cast<std::int64_t>(fy)};
}

void SpatialIndex::addToCell(const SpatialPoint& p) { cells_[cellOf(p.x, p.y)].push_back(p.id); }
void SpatialIndex::removeFromCell(const SpatialPoint& p) {
    auto it = cells_.find(cellOf(p.x, p.y));
    if (it == cells_.end()) return;
    auto& v = it->second;
    v.erase(std::remove(v.begin(), v.end(), p.id), v.end());
    if (v.empty()) cells_.erase(it);
}

void SpatialIndex::insert(std::int64_t id, double x, double y) {
    requirePoint(x, y);
    (void)cellOf(x, y); // range check before mutating
    if (points_.count(id)) throw std::invalid_argument("spatial: duplicate id " + std::to_string(id));
    SpatialPoint p{id, x, y};
    points_.emplace(id, p);
    addToCell(p);
}

bool SpatialIndex::upsert(std::int64_t id, double x, double y) {
    requirePoint(x, y);
    (void)cellOf(x, y);
    auto it = points_.find(id);
    if (it == points_.end()) { insert(id, x, y); return false; }
    removeFromCell(it->second);
    it->second = SpatialPoint{id, x, y};
    addToCell(it->second);
    return true;
}

void SpatialIndex::move(std::int64_t id, double x, double y) {
    requirePoint(x, y);
    (void)cellOf(x, y);
    auto it = points_.find(id);
    if (it == points_.end()) throw std::invalid_argument("spatial: unknown id " + std::to_string(id));
    removeFromCell(it->second);
    it->second = SpatialPoint{id, x, y};
    addToCell(it->second);
}

bool SpatialIndex::remove(std::int64_t id) {
    auto it = points_.find(id);
    if (it == points_.end()) return false;
    removeFromCell(it->second);
    points_.erase(it);
    return true;
}

void SpatialIndex::clear() { points_.clear(); cells_.clear(); }
bool SpatialIndex::contains(std::int64_t id) const { return points_.count(id) != 0; }

std::optional<SpatialPoint> SpatialIndex::get(std::int64_t id) const {
    auto it = points_.find(id);
    if (it == points_.end()) return std::nullopt;
    return it->second;
}

std::vector<SpatialPoint> SpatialIndex::points() const {
    std::vector<SpatialPoint> out;
    out.reserve(points_.size());
    for (const auto& [id, p] : points_) out.push_back(p);
    std::sort(out.begin(), out.end(),
              [](const SpatialPoint& a, const SpatialPoint& b) { return a.id < b.id; });
    return out;
}

std::optional<SpatialRect> SpatialIndex::bounds() const {
    if (points_.empty()) return std::nullopt;
    SpatialRect r{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
                  std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    for (const auto& [id, p] : points_) {
        r.minX = std::min(r.minX, p.x); r.minY = std::min(r.minY, p.y);
        r.maxX = std::max(r.maxX, p.x); r.maxY = std::max(r.maxY, p.y);
    }
    return r;
}

SpatialStats SpatialIndex::stats() const {
    SpatialStats s;
    s.points = points_.size();
    s.cells = cells_.size();
    s.cellSize = cellSize_;
    for (const auto& [cell, ids] : cells_) s.maxCellOccupancy = std::max(s.maxCellOccupancy, ids.size());
    return s;
}

std::vector<std::int64_t> SpatialIndex::candidates(const SpatialRect& rect) const {
    const Cell lo = cellOf(rect.minX, rect.minY);
    const Cell hi = cellOf(rect.maxX, rect.maxY);
    const double spanX = static_cast<double>(hi.cx) - static_cast<double>(lo.cx) + 1.0;
    const double spanY = static_cast<double>(hi.cy) - static_cast<double>(lo.cy) + 1.0;
    // Iterating empty space is never the right plan: scan points instead.
    if (spanX * spanY > static_cast<double>(std::max<std::size_t>(4096, points_.size() * 4))) {
        std::vector<std::int64_t> all;
        all.reserve(points_.size());
        for (const auto& [id, p] : points_) all.push_back(id);
        return all;
    }
    std::vector<std::int64_t> out;
    for (std::int64_t cx = lo.cx; cx <= hi.cx; ++cx)
        for (std::int64_t cy = lo.cy; cy <= hi.cy; ++cy) {
            auto it = cells_.find(Cell{cx, cy});
            if (it != cells_.end()) out.insert(out.end(), it->second.begin(), it->second.end());
        }
    return out;
}

std::vector<SpatialPoint> SpatialIndex::queryRect(const SpatialRect& rect) const {
    requireFinite(rect.minX, "rect.minX"); requireFinite(rect.minY, "rect.minY");
    requireFinite(rect.maxX, "rect.maxX"); requireFinite(rect.maxY, "rect.maxY");
    if (rect.minX > rect.maxX || rect.minY > rect.maxY)
        throw std::invalid_argument("spatial: inverted rect");
    std::vector<SpatialPoint> out;
    for (std::int64_t id : candidates(rect)) {
        const SpatialPoint& p = points_.at(id);
        if (rect.contains(p.x, p.y)) out.push_back(p);
    }
    std::sort(out.begin(), out.end(),
              [](const SpatialPoint& a, const SpatialPoint& b) { return a.id < b.id; });
    return out;
}

std::vector<SpatialHit> SpatialIndex::queryRadius(double cx, double cy, double radius) const {
    requirePoint(cx, cy);
    requireFinite(radius, "radius");
    if (radius < 0.0) throw std::invalid_argument("spatial: negative radius");
    const SpatialRect box{cx - radius, cy - radius, cx + radius, cy + radius};
    std::vector<std::int64_t> cand;
    if (std::isfinite(box.minX) && std::isfinite(box.maxX) && std::isfinite(box.minY) &&
        std::isfinite(box.maxY) && radius <= 1.0e18) {
        cand = candidates(box);
    } else { // astronomical radius: exact scan, never overflow the grid math
        cand.reserve(points_.size());
        for (const auto& [id, p] : points_) cand.push_back(id);
    }
    std::vector<SpatialHit> out;
    for (std::int64_t id : cand) {
        const SpatialPoint& p = points_.at(id);
        const double d = dist(cx, cy, p.x, p.y);
        if (d <= radius) out.push_back(SpatialHit{p.id, p.x, p.y, d});
    }
    std::sort(out.begin(), out.end(), hitOrder);
    return out;
}

std::vector<SpatialHit> SpatialIndex::kNearest(double cx, double cy, std::size_t k,
                                               std::optional<std::int64_t> excludeId) const {
    requirePoint(cx, cy);
    if (k == 0 || points_.empty()) return {};
    // Expanding-radius search over the grid: once the k-th hit is strictly
    // inside the searched radius, nothing outside can displace it.
    double radius = cellSize_;
    for (int iter = 0; iter < 200; ++iter) {
        std::vector<SpatialHit> hits = queryRadius(cx, cy, radius);
        hits.erase(std::remove_if(hits.begin(), hits.end(),
                                  [&](const SpatialHit& h) { return excludeId && h.id == *excludeId; }),
                   hits.end());
        const std::size_t available = points_.size() - (excludeId && contains(*excludeId) ? 1 : 0);
        if (hits.size() >= std::min(k, available) &&
            (hits.size() >= available || hits[std::min(k, hits.size()) - 1].distance < radius)) {
            if (hits.size() > k) hits.resize(k);
            return hits;
        }
        radius *= 2.0;
        if (!std::isfinite(radius)) break;
    }
    // Fallback (astronomical coordinates): exact full scan.
    std::vector<SpatialHit> all;
    for (const auto& [id, p] : points_) {
        if (excludeId && id == *excludeId) continue;
        all.push_back(SpatialHit{id, p.x, p.y, dist(cx, cy, p.x, p.y)});
    }
    std::sort(all.begin(), all.end(), hitOrder);
    if (all.size() > k) all.resize(k);
    return all;
}

std::optional<SpatialHit> SpatialIndex::nearest(double cx, double cy,
                                                std::optional<std::int64_t> excludeId) const {
    auto hits = kNearest(cx, cy, 1, excludeId);
    if (hits.empty()) return std::nullopt;
    return hits.front();
}

std::optional<SpatialHit> SpatialIndex::nearestWithin(double cx, double cy, double maxDistance,
                                                       std::optional<std::int64_t> excludeId) const {
    requireFinite(maxDistance, "maxDistance");
    if (maxDistance < 0.0) throw std::invalid_argument("spatial: negative maxDistance");
    auto hit = nearest(cx, cy, excludeId);
    if (!hit || hit->distance > maxDistance) return std::nullopt;
    return hit;
}

std::string SpatialIndex::explainNearest(double cx, double cy,
                                         std::optional<std::int64_t> excludeId) const {
    auto hits = kNearest(cx, cy, 2, excludeId);
    if (hits.empty()) return "no points in index";
    std::string s = "nearest is id " + std::to_string(hits[0].id) + " at distance " +
                    std::to_string(hits[0].distance);
    if (hits.size() > 1)
        s += "; runner-up id " + std::to_string(hits[1].id) + " at " +
             std::to_string(hits[1].distance) +
             (hits[1].distance == hits[0].distance ? " (tie broken by lower id)" : "");
    return s;
}

json::Value SpatialIndex::toJson() const {
    json::Value::Array arr;
    for (const SpatialPoint& p : points()) {
        json::Value::Array row;
        row.emplace_back(static_cast<double>(p.id));
        row.emplace_back(p.x);
        row.emplace_back(p.y);
        arr.emplace_back(json::Value(std::move(row)));
    }
    json::Value::Object obj;
    obj.emplace_back("format", json::Value("lumen-core7-spatial/1"));
    obj.emplace_back("cellSize", json::Value(cellSize_));
    obj.emplace_back("points", json::Value(std::move(arr)));
    return json::Value(std::move(obj));
}

bool SpatialIndex::fromJson(const json::Value& v, std::string* error) {
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        return false;
    };
    if (!v.isObject()) return fail("spatial: document is not an object");
    for (const auto& [key, val] : v.asObject())
        if (key != "format" && key != "cellSize" && key != "points")
            return fail("spatial: unknown key '" + key + "'");
    const json::Value* fmt = v.find("format");
    if (!fmt || !fmt->isString() || fmt->asString() != "lumen-core7-spatial/1")
        return fail("spatial: bad format tag");
    const json::Value* cs = v.find("cellSize");
    if (!cs || !cs->isNumber()) return fail("spatial: missing cellSize");
    const json::Value* pts = v.find("points");
    if (!pts || !pts->isArray()) return fail("spatial: missing points array");
    try {
        SpatialIndex next(cs->asNumber());
        for (const json::Value& row : pts->asArray()) {
            if (!row.isArray() || row.asArray().size() != 3)
                return fail("spatial: point row is not [id,x,y]");
            const auto& a = row.asArray();
            if (!a[0].isNumber() || !a[1].isNumber() || !a[2].isNumber())
                return fail("spatial: point row has non-number");
            const double idd = a[0].asNumber();
            if (idd != std::floor(idd) || std::abs(idd) > kMaxExactId)
                return fail("spatial: id not an exactly-representable integer");
            next.insert(static_cast<std::int64_t>(idd), a[1].asNumber(), a[2].asNumber());
        }
        *this = std::move(next); // atomic: only reached when fully valid
        return true;
    } catch (const std::invalid_argument& e) {
        return fail(e.what());
    }
}

} // namespace lumen::core7
