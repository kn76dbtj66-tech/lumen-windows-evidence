#pragma once
// LUMEN curves: fade-curve library (cue timing / curves depth slice).
//
// A Curve maps normalized fade progress t in [0,1] to normalized value
// progress. Endpoint invariant: f(0)=0 and f(1)=1 for every kind except
// Invert (deliberately flipped, for down-fades) and Lut (whatever the
// table says, validated finite). Bezier y control points may leave [0,1]
// (anticipation / overshoot); sample() returns the raw value,
// sampleClamped() clamps to [0,1] for parameters that must not overshoot.
//
// Curves are plain copyable values (composition holds shared sub-curves),
// deterministic, allocation-light, no clock, no DMX / physical output.
// This is the deep library the playback slice's minimal Curve should
// eventually delegate to; it does not depend on any other slice.
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::curves {

struct Status {
    bool ok = false;
    std::string error;
    explicit operator bool() const { return ok; }
    static Status success() { return {true, {}}; }
    static Status fail(std::string e) { return {false, std::move(e)}; }
};

enum class CurveKind {
    Linear,
    Power,        // t^p, p = param (>0; p>1 ease-in, p<1 ease-out)
    EaseInQuad, EaseInCubic, EaseInQuart,
    EaseOutQuad, EaseOutCubic, EaseOutQuart,
    EaseInOutQuad, EaseInOutCubic, EaseInOutQuart,
    SineIn,       // 1-cos(t*pi/2)
    SineOut,      // sin(t*pi/2)
    SineInOut,    // (1-cos(pi*t))/2
    Exponential,  // (e^(k t)-1)/(e^k-1), k = param (!=0; k>0 slow start)
    Logarithmic,  // ln(1+k t)/ln(1+k), k = param (>0; fast start)
    SquareRoot,   // sqrt(t)
    SnapStart,    // 0 at t=0, 1 for any t>0
    SnapEnd,      // 0 for t<1, 1 at t=1
    Step,         // param = step count n>=1; jumps at end of each step
    Bezier,       // cubic-bezier(x1,y1,x2,y2), x in [0,1], y unrestricted
    PointsLinear, // piecewise-linear through points (x strictly increasing)
    PointsSmooth, // monotone cubic (Fritsch-Carlson) through points
    Lut,          // lookup table, linear interpolation between entries
    Reverse,      // 1 - a(1-t)      (ease-in <-> ease-out)
    Mirror,       // in-out built from an ease-in a
    Chain,        // a on [0,split), b on [split,1]; value at split = splitValue
    Blend,        // (1-w)*a + w*b,  w = param in [0,1]
    Invert,       // 1 - a(t)        (down-fade shape)
    Remap,        // a(clamp((t-lo)/(hi-lo))) — hold, fade, hold
};

struct CurvePoint { double x = 0.0, y = 0.0; };

struct Curve {
    CurveKind kind = CurveKind::Linear;
    double param = 0.0;                 // Power p / Exp+Log k / Step n / Blend w
    double x1 = 0.42, y1 = 0.0, x2 = 0.58, y2 = 1.0;  // Bezier
    double split = 0.5, splitValue = 0.5;             // Chain
    double remapLo = 0.0, remapHi = 1.0;              // Remap
    std::vector<CurvePoint> points;     // PointsLinear / PointsSmooth
    std::vector<double> lut;            // Lut
    std::shared_ptr<const Curve> a, b;  // composition operands

    [[nodiscard]] double sample(double t01) const;         // t clamped 0..1
    [[nodiscard]] double sampleClamped(double t01) const;  // + value clamped
    // Derivative df/dt. Analytic where cheap, central difference otherwise;
    // snap/step kinds report 0 away from jumps (documented, not infinity).
    [[nodiscard]] double derivative(double t01) const;
    // Inverse: t with f(t)=y. Only for monotonic non-decreasing curves
    // (checked); nullopt otherwise or when y is outside the value range.
    [[nodiscard]] std::optional<double> inverse(double y) const;
    [[nodiscard]] bool isMonotonic() const;  // non-decreasing on [0,1]
    [[nodiscard]] bool valid(std::string* why = nullptr) const;
    [[nodiscard]] std::string describe() const;  // human/AI explain hook
    // n+1 samples at t=i/n (n>=1); empty for n<1.
    [[nodiscard]] std::vector<double> sampleTable(int n) const;
    // ASCII sparkline of the shape, width chars (8..120), for lists/logs.
    [[nodiscard]] std::string sparkline(int width = 24) const;

    // Factories (all validate-by-construction; still check valid() after
    // hand-editing fields).
    static Curve linear() { return {}; }
    static Curve simple(CurveKind k) { Curve c; c.kind = k; return c; }
    static Curve power(double p) { Curve c; c.kind = CurveKind::Power; c.param = p; return c; }
    static Curve easeIn() { Curve c; c.kind = CurveKind::EaseInCubic; return c; }
    static Curve easeOut() { Curve c; c.kind = CurveKind::EaseOutCubic; return c; }
    static Curve easeInOut() { Curve c; c.kind = CurveKind::EaseInOutCubic; return c; }
    static Curve sineInOut() { Curve c; c.kind = CurveKind::SineInOut; return c; }
    static Curve exponential(double k = 4.0) { Curve c; c.kind = CurveKind::Exponential; c.param = k; return c; }
    static Curve logarithmic(double k = 9.0) { Curve c; c.kind = CurveKind::Logarithmic; c.param = k; return c; }
    static Curve snapStart() { Curve c; c.kind = CurveKind::SnapStart; return c; }
    static Curve snapEnd() { Curve c; c.kind = CurveKind::SnapEnd; return c; }
    static Curve step(int n) { Curve c; c.kind = CurveKind::Step; c.param = n; return c; }
    static Curve bezier(double x1, double y1, double x2, double y2) {
        Curve c; c.kind = CurveKind::Bezier; c.x1 = x1; c.y1 = y1; c.x2 = x2; c.y2 = y2; return c;
    }
    static Curve pointsLinear(std::vector<CurvePoint> pts) {
        Curve c; c.kind = CurveKind::PointsLinear; c.points = std::move(pts); return c;
    }
    static Curve pointsSmooth(std::vector<CurvePoint> pts) {
        Curve c; c.kind = CurveKind::PointsSmooth; c.points = std::move(pts); return c;
    }
    static Curve fromLut(std::vector<double> table) {
        Curve c; c.kind = CurveKind::Lut; c.lut = std::move(table); return c;
    }
    static Curve reverse(Curve inner);
    static Curve mirror(Curve easeInCurve);
    static Curve chain(Curve first, Curve second, double splitAt = 0.5,
                       std::optional<double> valueAtSplit = std::nullopt);
    static Curve blend(Curve first, Curve second, double w);
    static Curve invert(Curve inner);
    static Curve remap(Curve inner, double lo, double hi);  // hold-fade-hold

    bool operator==(const Curve& o) const;  // structural (deep) equality
    bool operator!=(const Curve& o) const { return !(*this == o); }
};

const char* curveKindName(CurveKind k);
std::optional<CurveKind> curveKindFromName(const std::string& name);

// Dimmer-curve helpers: bake a curve to an output table and apply it to
// 8/16-bit values with round-to-nearest. n = entries (2..65536).
std::vector<double> bakeLut(const Curve& c, int n = 256);
std::uint8_t applyCurve8(const Curve& c, std::uint8_t v);
std::uint16_t applyCurve16(const Curve& c, std::uint16_t v);

// Versioned single-line text form, round-trippable:
//   curve1 <kind> [key=value ...] [pts=x:y,x:y] [lut=v,v,...]
//   composition nests as a=(...) b=(...) with balanced parentheses.
std::string serializeCurve(const Curve& c);
Status deserializeCurve(const std::string& text, Curve& out);

// ------------------------------------------------------------- curve library
struct LibraryEntry {
    std::string name;
    Curve curve;
    std::string description;
    std::vector<std::string> tags;
    bool builtin = false;
};

// Named preset + user curve registry. Builtins are protected from
// removal/overwrite unless force=true (so a show file can't silently
// redefine "Linear"). Search is case-insensitive substring over
// name/description/tags. Plain copy = snapshot/undo.
class CurveLibrary {
public:
    CurveLibrary();  // preloaded with builtin presets
    static CurveLibrary empty() { CurveLibrary l; l.entries_.clear(); return l; }

    [[nodiscard]] const LibraryEntry* find(const std::string& name) const;
    [[nodiscard]] std::vector<const LibraryEntry*> search(const std::string& query) const;
    [[nodiscard]] std::vector<std::string> names() const;  // sorted
    [[nodiscard]] std::size_t size() const { return entries_.size(); }

    Status add(LibraryEntry entry, bool force = false);
    Status remove(const std::string& name, bool force = false);
    Status rename(const std::string& from, const std::string& to);
    Status duplicate(const std::string& from, const std::string& to);

    // Whole-library text persistence (user + builtin entries; builtin flag
    // preserved). Strict: any malformed line fails the whole load.
    [[nodiscard]] std::string serialize() const;
    Status deserialize(const std::string& text);

private:
    std::map<std::string, LibraryEntry> entries_;
};

}  // namespace lumen::curves
