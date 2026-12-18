// LUMEN prog16 implementation. See include/lumen/prog16/prog16.hpp.
#include "lumen/prog16/prog16.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <queue>

namespace lumen::prog16 {
namespace {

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
std::size_t countKeys(const ValueMap& values) {
    std::size_t n = 0;
    for (const auto& [fixture, attrs] : values) n += attrs.size();
    return n;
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
EditReport16 fromReport14(const prog14::EditReport14& r) {
    EditReport16 out;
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
EditReport16 fromReport15(const prog15::EditReport15& r) {
    EditReport16 out;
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
// Shared id/name bookkeeping for the id-keyed books: a name is
// taken when another entry (different id) holds it.
template <typename T>
bool nameTaken(const std::map<int, T>& book, const std::string& name,
               int exceptId) {
    std::string wanted = lower(trim(name));
    for (const auto& [id, entry] : book)
        if (id != exceptId && lower(entry.name) == wanted) return true;
    return false;
}
template <typename T>
std::optional<int> nextFree(const std::map<int, T>& book, int from) {
    for (int id = std::max(1, from); id < std::numeric_limits<int>::max();
         ++id)
        if (!book.count(id)) return id;
    return std::nullopt;
}

} // namespace

// ======================================================== bitmap patterns
std::size_t BitmapPattern::onCount() const {
    std::size_t n = 0;
    for (const std::string& row : rows)
        n += static_cast<std::size_t>(std::count(row.begin(), row.end(), '#'));
    return n;
}
bool BitmapPattern::cell(std::size_t x, std::size_t y) const {
    if (y >= rows.size() || x >= rows[y].size()) return false;
    return rows[y][x] == '#';
}
std::vector<std::string> BitmapPattern::validate() const {
    std::vector<std::string> problems;
    if (trim(name).empty()) problems.push_back("bitmap with empty name");
    if (rows.empty()) {
        problems.push_back("bitmap with no rows: " + name);
        return problems;
    }
    if (rows.size() > 64 || width() > 64)
        problems.push_back("bitmap larger than 64x64: " + name);
    if (width() == 0) problems.push_back("bitmap with empty rows: " + name);
    for (const std::string& row : rows) {
        if (row.size() != width())
            problems.push_back("bitmap row width differs: " + name);
        for (char c : row)
            if (c != '#' && c != '.')
                problems.push_back("bitmap cell not #/.: " + name);
    }
    return problems;
}

std::string bitmapOpName(BitmapOp op) {
    switch (op) {
        case BitmapOp::FlipHorizontal: return "flip-horizontal";
        case BitmapOp::FlipVertical: return "flip-vertical";
        case BitmapOp::Rotate90: return "rotate90";
        case BitmapOp::Invert: return "invert";
        case BitmapOp::ShiftLeft: return "shift-left";
        case BitmapOp::ShiftRight: return "shift-right";
        case BitmapOp::ShiftUp: return "shift-up";
        case BitmapOp::ShiftDown: return "shift-down";
    }
    return "invert";
}
std::optional<BitmapOp> bitmapOpFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (BitmapOp op : {BitmapOp::FlipHorizontal, BitmapOp::FlipVertical,
                        BitmapOp::Rotate90, BitmapOp::Invert,
                        BitmapOp::ShiftLeft, BitmapOp::ShiftRight,
                        BitmapOp::ShiftUp, BitmapOp::ShiftDown})
        if (bitmapOpName(op) == n) return op;
    return std::nullopt;
}

namespace {
// Normalise input cells to '#' / '.'; nullopt on a bad character.
std::optional<std::vector<std::string>> normaliseRows(
    const std::vector<std::string>& rows) {
    std::vector<std::string> out;
    for (const std::string& row : rows) {
        std::string clean;
        for (char c : row) {
            if (c == '#' || c == 'X' || c == 'x' || c == '1') clean += '#';
            else if (c == '.' || c == '0' || c == ' ') clean += '.';
            else return std::nullopt;
        }
        out.push_back(std::move(clean));
    }
    return out;
}
} // namespace

bool BitmapBook::add(BitmapPattern pattern, bool replace) {
    pattern.name = trim(pattern.name);
    auto rows = normaliseRows(pattern.rows);
    if (!rows) return false;
    pattern.rows = std::move(*rows);
    if (!pattern.validate().empty()) return false;
    std::string key = lower(pattern.name);
    auto it = patterns_.find(key);
    if (it != patterns_.end()) {
        if (it->second == pattern) return true;
        if (!replace) return false;
    }
    patterns_[key] = std::move(pattern);
    return true;
}
bool BitmapBook::add(const std::string& name,
                     std::vector<std::string> rows, bool replace) {
    BitmapPattern pattern;
    pattern.name = name;
    pattern.rows = std::move(rows);
    return add(std::move(pattern), replace);
}
bool BitmapBook::remove(const std::string& name) {
    return patterns_.erase(lower(trim(name))) > 0;
}
bool BitmapBook::rename(const std::string& name, std::string newName) {
    newName = trim(newName);
    if (newName.empty()) return false;
    auto it = patterns_.find(lower(trim(name)));
    if (it == patterns_.end()) return false;
    std::string newKey = lower(newName);
    if (newKey != it->first && patterns_.count(newKey)) return false;
    BitmapPattern pattern = it->second;
    patterns_.erase(it);
    pattern.name = newName;
    patterns_[newKey] = std::move(pattern);
    return true;
}
bool BitmapBook::duplicate(const std::string& name, std::string newName) {
    const BitmapPattern* source = find(name);
    if (!source) return false;
    BitmapPattern copy = *source;
    copy.name = trim(newName);
    return add(std::move(copy));
}
bool BitmapBook::transform(const std::string& name, BitmapOp op) {
    auto it = patterns_.find(lower(trim(name)));
    if (it == patterns_.end()) return false;
    std::vector<std::string>& rows = it->second.rows;
    const std::size_t w = it->second.width(), h = it->second.height();
    switch (op) {
        case BitmapOp::FlipHorizontal:
            for (std::string& row : rows)
                std::reverse(row.begin(), row.end());
            break;
        case BitmapOp::FlipVertical:
            std::reverse(rows.begin(), rows.end());
            break;
        case BitmapOp::Rotate90: {
            std::vector<std::string> out(w, std::string(h, '.'));
            for (std::size_t y = 0; y < h; ++y)
                for (std::size_t x = 0; x < w; ++x)
                    out[x][h - 1 - y] = rows[y][x];
            rows = std::move(out);
            break;
        }
        case BitmapOp::Invert:
            for (std::string& row : rows)
                for (char& c : row) c = c == '#' ? '.' : '#';
            break;
        case BitmapOp::ShiftLeft:
            for (std::string& row : rows)
                if (w > 1) std::rotate(row.begin(), row.begin() + 1, row.end());
            break;
        case BitmapOp::ShiftRight:
            for (std::string& row : rows)
                if (w > 1)
                    std::rotate(row.rbegin(), row.rbegin() + 1, row.rend());
            break;
        case BitmapOp::ShiftUp:
            if (h > 1) std::rotate(rows.begin(), rows.begin() + 1, rows.end());
            break;
        case BitmapOp::ShiftDown:
            if (h > 1)
                std::rotate(rows.rbegin(), rows.rbegin() + 1, rows.rend());
            break;
    }
    return true;
}
bool BitmapBook::setCell(const std::string& name, std::size_t x,
                         std::size_t y, bool on) {
    auto it = patterns_.find(lower(trim(name)));
    if (it == patterns_.end() || y >= it->second.height() ||
        x >= it->second.width())
        return false;
    it->second.rows[y][x] = on ? '#' : '.';
    return true;
}
const BitmapPattern* BitmapBook::find(const std::string& name) const {
    auto it = patterns_.find(lower(trim(name)));
    return it == patterns_.end() ? nullptr : &it->second;
}
std::vector<BitmapPattern> BitmapBook::list() const {
    std::vector<BitmapPattern> out;
    for (const auto& [key, pattern] : patterns_) out.push_back(pattern);
    return out;
}
std::vector<BitmapPattern> BitmapBook::search(
    const std::string& needle) const {
    std::vector<BitmapPattern> out;
    for (const BitmapPattern& pattern : list())
        if (containsText(pattern.name, needle) ||
            containsText(pattern.notes, needle))
            out.push_back(pattern);
    return out;
}
namespace {
std::vector<FixtureId> cleanOrder(const std::vector<FixtureId>& fixtures) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    for (FixtureId id : fixtures)
        if (prog2::validFixture(id) && seen.insert(id).second)
            out.push_back(id);
    return out;
}
} // namespace
ValueMap BitmapBook::planApply(const std::string& name,
                               const std::vector<FixtureId>& fixtures,
                               const std::string& attribute, double onValue,
                               double offValue, bool writeOff,
                               bool tile) const {
    ValueMap plan;
    const BitmapPattern* pattern = find(name);
    std::string attr = prog2::normalizeAttr(attribute);
    if (!pattern || attr.empty() || !finite(onValue) || !finite(offValue))
        return plan;
    std::vector<FixtureId> order = cleanOrder(fixtures);
    const std::size_t cells = pattern->cellCount();
    if (cells == 0) return plan;
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (i >= cells && !tile) break;
        std::size_t cellIndex = i % cells;
        bool on = pattern->cell(cellIndex % pattern->width(),
                                cellIndex / pattern->width());
        if (on) plan[order[i]][attr] = prog2::clamp01(onValue);
        else if (writeOff) plan[order[i]][attr] = prog2::clamp01(offValue);
    }
    return plan;
}
std::pair<std::size_t, std::size_t> BitmapBook::coverage(
    const std::string& name, const std::vector<FixtureId>& fixtures,
    bool tile) const {
    const BitmapPattern* pattern = find(name);
    std::size_t total = cleanOrder(fixtures).size();
    if (!pattern) return {0, total};
    std::size_t covered =
        tile ? total : std::min(total, pattern->cellCount());
    return {covered, total - covered};
}
std::vector<std::string> BitmapBook::validate() const {
    std::vector<std::string> problems;
    for (const BitmapPattern& pattern : list())
        for (const std::string& p : pattern.validate())
            problems.push_back(p);
    return problems;
}
void BitmapBook::setAll(std::map<std::string, BitmapPattern> all) {
    patterns_.clear();
    for (auto& [key, pattern] : all) add(std::move(pattern), true);
}

// ========================================================== size masters
double SizeMaster::scaleValue(double value) const {
    if (!finite(value)) return value;
    return prog2::clamp01(center + (value - center) * size);
}
std::vector<std::string> SizeMaster::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("size master with non-positive id");
    if (trim(name).empty()) problems.push_back("size master with empty name");
    if (fixtures.empty())
        problems.push_back("size master with no fixtures: " + name);
    for (FixtureId fixture : fixtures)
        if (!prog2::validFixture(fixture))
            problems.push_back("size master with invalid fixture: " + name);
    if (!finite(center) || center < 0.0 || center > 1.0)
        problems.push_back("size master centre outside 0..1: " + name);
    if (!finite(size) || size < 0.0 || size > 2.0)
        problems.push_back("size master size outside 0..2: " + name);
    return problems;
}

SizeMaster* SizeBook::findMut(int id) {
    auto it = masters_.find(id);
    return it == masters_.end() ? nullptr : &it->second;
}
bool SizeBook::add(SizeMaster master, bool replace, bool force) {
    master.name = trim(master.name);
    master.attribute = prog2::normalizeAttr(master.attribute);
    if (!master.validate().empty()) return false;
    if (nameTaken(masters_, master.name, master.id)) return false;
    auto it = masters_.find(master.id);
    if (it != masters_.end()) {
        if (it->second == master) return true;
        if (!replace) return false;
        if (it->second.locked && !force) return false;
    }
    masters_[master.id] = std::move(master);
    return true;
}
bool SizeBook::remove(int id, bool force) {
    SizeMaster* master = findMut(id);
    if (!master || (master->locked && !force)) return false;
    masters_.erase(id);
    return true;
}
bool SizeBook::rename(int id, std::string name) {
    SizeMaster* master = findMut(id);
    name = trim(name);
    if (!master || name.empty() || nameTaken(masters_, name, id))
        return false;
    master->name = name;
    return true;
}
bool SizeBook::setSize(int id, double size, bool force) {
    SizeMaster* master = findMut(id);
    if (!master || (master->locked && !force) || !finite(size) ||
        size < 0.0 || size > 2.0)
        return false;
    master->size = size;
    return true;
}
bool SizeBook::setCenter(int id, double center, bool force) {
    SizeMaster* master = findMut(id);
    if (!master || (master->locked && !force) || !finite(center) ||
        center < 0.0 || center > 1.0)
        return false;
    master->center = center;
    return true;
}
bool SizeBook::setEnabled(int id, bool enabled) {
    SizeMaster* master = findMut(id);
    if (!master) return false;
    master->enabled = enabled;
    return true;
}
bool SizeBook::setLocked(int id, bool locked) {
    SizeMaster* master = findMut(id);
    if (!master) return false;
    master->locked = locked;
    return true;
}
bool SizeBook::addFixture(int id, FixtureId fixture) {
    SizeMaster* master = findMut(id);
    if (!master || !prog2::validFixture(fixture)) return false;
    return master->fixtures.insert(fixture).second;
}
bool SizeBook::removeFixture(int id, FixtureId fixture) {
    SizeMaster* master = findMut(id);
    if (!master || master->fixtures.size() <= 1) return false;
    return master->fixtures.erase(fixture) > 0;
}
bool SizeBook::duplicate(int id, int newId, std::string name) {
    const SizeMaster* source = find(id);
    if (!source) return false;
    SizeMaster copy = *source;
    copy.id = newId;
    copy.name = trim(name);
    copy.locked = false;
    return add(std::move(copy));
}
const SizeMaster* SizeBook::find(int id) const {
    auto it = masters_.find(id);
    return it == masters_.end() ? nullptr : &it->second;
}
const SizeMaster* SizeBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, master] : masters_)
        if (lower(master.name) == wanted) return &master;
    return nullptr;
}
std::vector<SizeMaster> SizeBook::list() const {
    std::vector<SizeMaster> out;
    for (const auto& [id, master] : masters_) out.push_back(master);
    return out;
}
std::vector<SizeMaster> SizeBook::search(const std::string& needle) const {
    std::vector<SizeMaster> out;
    for (const SizeMaster& master : list())
        if (containsText(master.name, needle) ||
            containsText(master.attribute, needle) ||
            containsText(master.notes, needle))
            out.push_back(master);
    return out;
}
std::optional<int> SizeBook::nextFreeId(int from) const {
    return nextFree(masters_, from);
}
namespace {
bool masterCovers(const SizeMaster& master, FixtureId fixture,
                  const std::string& attribute) {
    return master.enabled && master.fixtures.count(fixture) > 0 &&
           (master.attribute.empty() ||
            master.attribute == prog2::normalizeAttr(attribute));
}
} // namespace
double SizeBook::scaleFor(FixtureId fixture, const std::string& attribute,
                          double value) const {
    if (!finite(value)) return value;
    double out = value;
    for (const auto& [id, master] : masters_)
        if (masterCovers(master, fixture, attribute))
            out = master.scaleValue(out);
    return out;
}
bool SizeBook::covers(FixtureId fixture,
                      const std::string& attribute) const {
    for (const auto& [id, master] : masters_)
        if (masterCovers(master, fixture, attribute) &&
            std::abs(master.size - 1.0) > 1e-12)
            return true;
    return false;
}
ValueMap SizeBook::applyTo(const ValueMap& values, bool onlyAffected) const {
    ValueMap out;
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs) {
            double scaled = scaleFor(fixture, attr, value);
            if (!onlyAffected || std::abs(scaled - value) > 1e-12)
                out[fixture][attr] = scaled;
        }
    return out;
}
std::vector<std::pair<FixtureId, std::string>> SizeBook::affectedKeys(
    const ValueMap& values) const {
    std::vector<std::pair<FixtureId, std::string>> out;
    for (const auto& [fixture, attrs] : applyTo(values, true))
        for (const auto& [attr, value] : attrs)
            out.push_back({fixture, attr});
    return out;
}
std::vector<SizeMaster> SizeBook::forFixture(FixtureId fixture) const {
    std::vector<SizeMaster> out;
    for (const SizeMaster& master : list())
        if (master.fixtures.count(fixture)) out.push_back(master);
    return out;
}
std::vector<std::string> SizeBook::validate() const {
    std::vector<std::string> problems;
    for (const SizeMaster& master : list())
        for (const std::string& p : master.validate())
            problems.push_back(p);
    return problems;
}
void SizeBook::setAll(std::map<int, SizeMaster> all) {
    masters_.clear();
    for (auto& [id, master] : all) add(std::move(master), true, true);
}

// ========================================================= look sequence
std::string sequenceModeName(SequenceMode m) {
    switch (m) {
        case SequenceMode::Loop: return "loop";
        case SequenceMode::Once: return "once";
        case SequenceMode::PingPong: return "ping-pong";
    }
    return "loop";
}
std::optional<SequenceMode> sequenceModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (SequenceMode m :
         {SequenceMode::Loop, SequenceMode::Once, SequenceMode::PingPong})
        if (sequenceModeName(m) == n) return m;
    return std::nullopt;
}

std::size_t LookStep::keyCount() const { return countKeys(values); }
std::vector<std::string> LookStep::validate() const {
    std::vector<std::string> problems;
    if (trim(name).empty()) problems.push_back("look step with empty name");
    if (!finite(fadeBeats) || fadeBeats < 0.0)
        problems.push_back("look step with negative fade: " + name);
    return problems;
}

ValueMap LookBook::sanitise(const ValueMap& values) {
    return sanitiseValues(values);
}
bool LookBook::addStep(LookStep step, bool replace) {
    step.name = trim(step.name);
    step.values = sanitise(step.values);
    if (!step.validate().empty()) return false;
    if (auto existing = indexOf(step.name)) {
        if (steps_[*existing] == step) return true;
        if (!replace) return false;
        steps_[*existing] = std::move(step);
        return true;
    }
    steps_.push_back(std::move(step));
    return true;
}
bool LookBook::addStep(const std::string& name, const ValueMap& values,
                       double fadeBeats, bool replace) {
    LookStep step;
    step.name = name;
    step.values = values;
    step.fadeBeats = fadeBeats;
    return addStep(std::move(step), replace);
}
bool LookBook::insertStep(std::size_t index, LookStep step) {
    step.name = trim(step.name);
    step.values = sanitise(step.values);
    if (index > steps_.size() || !step.validate().empty() ||
        indexOf(step.name))
        return false;
    steps_.insert(steps_.begin() + static_cast<std::ptrdiff_t>(index),
                  std::move(step));
    if (current_ >= static_cast<int>(index)) ++current_;
    return true;
}
bool LookBook::removeStep(std::size_t index) {
    if (index >= steps_.size()) return false;
    steps_.erase(steps_.begin() + static_cast<std::ptrdiff_t>(index));
    if (current_ == static_cast<int>(index)) current_ = -1;
    else if (current_ > static_cast<int>(index)) --current_;
    if (steps_.empty()) resetCursor();
    return true;
}
bool LookBook::removeStep(const std::string& name) {
    auto index = indexOf(name);
    return index && removeStep(*index);
}
bool LookBook::moveStep(std::size_t from, std::size_t to) {
    if (from >= steps_.size() || to >= steps_.size()) return false;
    if (from == to) return true;
    LookStep step = steps_[from];
    steps_.erase(steps_.begin() + static_cast<std::ptrdiff_t>(from));
    steps_.insert(steps_.begin() + static_cast<std::ptrdiff_t>(to),
                  std::move(step));
    // Cursor follows its step.
    if (current_ == static_cast<int>(from)) current_ = static_cast<int>(to);
    else if (from < static_cast<std::size_t>(std::max(current_, 0)) &&
             to >= static_cast<std::size_t>(std::max(current_, 0)) &&
             current_ >= 0)
        --current_;
    else if (current_ >= 0 &&
             from > static_cast<std::size_t>(current_) &&
             to <= static_cast<std::size_t>(current_))
        ++current_;
    return true;
}
bool LookBook::renameStep(std::size_t index, std::string name) {
    name = trim(name);
    if (index >= steps_.size() || name.empty()) return false;
    if (auto clash = indexOf(name); clash && *clash != index) return false;
    steps_[index].name = name;
    return true;
}
bool LookBook::duplicateStep(std::size_t index, std::string name) {
    if (index >= steps_.size()) return false;
    LookStep copy = steps_[index];
    copy.name = trim(name);
    return addStep(std::move(copy));
}
void LookBook::clear() {
    steps_.clear();
    resetCursor();
}
std::optional<std::size_t> LookBook::indexOf(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (std::size_t i = 0; i < steps_.size(); ++i)
        if (lower(steps_[i].name) == wanted) return i;
    return std::nullopt;
}
const LookStep* LookBook::find(const std::string& name) const {
    auto index = indexOf(name);
    return index ? &steps_[*index] : nullptr;
}
bool LookBook::goTo(std::size_t index) {
    if (index >= steps_.size()) return false;
    current_ = static_cast<int>(index);
    return true;
}
bool LookBook::goTo(const std::string& name) {
    auto index = indexOf(name);
    return index && goTo(*index);
}
void LookBook::resetCursor() {
    current_ = -1;
    direction_ = 1;
}
std::optional<std::size_t> LookBook::peekNext() const {
    if (steps_.empty()) return std::nullopt;
    if (current_ < 0) return 0;
    const int last = static_cast<int>(steps_.size()) - 1;
    switch (mode) {
        case SequenceMode::Loop:
            return static_cast<std::size_t>(current_ >= last ? 0
                                                             : current_ + 1);
        case SequenceMode::Once:
            if (current_ >= last) return std::nullopt;
            return static_cast<std::size_t>(current_ + 1);
        case SequenceMode::PingPong: {
            if (steps_.size() == 1) return 0;
            int next = current_ + direction_;
            if (next > last) next = last - 1;
            if (next < 0) next = 1;
            return static_cast<std::size_t>(next);
        }
    }
    return std::nullopt;
}
std::optional<std::size_t> LookBook::peekPrevious() const {
    if (steps_.empty()) return std::nullopt;
    const int last = static_cast<int>(steps_.size()) - 1;
    if (current_ < 0) return static_cast<std::size_t>(last);
    switch (mode) {
        case SequenceMode::Loop:
            return static_cast<std::size_t>(current_ <= 0 ? last
                                                          : current_ - 1);
        case SequenceMode::Once:
            if (current_ <= 0) return std::nullopt;
            return static_cast<std::size_t>(current_ - 1);
        case SequenceMode::PingPong: {
            if (steps_.size() == 1) return 0;
            int prev = current_ - direction_;
            if (prev > last) prev = last - 1;
            if (prev < 0) prev = 1;
            return static_cast<std::size_t>(prev);
        }
    }
    return std::nullopt;
}
std::optional<std::size_t> LookBook::next() {
    auto target = peekNext();
    if (!target) return std::nullopt;
    if (mode == SequenceMode::PingPong && steps_.size() > 1 &&
        current_ >= 0) {
        const int last = static_cast<int>(steps_.size()) - 1;
        if (current_ + direction_ > last) direction_ = -1;
        else if (current_ + direction_ < 0) direction_ = 1;
    }
    current_ = static_cast<int>(*target);
    return target;
}
std::optional<std::size_t> LookBook::previous() {
    auto target = peekPrevious();
    if (!target) return std::nullopt;
    if (mode == SequenceMode::PingPong && steps_.size() > 1 &&
        current_ >= 0) {
        const int last = static_cast<int>(steps_.size()) - 1;
        if (current_ - direction_ > last) direction_ = 1;
        else if (current_ - direction_ < 0) direction_ = -1;
    }
    current_ = static_cast<int>(*target);
    return target;
}
bool LookBook::atEnd() const {
    return mode == SequenceMode::Once && !steps_.empty() &&
           current_ == static_cast<int>(steps_.size()) - 1;
}
bool LookBook::atStart() const {
    return mode == SequenceMode::Once && current_ == 0;
}
double LookBook::progress() const {
    if (current_ < 0 || steps_.size() <= 1) return 0.0;
    return static_cast<double>(current_) /
           static_cast<double>(steps_.size() - 1);
}
ValueMap LookBook::planCurrent() const {
    if (current_ < 0 || current_ >= static_cast<int>(steps_.size()))
        return {};
    return steps_[static_cast<std::size_t>(current_)].values;
}
ValueMap LookBook::blendToNext(double t) const {
    ValueMap current = planCurrent();
    auto target = peekNext();
    if (!target || current_ < 0) return current;
    if (static_cast<int>(*target) == current_) return current;
    const ValueMap& nextValues = steps_[*target].values;
    double clamped = finite(t) ? std::clamp(t, 0.0, 1.0) : 0.0;
    ValueMap out;
    std::set<std::pair<FixtureId, std::string>> keys;
    for (const auto& [fixture, attrs] : current)
        for (const auto& [attr, value] : attrs) keys.insert({fixture, attr});
    for (const auto& [fixture, attrs] : nextValues)
        for (const auto& [attr, value] : attrs) keys.insert({fixture, attr});
    auto lookup = [](const ValueMap& values, FixtureId fixture,
                     const std::string& attr) {
        auto fi = values.find(fixture);
        if (fi == values.end()) return 0.0;
        auto ai = fi->second.find(attr);
        return ai == fi->second.end() ? 0.0 : ai->second;
    };
    for (const auto& [fixture, attr] : keys) {
        double a = lookup(current, fixture, attr);
        double b = lookup(nextValues, fixture, attr);
        out[fixture][attr] = prog2::clamp01(a + (b - a) * clamped);
    }
    return out;
}
std::vector<std::string> LookBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> seen;
    for (const LookStep& step : steps_) {
        for (const std::string& p : step.validate()) problems.push_back(p);
        if (!seen.insert(lower(step.name)).second)
            problems.push_back("duplicate look step name: " + step.name);
    }
    if (current_ >= static_cast<int>(steps_.size()))
        problems.push_back("look cursor past last step");
    return problems;
}
void LookBook::setAll(std::vector<LookStep> steps, SequenceMode modeValue,
                      int current, int direction) {
    steps_.clear();
    mode = modeValue;
    for (LookStep& step : steps) addStep(std::move(step), true);
    current_ = (current >= 0 && current < static_cast<int>(steps_.size()))
                   ? current
                   : -1;
    direction_ = direction < 0 ? -1 : 1;
}

// ======================================================== value watchdog
std::string violationKindName(ViolationKind k) {
    switch (k) {
        case ViolationKind::BelowMin: return "below-min";
        case ViolationKind::AboveMax: return "above-max";
        case ViolationKind::InForbiddenBand: return "forbidden-band";
    }
    return "below-min";
}

bool RangeGuard::appliesTo(FixtureId fixture,
                           const std::string& attr) const {
    return enabled && attribute == prog2::normalizeAttr(attr) &&
           (fixtures.empty() || fixtures.count(fixture) > 0);
}
double RangeGuard::nearestLegal(double value) const {
    if (!finite(value)) return minValue;
    double out = std::clamp(value, minValue, maxValue);
    if (hasForbiddenBand() && out > forbiddenLow && out < forbiddenHigh) {
        // Nearest band edge; ties go to the low edge.
        out = (out - forbiddenLow <= forbiddenHigh - out) ? forbiddenLow
                                                          : forbiddenHigh;
    }
    return prog2::clamp01(out);
}
std::vector<std::string> RangeGuard::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("range guard with non-positive id");
    if (trim(name).empty()) problems.push_back("range guard with empty name");
    if (prog2::normalizeAttr(attribute).empty())
        problems.push_back("range guard with empty attribute: " + name);
    if (!finite(minValue) || !finite(maxValue) || minValue < 0.0 ||
        maxValue > 1.0 || minValue > maxValue)
        problems.push_back("range guard allowed range invalid: " + name);
    if (forbiddenLow >= 0.0 &&
        (!finite(forbiddenLow) || !finite(forbiddenHigh) ||
         forbiddenHigh < forbiddenLow || forbiddenLow < minValue ||
         forbiddenHigh > maxValue))
        problems.push_back("range guard forbidden band invalid: " + name);
    for (FixtureId fixture : fixtures)
        if (!prog2::validFixture(fixture))
            problems.push_back("range guard with invalid fixture: " + name);
    return problems;
}

RangeGuard* WatchdogBook::findMut(int id) {
    auto it = guards_.find(id);
    return it == guards_.end() ? nullptr : &it->second;
}
bool WatchdogBook::add(RangeGuard guard, bool replace, bool force) {
    guard.name = trim(guard.name);
    guard.attribute = prog2::normalizeAttr(guard.attribute);
    if (!guard.validate().empty()) return false;
    if (nameTaken(guards_, guard.name, guard.id)) return false;
    auto it = guards_.find(guard.id);
    if (it != guards_.end()) {
        if (it->second == guard) return true;
        if (!replace) return false;
        if (it->second.locked && !force) return false;
    }
    guards_[guard.id] = std::move(guard);
    return true;
}
bool WatchdogBook::remove(int id, bool force) {
    RangeGuard* guard = findMut(id);
    if (!guard || (guard->locked && !force)) return false;
    guards_.erase(id);
    return true;
}
bool WatchdogBook::rename(int id, std::string name) {
    RangeGuard* guard = findMut(id);
    name = trim(name);
    if (!guard || name.empty() || nameTaken(guards_, name, id)) return false;
    guard->name = name;
    return true;
}
bool WatchdogBook::setEnabled(int id, bool enabled) {
    RangeGuard* guard = findMut(id);
    if (!guard) return false;
    guard->enabled = enabled;
    return true;
}
bool WatchdogBook::setLocked(int id, bool locked) {
    RangeGuard* guard = findMut(id);
    if (!guard) return false;
    guard->locked = locked;
    return true;
}
bool WatchdogBook::duplicate(int id, int newId, std::string name) {
    const RangeGuard* source = find(id);
    if (!source) return false;
    RangeGuard copy = *source;
    copy.id = newId;
    copy.name = trim(name);
    copy.locked = false;
    return add(std::move(copy));
}
const RangeGuard* WatchdogBook::find(int id) const {
    auto it = guards_.find(id);
    return it == guards_.end() ? nullptr : &it->second;
}
const RangeGuard* WatchdogBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, guard] : guards_)
        if (lower(guard.name) == wanted) return &guard;
    return nullptr;
}
std::vector<RangeGuard> WatchdogBook::list() const {
    std::vector<RangeGuard> out;
    for (const auto& [id, guard] : guards_) out.push_back(guard);
    return out;
}
std::vector<RangeGuard> WatchdogBook::search(
    const std::string& needle) const {
    std::vector<RangeGuard> out;
    for (const RangeGuard& guard : list())
        if (containsText(guard.name, needle) ||
            containsText(guard.attribute, needle) ||
            containsText(guard.notes, needle))
            out.push_back(guard);
    return out;
}
std::vector<RangeGuard> WatchdogBook::guardsFor(
    const std::string& attribute) const {
    std::vector<RangeGuard> out;
    std::string attr = prog2::normalizeAttr(attribute);
    for (const RangeGuard& guard : list())
        if (guard.enabled && guard.attribute == attr) out.push_back(guard);
    return out;
}
std::optional<int> WatchdogBook::nextFreeId(int from) const {
    return nextFree(guards_, from);
}
std::vector<GuardViolation> WatchdogBook::check(
    const ValueMap& values) const {
    std::vector<GuardViolation> out;
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs)
            for (const auto& [id, guard] : guards_) {
                if (!guard.appliesTo(fixture, attr)) continue;
                GuardViolation violation;
                violation.fixture = fixture;
                violation.attribute = prog2::normalizeAttr(attr);
                violation.value = value;
                violation.guardId = id;
                violation.suggested = guard.nearestLegal(value);
                if (!finite(value) || value < guard.minValue - 1e-12)
                    violation.kind = ViolationKind::BelowMin;
                else if (value > guard.maxValue + 1e-12)
                    violation.kind = ViolationKind::AboveMax;
                else if (guard.hasForbiddenBand() &&
                         value > guard.forbiddenLow + 1e-12 &&
                         value < guard.forbiddenHigh - 1e-12)
                    violation.kind = ViolationKind::InForbiddenBand;
                else
                    continue;
                out.push_back(violation);
            }
    std::sort(out.begin(), out.end(),
              [](const GuardViolation& a, const GuardViolation& b) {
                  if (a.fixture != b.fixture) return a.fixture < b.fixture;
                  if (a.attribute != b.attribute)
                      return a.attribute < b.attribute;
                  return a.guardId < b.guardId;
              });
    return out;
}
ValueMap WatchdogBook::planFix(const ValueMap& values) const {
    ValueMap plan;
    std::set<std::pair<FixtureId, std::string>> violating;
    for (const GuardViolation& v : check(values))
        violating.insert({v.fixture, v.attribute});
    for (const auto& [fixture, attr] : violating) {
        double value = values.at(fixture).at(attr);
        // Apply every guard on the key in id order until stable;
        // conflicting guards settle wherever the cap leaves them,
        // and check() on the result will still report it.
        for (int pass = 0; pass < 16; ++pass) {
            double before = value;
            for (const auto& [id, guard] : guards_)
                if (guard.appliesTo(fixture, attr))
                    value = guard.nearestLegal(value);
            if (std::abs(value - before) <= 1e-12) break;
        }
        plan[fixture][attr] = value;
    }
    return plan;
}
std::vector<std::string> WatchdogBook::validate() const {
    std::vector<std::string> problems;
    for (const RangeGuard& guard : list())
        for (const std::string& p : guard.validate()) problems.push_back(p);
    return problems;
}
void WatchdogBook::setAll(std::map<int, RangeGuard> all) {
    guards_.clear();
    for (auto& [id, guard] : all) add(std::move(guard), true, true);
}

// ========================================================= attribute gangs
double AttrGang::drive(double masterValue) const {
    if (!finite(masterValue)) return prog2::clamp01(offset);
    return prog2::clamp01(offset + ratio * masterValue);
}
std::vector<std::string> AttrGang::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("gang with non-positive id");
    if (trim(name).empty()) problems.push_back("gang with empty name");
    std::string m = prog2::normalizeAttr(master);
    std::string s = prog2::normalizeAttr(slave);
    if (m.empty() || s.empty())
        problems.push_back("gang with empty master/slave: " + name);
    else if (m == s)
        problems.push_back("gang master equals slave: " + name);
    if (!finite(ratio) || ratio < -4.0 || ratio > 4.0)
        problems.push_back("gang ratio outside -4..4: " + name);
    if (!finite(offset) || offset < -1.0 || offset > 1.0)
        problems.push_back("gang offset outside -1..1: " + name);
    for (FixtureId fixture : fixtures)
        if (!prog2::validFixture(fixture))
            problems.push_back("gang with invalid fixture: " + name);
    return problems;
}

AttrGang* GangBook::findMut(int id) {
    auto it = gangs_.find(id);
    return it == gangs_.end() ? nullptr : &it->second;
}
bool GangBook::add(AttrGang gang, bool replace, bool force) {
    gang.name = trim(gang.name);
    gang.master = prog2::normalizeAttr(gang.master);
    gang.slave = prog2::normalizeAttr(gang.slave);
    if (!gang.validate().empty()) return false;
    if (nameTaken(gangs_, gang.name, gang.id)) return false;
    auto it = gangs_.find(gang.id);
    if (it != gangs_.end()) {
        if (it->second == gang) return true;
        if (!replace) return false;
        if (it->second.locked && !force) return false;
    }
    gangs_[gang.id] = std::move(gang);
    return true;
}
bool GangBook::remove(int id, bool force) {
    AttrGang* gang = findMut(id);
    if (!gang || (gang->locked && !force)) return false;
    gangs_.erase(id);
    return true;
}
bool GangBook::rename(int id, std::string name) {
    AttrGang* gang = findMut(id);
    name = trim(name);
    if (!gang || name.empty() || nameTaken(gangs_, name, id)) return false;
    gang->name = name;
    return true;
}
bool GangBook::setRatio(int id, double ratio, bool force) {
    AttrGang* gang = findMut(id);
    if (!gang || (gang->locked && !force) || !finite(ratio) ||
        ratio < -4.0 || ratio > 4.0)
        return false;
    gang->ratio = ratio;
    return true;
}
bool GangBook::setOffset(int id, double offset, bool force) {
    AttrGang* gang = findMut(id);
    if (!gang || (gang->locked && !force) || !finite(offset) ||
        offset < -1.0 || offset > 1.0)
        return false;
    gang->offset = offset;
    return true;
}
bool GangBook::setEnabled(int id, bool enabled) {
    AttrGang* gang = findMut(id);
    if (!gang) return false;
    gang->enabled = enabled;
    return true;
}
bool GangBook::setLocked(int id, bool locked) {
    AttrGang* gang = findMut(id);
    if (!gang) return false;
    gang->locked = locked;
    return true;
}
bool GangBook::duplicate(int id, int newId, std::string name) {
    const AttrGang* source = find(id);
    if (!source) return false;
    AttrGang copy = *source;
    copy.id = newId;
    copy.name = trim(name);
    copy.locked = false;
    return add(std::move(copy));
}
const AttrGang* GangBook::find(int id) const {
    auto it = gangs_.find(id);
    return it == gangs_.end() ? nullptr : &it->second;
}
const AttrGang* GangBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, gang] : gangs_)
        if (lower(gang.name) == wanted) return &gang;
    return nullptr;
}
std::vector<AttrGang> GangBook::list() const {
    std::vector<AttrGang> out;
    for (const auto& [id, gang] : gangs_) out.push_back(gang);
    return out;
}
std::vector<AttrGang> GangBook::search(const std::string& needle) const {
    std::vector<AttrGang> out;
    for (const AttrGang& gang : list())
        if (containsText(gang.name, needle) ||
            containsText(gang.master, needle) ||
            containsText(gang.slave, needle) ||
            containsText(gang.notes, needle))
            out.push_back(gang);
    return out;
}
std::vector<AttrGang> GangBook::driving(
    const std::string& slaveAttribute) const {
    std::vector<AttrGang> out;
    std::string attr = prog2::normalizeAttr(slaveAttribute);
    for (const AttrGang& gang : list())
        if (gang.enabled && gang.slave == attr) out.push_back(gang);
    return out;
}
std::vector<AttrGang> GangBook::drivenBy(
    const std::string& masterAttribute) const {
    std::vector<AttrGang> out;
    std::string attr = prog2::normalizeAttr(masterAttribute);
    for (const AttrGang& gang : list())
        if (gang.enabled && gang.master == attr) out.push_back(gang);
    return out;
}
std::optional<int> GangBook::nextFreeId(int from) const {
    return nextFree(gangs_, from);
}
std::vector<std::vector<std::string>> GangBook::cycles() const {
    // Attribute graph of enabled gangs; an attribute is in a
    // cycle when it can reach itself. Report each strongly
    // connected set once (small graphs: reachability is fine).
    std::map<std::string, std::set<std::string>> edges;
    for (const auto& [id, gang] : gangs_)
        if (gang.enabled) edges[gang.master].insert(gang.slave);
    auto reaches = [&](const std::string& from, const std::string& to) {
        std::queue<std::string> queue;
        std::set<std::string> seen;
        queue.push(from);
        while (!queue.empty()) {
            std::string node = queue.front();
            queue.pop();
            auto it = edges.find(node);
            if (it == edges.end()) continue;
            for (const std::string& next : it->second) {
                if (next == to) return true;
                if (seen.insert(next).second) queue.push(next);
            }
        }
        return false;
    };
    std::vector<std::vector<std::string>> out;
    std::set<std::string> assigned;
    for (const auto& [attr, targets] : edges) {
        if (assigned.count(attr) || !reaches(attr, attr)) continue;
        std::vector<std::string> component;
        for (const auto& [other, otherTargets] : edges)
            if (reaches(attr, other) && reaches(other, attr)) {
                component.push_back(other);
                assigned.insert(other);
            }
        std::sort(component.begin(), component.end());
        out.push_back(std::move(component));
    }
    return out;
}
ValueMap GangBook::planFrom(const ValueMap& values) const {
    ValueMap working = sanitiseValues(values);
    ValueMap plan;
    const std::size_t maxPasses = gangs_.size() + 1;
    for (std::size_t pass = 0; pass < maxPasses; ++pass) {
        bool changed = false;
        for (const auto& [id, gang] : gangs_) {
            if (!gang.enabled) continue;
            // Snapshot fixture ids: writing slaves may add keys.
            std::vector<FixtureId> fixtures;
            for (const auto& [fixture, attrs] : working)
                if (gang.appliesTo(fixture) && attrs.count(gang.master))
                    fixtures.push_back(fixture);
            for (FixtureId fixture : fixtures) {
                double driven =
                    gang.drive(working[fixture].at(gang.master));
                auto existing = working[fixture].find(gang.slave);
                if (existing == working[fixture].end() ||
                    std::abs(existing->second - driven) > 1e-12)
                    changed = true;
                working[fixture][gang.slave] = driven;
                plan[fixture][gang.slave] = driven;
            }
        }
        if (!changed) break;
    }
    return plan;
}
std::vector<std::string> GangBook::validate() const {
    std::vector<std::string> problems;
    for (const AttrGang& gang : list())
        for (const std::string& p : gang.validate()) problems.push_back(p);
    for (const std::vector<std::string>& cycle : cycles()) {
        std::string joined;
        for (const std::string& attr : cycle)
            joined += (joined.empty() ? "" : " -> ") + attr;
        problems.push_back("gang attribute cycle: " + joined);
    }
    return problems;
}
void GangBook::setAll(std::map<int, AttrGang> all) {
    gangs_.clear();
    for (auto& [id, gang] : all) add(std::move(gang), true, true);
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog16Desk::desk() {
    return prog15.prog14.prog13.prog12.prog11.prog10.prog9.prog8.prog7
        .prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog16Desk::desk() const {
    return prog15.prog14.prog13.prog12.prog11.prog10.prog9.prog8.prog7
        .prog6.prog5.prog4.prog3.desk;
}
void Prog16Desk::journal(const std::string& kind, const std::string& label,
                         std::size_t applied, std::size_t skipped, bool ok) {
    prog15.prog14.prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6
        .prog5.journal.record(kind, label, "", applied, skipped, ok);
}
EditReport16 Prog16Desk::writePlan(const ValueMap& plan,
                                   prog14::ProvenanceSource source,
                                   const std::string& label, bool merge) {
    EditReport16 report;
    report.blind = desk().blind();
    if (plan.empty()) {
        report.skippedOther = 1;
        return report;
    }
    return fromReport14(
        prog15.prog14.applyValues(plan, merge, source, label));
}
EditReport16 Prog16Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    return fromReport15(prog15.setAttribute(attribute, value, fade, delay));
}
EditReport16 Prog16Desk::applyValues(const ValueMap& values, bool merge) {
    return fromReport15(prog15.applyValues(values, merge));
}

EditReport16 Prog16Desk::applyBitmapSelection(const std::string& name,
                                              const std::string& attribute,
                                              double onValue,
                                              double offValue, bool writeOff,
                                              bool tile) {
    const std::vector<FixtureId>& selection =
        desk().activeProgrammer().selection().ids();
    ValueMap plan = bitmaps.planApply(name, selection, attribute, onValue,
                                      offValue, writeOff, tile);
    EditReport16 report = writePlan(plan, prog14::ProvenanceSource::Effect,
                                    trim(name));
    auto [covered, uncovered] = bitmaps.coverage(name, selection, tile);
    (void)covered;
    report.skippedOther += uncovered;
    journal("bitmap",
            "apply " + trim(name) + " " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

ValueMap Prog16Desk::previewSized() const {
    return sizes.applyTo(desk().activeProgrammer().activeValues());
}
EditReport16 Prog16Desk::bakeSizes() {
    ValueMap plan =
        sizes.applyTo(desk().activeProgrammer().activeValues(), true);
    EditReport16 report = writePlan(plan, prog14::ProvenanceSource::Manual,
                                    "size bake");
    journal("sizes", "bake", report.applied, report.skipped(),
            report.applied > 0);
    return report;
}
bool Prog16Desk::setSizeLevel(int id, double size, bool force) {
    bool ok = sizes.setSize(id, size, force);
    journal("sizes", "set level " + std::to_string(id), ok ? 1 : 0,
            ok ? 0 : 1, ok);
    return ok;
}

bool Prog16Desk::captureLook(const std::string& name, double fadeBeats,
                             bool replace) {
    bool ok = looks.addStep(name, desk().activeProgrammer().activeValues(),
                            fadeBeats, replace);
    journal("looks", "capture " + trim(name), ok ? 1 : 0, ok ? 0 : 1, ok);
    return ok;
}
EditReport16 Prog16Desk::goLook(std::size_t index) {
    if (!looks.goTo(index)) {
        EditReport16 report;
        report.blind = desk().blind();
        report.skippedOther = 1;
        journal("looks", "go " + std::to_string(index), 0, 1, false);
        return report;
    }
    EditReport16 report = writePlan(looks.planCurrent(),
                                    prog14::ProvenanceSource::Preset,
                                    looks.steps()[index].name);
    journal("looks", "go " + looks.steps()[index].name, report.applied,
            report.skipped(), report.applied > 0);
    return report;
}
EditReport16 Prog16Desk::goLook(const std::string& name) {
    auto index = looks.indexOf(name);
    if (!index) {
        EditReport16 report;
        report.blind = desk().blind();
        report.skippedOther = 1;
        journal("looks", "go " + trim(name), 0, 1, false);
        return report;
    }
    return goLook(*index);
}
EditReport16 Prog16Desk::nextLook() {
    auto landed = looks.next();
    if (!landed) {
        EditReport16 report;
        report.blind = desk().blind();
        report.skippedOther = 1;
        journal("looks", "next", 0, 1, false);
        return report;
    }
    EditReport16 report = writePlan(looks.planCurrent(),
                                    prog14::ProvenanceSource::Preset,
                                    looks.steps()[*landed].name);
    journal("looks", "next " + looks.steps()[*landed].name, report.applied,
            report.skipped(), report.applied > 0);
    return report;
}
EditReport16 Prog16Desk::previousLook() {
    auto landed = looks.previous();
    if (!landed) {
        EditReport16 report;
        report.blind = desk().blind();
        report.skippedOther = 1;
        journal("looks", "previous", 0, 1, false);
        return report;
    }
    EditReport16 report = writePlan(looks.planCurrent(),
                                    prog14::ProvenanceSource::Preset,
                                    looks.steps()[*landed].name);
    journal("looks", "previous " + looks.steps()[*landed].name,
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
EditReport16 Prog16Desk::applyLookBlend(double t) {
    EditReport16 report = writePlan(looks.blendToNext(t),
                                    prog14::ProvenanceSource::Preset,
                                    "look blend");
    journal("looks", "blend", report.applied, report.skipped(),
            report.applied > 0);
    return report;
}

std::vector<GuardViolation> Prog16Desk::watchdogViolations() const {
    return watchdog.check(desk().activeProgrammer().activeValues());
}
EditReport16 Prog16Desk::fixWatchdog() {
    ValueMap plan =
        watchdog.planFix(desk().activeProgrammer().activeValues());
    EditReport16 report = writePlan(plan, prog14::ProvenanceSource::Manual,
                                    "watchdog fix");
    journal("watchdog", "fix", report.applied, report.skipped(),
            report.applied > 0);
    return report;
}

ValueMap Prog16Desk::previewGangs() const {
    return gangs.planFrom(desk().activeProgrammer().activeValues());
}
EditReport16 Prog16Desk::applyGangs() {
    EditReport16 report = writePlan(previewGangs(),
                                    prog14::ProvenanceSource::Relative,
                                    "gangs");
    journal("gangs", "apply", report.applied, report.skipped(),
            report.applied > 0);
    return report;
}

std::vector<std::string> Prog16Desk::validateAll(
    double loopDuration) const {
    std::vector<std::string> problems = prog15.validateAll(loopDuration);
    for (const std::string& p : bitmaps.validate())
        problems.push_back("bitmaps: " + p);
    for (const std::string& p : sizes.validate())
        problems.push_back("sizes: " + p);
    for (const std::string& p : looks.validate())
        problems.push_back("looks: " + p);
    for (const std::string& p : watchdog.validate())
        problems.push_back("watchdog: " + p);
    for (const std::string& p : gangs.validate())
        problems.push_back("gangs: " + p);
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
} // namespace

std::string Prog16Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(16);
    root.object["prog15"] = Json::makeString(prog15.toJson());

    Json bitmapsJson = Json::makeArray();
    for (const BitmapPattern& pattern : bitmaps.list()) {
        Json j = Json::makeObject();
        j.object["name"] = Json::makeString(pattern.name);
        Json rows = Json::makeArray();
        for (const std::string& row : pattern.rows)
            rows.array.push_back(Json::makeString(row));
        j.object["rows"] = std::move(rows);
        j.object["notes"] = Json::makeString(pattern.notes);
        bitmapsJson.array.push_back(std::move(j));
    }
    root.object["bitmaps"] = std::move(bitmapsJson);

    Json sizesJson = Json::makeArray();
    for (const SizeMaster& master : sizes.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(master.id);
        j.object["name"] = Json::makeString(master.name);
        j.object["fixtures"] = idArrayJson(master.fixtures);
        j.object["attribute"] = Json::makeString(master.attribute);
        j.object["center"] = Json::makeNumber(master.center);
        j.object["size"] = Json::makeNumber(master.size);
        j.object["enabled"] = Json::makeBool(master.enabled);
        j.object["locked"] = Json::makeBool(master.locked);
        j.object["notes"] = Json::makeString(master.notes);
        sizesJson.array.push_back(std::move(j));
    }
    root.object["sizes"] = std::move(sizesJson);

    Json looksJson = Json::makeObject();
    looksJson.object["mode"] =
        Json::makeString(sequenceModeName(looks.mode));
    looksJson.object["current"] = Json::makeNumber(looks.current());
    looksJson.object["direction"] = Json::makeNumber(looks.direction());
    Json stepsJson = Json::makeArray();
    for (const LookStep& step : looks.steps()) {
        Json j = Json::makeObject();
        j.object["name"] = Json::makeString(step.name);
        j.object["values"] = valuesJson(step.values);
        j.object["fadeBeats"] = Json::makeNumber(step.fadeBeats);
        j.object["notes"] = Json::makeString(step.notes);
        stepsJson.array.push_back(std::move(j));
    }
    looksJson.object["steps"] = std::move(stepsJson);
    root.object["looks"] = std::move(looksJson);

    Json watchdogJson = Json::makeArray();
    for (const RangeGuard& guard : watchdog.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(guard.id);
        j.object["name"] = Json::makeString(guard.name);
        j.object["attribute"] = Json::makeString(guard.attribute);
        j.object["min"] = Json::makeNumber(guard.minValue);
        j.object["max"] = Json::makeNumber(guard.maxValue);
        j.object["forbiddenLow"] = Json::makeNumber(guard.forbiddenLow);
        j.object["forbiddenHigh"] = Json::makeNumber(guard.forbiddenHigh);
        j.object["fixtures"] = idArrayJson(guard.fixtures);
        j.object["enabled"] = Json::makeBool(guard.enabled);
        j.object["locked"] = Json::makeBool(guard.locked);
        j.object["notes"] = Json::makeString(guard.notes);
        watchdogJson.array.push_back(std::move(j));
    }
    root.object["watchdog"] = std::move(watchdogJson);

    Json gangsJson = Json::makeArray();
    for (const AttrGang& gang : gangs.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(gang.id);
        j.object["name"] = Json::makeString(gang.name);
        j.object["master"] = Json::makeString(gang.master);
        j.object["slave"] = Json::makeString(gang.slave);
        j.object["ratio"] = Json::makeNumber(gang.ratio);
        j.object["offset"] = Json::makeNumber(gang.offset);
        j.object["fixtures"] = idArrayJson(gang.fixtures);
        j.object["enabled"] = Json::makeBool(gang.enabled);
        j.object["locked"] = Json::makeBool(gang.locked);
        j.object["notes"] = Json::makeString(gang.notes);
        gangsJson.array.push_back(std::move(j));
    }
    root.object["gangs"] = std::move(gangsJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog16Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog16: malformed JSON");
    const Json* prog15Json = root->find("prog15");
    if (prog15Json == nullptr || prog15Json->type != Json::Type::String)
        return fail("prog16: missing prog15 document");

    // Build into a scratch desk first: malformed input (including
    // a malformed nested prog15 document) mutates nothing.
    Prog16Desk scratch;
    std::string nestedError;
    if (!scratch.prog15.fromJson(prog15Json->str, &nestedError))
        return fail("prog16: nested prog15 invalid: " + nestedError);

    if (const Json* list = root->find("bitmaps");
        list && list->type == Json::Type::Array) {
        std::map<std::string, BitmapPattern> all;
        for (const Json& item : list->array) {
            BitmapPattern pattern;
            if (const Json* v = item.find("name")) pattern.name = v->text();
            if (const Json* rows = item.find("rows");
                rows && rows->type == Json::Type::Array)
                for (const Json& row : rows->array)
                    pattern.rows.push_back(row.text());
            if (const Json* v = item.find("notes")) pattern.notes = v->text();
            all[lower(pattern.name)] = std::move(pattern);
        }
        scratch.bitmaps.setAll(std::move(all));
    }
    if (const Json* list = root->find("sizes");
        list && list->type == Json::Type::Array) {
        std::map<int, SizeMaster> all;
        for (const Json& item : list->array) {
            SizeMaster master;
            if (const Json* v = item.find("id"))
                master.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) master.name = v->text();
            master.fixtures = idSetFromJson(item.find("fixtures"));
            if (const Json* v = item.find("attribute"))
                master.attribute = v->text();
            if (const Json* v = item.find("center"))
                master.center = v->num(0.5);
            if (const Json* v = item.find("size")) master.size = v->num(1.0);
            if (const Json* v = item.find("enabled"))
                master.enabled = v->flag(true);
            if (const Json* v = item.find("locked"))
                master.locked = v->flag();
            if (const Json* v = item.find("notes")) master.notes = v->text();
            all[master.id] = std::move(master);
        }
        scratch.sizes.setAll(std::move(all));
    }
    if (const Json* looksJson = root->find("looks");
        looksJson && looksJson->type == Json::Type::Object) {
        SequenceMode mode = SequenceMode::Loop;
        if (const Json* v = looksJson->find("mode"))
            if (auto parsed = sequenceModeFromName(v->text())) mode = *parsed;
        int current = -1, direction = 1;
        if (const Json* v = looksJson->find("current"))
            current = static_cast<int>(v->num(-1));
        if (const Json* v = looksJson->find("direction"))
            direction = static_cast<int>(v->num(1));
        std::vector<LookStep> steps;
        if (const Json* list = looksJson->find("steps");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                LookStep step;
                if (const Json* v = item.find("name")) step.name = v->text();
                step.values = valuesFromJson(item.find("values"));
                if (const Json* v = item.find("fadeBeats"))
                    step.fadeBeats = v->num();
                if (const Json* v = item.find("notes"))
                    step.notes = v->text();
                steps.push_back(std::move(step));
            }
        scratch.looks.setAll(std::move(steps), mode, current, direction);
    }
    if (const Json* list = root->find("watchdog");
        list && list->type == Json::Type::Array) {
        std::map<int, RangeGuard> all;
        for (const Json& item : list->array) {
            RangeGuard guard;
            if (const Json* v = item.find("id"))
                guard.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) guard.name = v->text();
            if (const Json* v = item.find("attribute"))
                guard.attribute = v->text();
            if (const Json* v = item.find("min")) guard.minValue = v->num();
            if (const Json* v = item.find("max"))
                guard.maxValue = v->num(1.0);
            if (const Json* v = item.find("forbiddenLow"))
                guard.forbiddenLow = v->num(-1.0);
            if (const Json* v = item.find("forbiddenHigh"))
                guard.forbiddenHigh = v->num(-1.0);
            guard.fixtures = idSetFromJson(item.find("fixtures"));
            if (const Json* v = item.find("enabled"))
                guard.enabled = v->flag(true);
            if (const Json* v = item.find("locked"))
                guard.locked = v->flag();
            if (const Json* v = item.find("notes")) guard.notes = v->text();
            all[guard.id] = std::move(guard);
        }
        scratch.watchdog.setAll(std::move(all));
    }
    if (const Json* list = root->find("gangs");
        list && list->type == Json::Type::Array) {
        std::map<int, AttrGang> all;
        for (const Json& item : list->array) {
            AttrGang gang;
            if (const Json* v = item.find("id"))
                gang.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) gang.name = v->text();
            if (const Json* v = item.find("master")) gang.master = v->text();
            if (const Json* v = item.find("slave")) gang.slave = v->text();
            if (const Json* v = item.find("ratio")) gang.ratio = v->num(1.0);
            if (const Json* v = item.find("offset")) gang.offset = v->num();
            gang.fixtures = idSetFromJson(item.find("fixtures"));
            if (const Json* v = item.find("enabled"))
                gang.enabled = v->flag(true);
            if (const Json* v = item.find("locked"))
                gang.locked = v->flag();
            if (const Json* v = item.find("notes")) gang.notes = v->text();
            all[gang.id] = std::move(gang);
        }
        scratch.gangs.setAll(std::move(all));
    }

    *this = std::move(scratch);
    if (error) error->clear();
    return true;
}

} // namespace lumen::prog16
