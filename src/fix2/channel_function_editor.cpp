#include "lumen/fix2/channel_function_editor.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lumen::fix2 {
namespace {

bool rangeOk(const ChannelFunction& fn) {
    return fn.dmxRange[0] >= 0 && fn.dmxRange[1] <= 255 && fn.dmxRange[0] <= fn.dmxRange[1];
}
bool checkFn(const ChannelFunction& fn, std::string* error) {
    if (trim(fn.type).empty()) {
        if (error) *error = "function type must not be empty";
        return false;
    }
    if (!rangeOk(fn)) {
        if (error) *error = "DMX range must satisfy 0 <= start <= end <= 255";
        return false;
    }
    return true;
}
std::optional<double> lerpOpt(const std::optional<double>& a, const std::optional<double>& b,
                              double t) {
    if (!a || !b) return std::nullopt;
    return *a + (*b - *a) * t;
}
ChannelFunction base(const char* type, int lo, int hi) {
    ChannelFunction fn;
    fn.type = type;
    fn.dmxRange = {lo, hi};
    return fn;
}

} // namespace

Coverage coverageOf(const std::vector<ChannelFunction>& fns) {
    std::array<int, 256> hits{};
    hits.fill(0);
    for (const auto& fn : fns) {
        const int lo = std::max(0, fn.dmxRange[0]), hi = std::min(255, fn.dmxRange[1]);
        for (int v = lo; v <= hi; ++v) ++hits[static_cast<std::size_t>(v)];
    }
    Coverage cov;
    for (int v = 0; v < 256; ++v)
        if (hits[static_cast<std::size_t>(v)] > 0) ++cov.coveredValues;
    cov.percent = cov.coveredValues * 100.0 / 256.0;
    const auto runs = [&hits](int kind) { // kind 0 = gap, 1 = overlap
        std::vector<std::pair<int, int>> out;
        int start = -1;
        for (int v = 0; v <= 256; ++v) {
            const bool in = v < 256 && (kind == 0 ? hits[static_cast<std::size_t>(v)] == 0
                                                  : hits[static_cast<std::size_t>(v)] > 1);
            if (in && start < 0) start = v;
            if (!in && start >= 0) {
                out.emplace_back(start, v - 1);
                start = -1;
            }
        }
        return out;
    };
    cov.gaps = runs(0);
    cov.overlaps = runs(1);
    return cov;
}

Issues validateFunctions(const std::vector<ChannelFunction>& fns, const std::string& path) {
    Issues out;
    const auto add = [&out](Severity sev, std::string code, std::string p, std::string msg) {
        out.push_back({sev, std::move(code), std::move(p), std::move(msg)});
    };
    if (fns.empty()) {
        add(Severity::Warning, "function.none", path, "channel has no channel functions");
        return out;
    }
    for (std::size_t i = 0; i < fns.size(); ++i) {
        const auto& fn = fns[i];
        const std::string p = path + "[" + std::to_string(i) + "]";
        if (trim(fn.type).empty())
            add(Severity::Error, "function.type.empty", p, "function type is empty");
        if (!rangeOk(fn))
            add(Severity::Error, "function.range.invalid", p,
                "DMX range " + std::to_string(fn.dmxRange[0]) + "-" +
                    std::to_string(fn.dmxRange[1]) + " is outside 0-255 or inverted");
        if (fn.type == "ColorIntensity" && trim(fn.color).empty())
            add(Severity::Warning, "function.color.missing", p,
                "ColorIntensity function has no colour");
        if ((fn.type == "WheelSlot" || fn.type == "WheelShake") && trim(fn.wheel).empty())
            add(Severity::Warning, "function.wheel.missing", p, "wheel function has no wheel name");
        if (fn.type == "WheelSlot" && !fn.slotNumber)
            add(Severity::Warning, "function.slot.missing", p, "WheelSlot has no slot number");
        if ((fn.type == "Pan" || fn.type == "Tilt") && (!fn.angleStartDeg || !fn.angleEndDeg))
            add(Severity::Warning, "function.angle.missing", p,
                fn.type + " function has no angle range");
        if (fn.shutterOpen && fn.shutterClosed)
            add(Severity::Error, "function.shutter.contradiction", p,
                "function is both shutter-open and shutter-closed");
        const auto pairCheck = [&](const std::optional<double>& a, const std::optional<double>& b,
                                   const char* what) {
            if (a.has_value() != b.has_value())
                add(Severity::Warning, "function.endpoint.missing", p,
                    std::string(what) + " has only one endpoint");
        };
        pairCheck(fn.angleStartDeg, fn.angleEndDeg, "angle");
        pairCheck(fn.speedStartHz, fn.speedEndHz, "speed");
        pairCheck(fn.brightnessStartPct, fn.brightnessEndPct, "brightness");
        pairCheck(fn.colorTemperatureStartK, fn.colorTemperatureEndK, "colour temperature");
        pairCheck(fn.distanceStartM, fn.distanceEndM, "distance");
        if (fn.speedStartHz && *fn.speedStartHz < 0)
            add(Severity::Warning, "function.speed.negative", p, "negative speed endpoint");
    }
    const Coverage cov = coverageOf(fns);
    for (const auto& [lo, hi] : cov.overlaps)
        add(Severity::Error, "function.overlap", path,
            "DMX values " + std::to_string(lo) + "-" + std::to_string(hi) +
                " are covered by more than one function");
    for (const auto& [lo, hi] : cov.gaps)
        add(Severity::Warning, "function.gap", path,
            "DMX values " + std::to_string(lo) + "-" + std::to_string(hi) +
                " have no function");
    return out;
}

std::string describeFunction(const ChannelFunction& fn) {
    std::string s = fn.type.empty() ? "(no type)" : fn.type;
    if (!fn.color.empty()) s += " " + fn.color;
    if (!fn.wheel.empty()) s += " " + fn.wheel;
    if (fn.slotNumber) s += " #" + std::to_string(*fn.slotNumber);
    if (fn.shutterOpen) s += " Open";
    if (fn.shutterClosed) s += " Closed";
    if (!fn.comment.empty()) s += " (" + fn.comment + ")";
    s += " " + std::to_string(fn.dmxRange[0]) + "-" + std::to_string(fn.dmxRange[1]);
    return s;
}

PhysicalValue physicalAt(const ChannelFunction& fn, int dmx) {
    const int lo = fn.dmxRange[0], hi = fn.dmxRange[1];
    const double t = hi > lo ? std::clamp((dmx - lo) / double(hi - lo), 0.0, 1.0) : 0.0;
    PhysicalValue v;
    v.angleDeg = lerpOpt(fn.angleStartDeg, fn.angleEndDeg, t);
    v.speedHz = lerpOpt(fn.speedStartHz, fn.speedEndHz, t);
    v.brightnessPct = lerpOpt(fn.brightnessStartPct, fn.brightnessEndPct, t);
    v.colorTemperatureK = lerpOpt(fn.colorTemperatureStartK, fn.colorTemperatureEndK, t);
    v.distanceM = lerpOpt(fn.distanceStartM, fn.distanceEndM, t);
    return v;
}

// ------------------------------------------------------------------- editor
ChannelFunctionEditor::ChannelFunctionEditor(Channel channel) : channel_(std::move(channel)) {}

void ChannelFunctionEditor::checkpoint(const std::string& label) {
    undo_.push_back(channel_);
    if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
    redo_.clear();
    lastLabel_ = label;
    dirty_ = true;
}
bool ChannelFunctionEditor::apply(const std::string& label,
                                  const std::function<void(Channel&)>& fn) {
    if (!fn) return false;
    checkpoint(label);
    fn(channel_);
    return true;
}
bool ChannelFunctionEditor::addFunction(ChannelFunction fn, std::size_t index,
                                        std::string* error) {
    if (index > size() || !checkFn(fn, error)) {
        if (index > size() && error) *error = "insert index out of range";
        return false;
    }
    checkpoint("Add function " + fn.type);
    channel_.functions.insert(channel_.functions.begin() + static_cast<std::ptrdiff_t>(index),
                              std::move(fn));
    return true;
}
bool ChannelFunctionEditor::updateFunction(std::size_t index, ChannelFunction fn,
                                           std::string* error) {
    if (index >= size() || !checkFn(fn, error)) {
        if (index >= size() && error) *error = "function index out of range";
        return false;
    }
    checkpoint("Edit function " + fn.type);
    channel_.functions[index] = std::move(fn);
    return true;
}
bool ChannelFunctionEditor::removeFunction(std::size_t index) {
    if (index >= size()) return false;
    checkpoint("Remove function " + channel_.functions[index].type);
    channel_.functions.erase(channel_.functions.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}
bool ChannelFunctionEditor::duplicateFunction(std::size_t index) {
    if (index >= size()) return false;
    checkpoint("Duplicate function " + channel_.functions[index].type);
    channel_.functions.insert(channel_.functions.begin() + static_cast<std::ptrdiff_t>(index + 1),
                              channel_.functions[index]);
    return true;
}
bool ChannelFunctionEditor::moveFunction(std::size_t from, std::size_t to) {
    if (from >= size() || to >= size() || from == to) return from == to && from < size();
    checkpoint("Move function");
    auto fn = channel_.functions[from];
    channel_.functions.erase(channel_.functions.begin() + static_cast<std::ptrdiff_t>(from));
    channel_.functions.insert(channel_.functions.begin() + static_cast<std::ptrdiff_t>(to),
                              std::move(fn));
    return true;
}
bool ChannelFunctionEditor::replaceAll(std::vector<ChannelFunction> fns, const std::string& label,
                                       std::string* error) {
    for (const auto& fn : fns)
        if (!checkFn(fn, error)) return false;
    checkpoint(label);
    channel_.functions = std::move(fns);
    return true;
}
void ChannelFunctionEditor::clearFunctions() {
    if (channel_.functions.empty()) return;
    checkpoint("Clear functions");
    channel_.functions.clear();
}
bool ChannelFunctionEditor::splitFunction(std::size_t index, int at, std::string* error) {
    if (index >= size()) {
        if (error) *error = "function index out of range";
        return false;
    }
    const auto orig = channel_.functions[index];
    if (at <= orig.dmxRange[0] || at > orig.dmxRange[1]) {
        if (error) *error = "split point must be inside the range, after its start";
        return false;
    }
    checkpoint("Split function " + orig.type);
    ChannelFunction right = orig;
    right.dmxRange = {at, orig.dmxRange[1]};
    // Physical endpoints: right half starts where the left half now ends.
    const PhysicalValue mid = fix2::physicalAt(orig, at);
    const auto splitPair = [&mid](std::optional<double>& s, std::optional<double>& e,
                                  const std::optional<double>& m) {
        if (s && e && m) e = m;
        (void)s;
    };
    auto& left = channel_.functions[index];
    left.dmxRange = {orig.dmxRange[0], at - 1};
    splitPair(left.angleStartDeg, left.angleEndDeg, mid.angleDeg);
    splitPair(left.speedStartHz, left.speedEndHz, mid.speedHz);
    splitPair(left.brightnessStartPct, left.brightnessEndPct, mid.brightnessPct);
    splitPair(left.colorTemperatureStartK, left.colorTemperatureEndK, mid.colorTemperatureK);
    splitPair(left.distanceStartM, left.distanceEndM, mid.distanceM);
    if (right.angleStartDeg && mid.angleDeg) right.angleStartDeg = mid.angleDeg;
    if (right.speedStartHz && mid.speedHz) right.speedStartHz = mid.speedHz;
    if (right.brightnessStartPct && mid.brightnessPct) right.brightnessStartPct = mid.brightnessPct;
    if (right.colorTemperatureStartK && mid.colorTemperatureK)
        right.colorTemperatureStartK = mid.colorTemperatureK;
    if (right.distanceStartM && mid.distanceM) right.distanceStartM = mid.distanceM;
    channel_.functions.insert(channel_.functions.begin() + static_cast<std::ptrdiff_t>(index + 1),
                              std::move(right));
    return true;
}
bool ChannelFunctionEditor::mergeAdjacent(std::size_t index, std::string* error) {
    if (index + 1 >= size()) {
        if (error) *error = "no adjacent function to merge with";
        return false;
    }
    const auto a = channel_.functions[index], b = channel_.functions[index + 1];
    if (a.type != b.type || a.color != b.color || a.wheel != b.wheel) {
        if (error) *error = "only same type/colour/wheel functions can merge";
        return false;
    }
    const bool aFirst = a.dmxRange[1] + 1 == b.dmxRange[0];
    const bool bFirst = b.dmxRange[1] + 1 == a.dmxRange[0];
    if (!aFirst && !bFirst) {
        if (error) *error = "functions are not contiguous";
        return false;
    }
    checkpoint("Merge functions " + a.type);
    ChannelFunction merged = aFirst ? a : b;
    const ChannelFunction& tail = aFirst ? b : a;
    merged.dmxRange = {merged.dmxRange[0], tail.dmxRange[1]};
    merged.angleEndDeg = tail.angleEndDeg;
    merged.speedEndHz = tail.speedEndHz;
    merged.brightnessEndPct = tail.brightnessEndPct;
    merged.colorTemperatureEndK = tail.colorTemperatureEndK;
    merged.distanceEndM = tail.distanceEndM;
    channel_.functions[index] = merged;
    channel_.functions.erase(channel_.functions.begin() + static_cast<std::ptrdiff_t>(index + 1));
    return true;
}
bool ChannelFunctionEditor::resizeFunction(std::size_t index, int lo, int hi,
                                           ResizePolicy policy, std::string* error) {
    if (index >= size()) {
        if (error) *error = "function index out of range";
        return false;
    }
    if (lo < 0 || hi > 255 || lo > hi) {
        if (error) *error = "DMX range must satisfy 0 <= start <= end <= 255";
        return false;
    }
    auto& fns = channel_.functions;
    if (policy == ResizePolicy::RejectOverlap) {
        for (std::size_t i = 0; i < fns.size(); ++i) {
            if (i == index) continue;
            if (lo <= fns[i].dmxRange[1] && fns[i].dmxRange[0] <= hi) {
                if (error) *error = "new range overlaps function " + std::to_string(i);
                return false;
            }
        }
        checkpoint("Resize function");
        fns[index].dmxRange = {lo, hi};
        return true;
    }
    if (policy == ResizePolicy::ClampToNeighbours) {
        int nlo = lo, nhi = hi;
        for (std::size_t i = 0; i < fns.size(); ++i) {
            if (i == index) continue;
            const auto r = fns[i].dmxRange;
            if (r[1] < lo || r[0] > hi) continue; // no overlap
            if (r[0] <= lo && hi <= r[1]) {
                if (error) *error = "new range is inside another function";
                return false;
            }
            if (r[0] >= lo && r[1] <= hi) {
                if (error) *error = "new range would swallow another function";
                return false;
            }
            if (r[0] < lo) nlo = std::max(nlo, r[1] + 1); // overlaps left edge
            if (r[1] > hi) nhi = std::min(nhi, r[0] - 1); // overlaps right edge
        }
        if (nlo > nhi) {
            if (error) *error = "no room between neighbours";
            return false;
        }
        checkpoint("Resize function (clamped)");
        fns[index].dmxRange = {nlo, nhi};
        return true;
    }
    // PushNeighbours: trim overlapping neighbours; fail if one would invert
    // or be swallowed whole.
    for (std::size_t i = 0; i < fns.size(); ++i) {
        if (i == index) continue;
        const auto r = fns[i].dmxRange;
        if (r[0] >= lo && r[1] <= hi) {
            if (error) *error = "new range would swallow another function";
            return false;
        }
    }
    checkpoint("Resize function (push neighbours)");
    for (std::size_t i = 0; i < fns.size(); ++i) {
        if (i == index) continue;
        auto& r = fns[i].dmxRange;
        if (r[0] < lo && r[1] >= lo) r[1] = lo - 1;
        if (r[1] > hi && r[0] <= hi) r[0] = hi + 1;
    }
    fns[index].dmxRange = {lo, hi};
    return true;
}
void ChannelFunctionEditor::sortByRange() {
    auto sorted = channel_.functions;
    std::stable_sort(sorted.begin(), sorted.end(), [](const ChannelFunction& a,
                                                      const ChannelFunction& b) {
        return a.dmxRange < b.dmxRange;
    });
    if (sorted.size() == channel_.functions.size() &&
        std::equal(sorted.begin(), sorted.end(), channel_.functions.begin(),
                   [](const ChannelFunction& a, const ChannelFunction& b) {
                       return a.dmxRange == b.dmxRange && a.type == b.type;
                   }))
        return;
    checkpoint("Sort functions by range");
    channel_.functions = std::move(sorted);
}
std::vector<std::string> ChannelFunctionEditor::normalize(bool fillGapsWithNoFunction) {
    std::vector<ChannelFunction> out;
    std::vector<std::string> fixes;
    for (auto fn : channel_.functions) {
        const int lo = std::clamp(fn.dmxRange[0], 0, 255);
        const int hi = std::clamp(fn.dmxRange[1], 0, 255);
        if (lo != fn.dmxRange[0] || hi != fn.dmxRange[1])
            fixes.push_back("clamped " + fn.type + " range to 0-255");
        fn.dmxRange = {lo, hi};
        if (lo > hi) {
            fixes.push_back("dropped inverted " + fn.type + " range");
            continue;
        }
        out.push_back(std::move(fn));
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const ChannelFunction& a, const ChannelFunction& b) {
                         return a.dmxRange < b.dmxRange;
                     });
    std::vector<ChannelFunction> trimmed;
    int coveredTo = -1;
    for (auto fn : out) {
        if (fn.dmxRange[1] <= coveredTo) {
            fixes.push_back("dropped fully-overlapped " + fn.type);
            continue;
        }
        if (fn.dmxRange[0] <= coveredTo) {
            fn.dmxRange[0] = coveredTo + 1;
            fixes.push_back("trimmed overlap on " + fn.type);
        }
        coveredTo = fn.dmxRange[1];
        trimmed.push_back(std::move(fn));
    }
    if (fillGapsWithNoFunction) {
        const Coverage cov = coverageOf(trimmed);
        for (const auto& [lo, hi] : cov.gaps) {
            trimmed.push_back(makeNoFunction(lo, hi));
            fixes.push_back("filled gap " + std::to_string(lo) + "-" + std::to_string(hi) +
                            " with NoFunction");
        }
        std::stable_sort(trimmed.begin(), trimmed.end(),
                         [](const ChannelFunction& a, const ChannelFunction& b) {
                             return a.dmxRange < b.dmxRange;
                         });
    }
    if (fixes.empty()) return fixes;
    checkpoint("Normalize functions");
    channel_.functions = std::move(trimmed);
    return fixes;
}
std::optional<std::size_t> ChannelFunctionEditor::functionAt(int dmx) const {
    if (dmx < 0 || dmx > 255) return std::nullopt;
    for (std::size_t i = 0; i < channel_.functions.size(); ++i) {
        const auto r = channel_.functions[i].dmxRange;
        if (dmx >= r[0] && dmx <= r[1]) return i;
    }
    return std::nullopt;
}
std::optional<PhysicalValue> ChannelFunctionEditor::physicalAt(int dmx) const {
    const auto i = functionAt(dmx);
    if (!i) return std::nullopt;
    return fix2::physicalAt(channel_.functions[*i], dmx);
}
std::string ChannelFunctionEditor::labelAt(int dmx) const {
    const auto i = functionAt(dmx);
    return i ? describeFunction(channel_.functions[*i]) : std::string{};
}
Issues ChannelFunctionEditor::validate() const {
    return validateFunctions(channel_.functions, "channels[" + channel_.key + "].functions");
}
std::vector<std::size_t> ChannelFunctionEditor::search(const std::string& query) const {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < channel_.functions.size(); ++i)
        if (containsCi(describeFunction(channel_.functions[i]), query)) out.push_back(i);
    return out;
}
bool ChannelFunctionEditor::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(channel_);
    channel_ = undo_.back();
    undo_.pop_back();
    dirty_ = true;
    return true;
}
bool ChannelFunctionEditor::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(channel_);
    channel_ = redo_.back();
    redo_.pop_back();
    dirty_ = true;
    return true;
}

// ------------------------------------------------------------------ presets
ChannelFunction ChannelFunctionEditor::makeIntensity(int lo, int hi) {
    auto fn = base("Intensity", lo, hi);
    fn.brightnessStartPct = 0.0;
    fn.brightnessEndPct = 100.0;
    return fn;
}
ChannelFunction ChannelFunctionEditor::makeColor(const std::string& color, int lo, int hi) {
    auto fn = base("ColorIntensity", lo, hi);
    fn.color = color;
    fn.brightnessStartPct = 0.0;
    fn.brightnessEndPct = 100.0;
    return fn;
}
ChannelFunction ChannelFunctionEditor::makePan(double rangeDeg, int lo, int hi) {
    auto fn = base("Pan", lo, hi);
    fn.angleStartDeg = -rangeDeg / 2.0;
    fn.angleEndDeg = rangeDeg / 2.0;
    return fn;
}
ChannelFunction ChannelFunctionEditor::makeTilt(double rangeDeg, int lo, int hi) {
    auto fn = base("Tilt", lo, hi);
    fn.angleStartDeg = -rangeDeg / 2.0;
    fn.angleEndDeg = rangeDeg / 2.0;
    return fn;
}
ChannelFunction ChannelFunctionEditor::makeZoom(double minDeg, double maxDeg) {
    auto fn = base("Zoom", 0, 255);
    fn.angleStartDeg = minDeg;
    fn.angleEndDeg = maxDeg;
    return fn;
}
ChannelFunction ChannelFunctionEditor::makeFocus() { return base("Focus", 0, 255); }
ChannelFunction ChannelFunctionEditor::makeStrobeSpeed(double maxHz, int lo, int hi) {
    auto fn = base("StrobeSpeed", lo, hi);
    fn.speedStartHz = 0.0;
    fn.speedEndHz = maxHz;
    return fn;
}
ChannelFunction ChannelFunctionEditor::makeNoFunction(int lo, int hi) {
    return base("NoFunction", lo, hi);
}
std::vector<ChannelFunction> ChannelFunctionEditor::makeShutterSet() {
    auto closed = base("ShutterStrobe", 0, 15);
    closed.shutterClosed = true;
    auto open = base("ShutterStrobe", 16, 239);
    open.shutterOpen = true;
    auto strobe = base("ShutterStrobe", 240, 255);
    strobe.speedStartHz = 1.0;
    strobe.speedEndHz = 20.0;
    return {closed, open, strobe};
}
std::vector<ChannelFunction> ChannelFunctionEditor::makeWheelSlots(
    const std::string& wheel, const std::vector<std::string>& slotNames, int lo, int hi) {
    std::vector<ChannelFunction> out;
    const auto parts = partitionRange(lo, hi, static_cast<int>(slotNames.size()));
    for (std::size_t i = 0; i < parts.size() && i < slotNames.size(); ++i) {
        auto fn = base("WheelSlot", parts[i].first, parts[i].second);
        fn.wheel = wheel;
        fn.slotNumber = static_cast<int>(i + 1);
        fn.comment = slotNames[i];
        out.push_back(std::move(fn));
    }
    return out;
}

} // namespace lumen::fix2
