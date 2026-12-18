// LUMEN prog18 implementation. See include/lumen/prog18/prog18.hpp.
#include "lumen/prog18/prog18.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <numeric>

namespace lumen::prog18 {
namespace {

bool finite(double v) { return std::isfinite(v); }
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
std::set<std::string> sanitiseAttrs(const std::set<std::string>& attrs) {
    std::set<std::string> out;
    for (const std::string& attr : attrs) {
        std::string name = prog2::normalizeAttr(attr);
        if (!name.empty()) out.insert(name);
    }
    return out;
}
std::optional<double> valueAt(const ValueMap& values, FixtureId fixture,
                              const std::string& attribute) {
    auto fi = values.find(fixture);
    if (fi == values.end()) return std::nullopt;
    auto ai = fi->second.find(attribute);
    if (ai == fi->second.end() || !finite(ai->second)) return std::nullopt;
    return prog2::clamp01(ai->second);
}
template <typename T>
std::optional<int> nextFree(const std::map<int, T>& book, int from) {
    for (int id = std::max(1, from); id < std::numeric_limits<int>::max();
         ++id)
        if (!book.count(id)) return id;
    return std::nullopt;
}
EditReport18 fromReport14(const prog14::EditReport14& r) {
    EditReport18 out;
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
EditReport18 fromReport17(const prog17::EditReport17& r) {
    EditReport18 out;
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

// ==================================================== capability profiles
std::string supportName(Support s) {
    switch (s) {
        case Support::Supported: return "supported";
        case Support::Unsupported: return "unsupported";
        case Support::Unknown: return "unknown";
    }
    return "unknown";
}

bool FixtureTypeProfile::supports(const std::string& attribute) const {
    return attributes.count(prog2::normalizeAttr(attribute)) > 0;
}
std::vector<std::string> FixtureTypeProfile::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("profile with non-positive id");
    if (trim(name).empty()) problems.push_back("profile with empty name");
    if (attributes.empty())
        problems.push_back("profile '" + name + "' has no attributes");
    for (const std::string& attr : attributes)
        if (attr != prog2::normalizeAttr(attr) || attr.empty())
            problems.push_back("profile '" + name +
                               "' has unnormalised attribute '" + attr + "'");
    return problems;
}

FixtureTypeProfile* CapabilityBook::findMut(int id) {
    auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}
const FixtureTypeProfile* CapabilityBook::find(int id) const {
    auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}
const FixtureTypeProfile* CapabilityBook::findByName(
    const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, profile] : profiles_)
        if (lower(profile.name) == wanted) return &profile;
    return nullptr;
}
bool CapabilityBook::prepare(FixtureTypeProfile& profile, bool replace,
                             bool force) const {
    profile.name = trim(profile.name);
    profile.manufacturer = trim(profile.manufacturer);
    profile.model = trim(profile.model);
    profile.attributes = sanitiseAttrs(profile.attributes);
    if (profile.id <= 0 || profile.name.empty() ||
        profile.attributes.empty())
        return false;
    const FixtureTypeProfile* byId = find(profile.id);
    if (byId != nullptr && (!replace || (byId->locked && !force)))
        return false;
    const FixtureTypeProfile* byName = findByName(profile.name);
    if (byName != nullptr && byName->id != profile.id) return false;
    return true;
}
bool CapabilityBook::add(FixtureTypeProfile profile, bool replace,
                         bool force) {
    if (!prepare(profile, replace, force)) return false;
    profiles_[profile.id] = std::move(profile);
    return true;
}
bool CapabilityBook::remove(int id, bool force) {
    const FixtureTypeProfile* profile = find(id);
    if (profile == nullptr || (profile->locked && !force)) return false;
    profiles_.erase(id);
    for (auto it = assignments_.begin(); it != assignments_.end();) {
        if (it->second == id)
            it = assignments_.erase(it);
        else
            ++it;
    }
    return true;
}
bool CapabilityBook::rename(int id, std::string name) {
    FixtureTypeProfile* profile = findMut(id);
    name = trim(name);
    if (profile == nullptr || name.empty()) return false;
    const FixtureTypeProfile* clash = findByName(name);
    if (clash != nullptr && clash->id != id) return false;
    profile->name = std::move(name);
    return true;
}
bool CapabilityBook::duplicate(int id, int newId, std::string name) {
    const FixtureTypeProfile* source = find(id);
    if (source == nullptr) return false;
    FixtureTypeProfile copy = *source;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;  // a copy starts editable
    return add(std::move(copy));
}
bool CapabilityBook::setAttributes(int id, std::set<std::string> attributes,
                                   bool force) {
    FixtureTypeProfile* profile = findMut(id);
    std::set<std::string> clean = sanitiseAttrs(attributes);
    if (profile == nullptr || clean.empty() ||
        (profile->locked && !force))
        return false;
    profile->attributes = std::move(clean);
    return true;
}
bool CapabilityBook::addAttribute(int id, const std::string& attribute,
                                  bool force) {
    FixtureTypeProfile* profile = findMut(id);
    std::string name = prog2::normalizeAttr(attribute);
    if (profile == nullptr || name.empty() || (profile->locked && !force))
        return false;
    return profile->attributes.insert(name).second;
}
bool CapabilityBook::removeAttribute(int id, const std::string& attribute,
                                     bool force) {
    FixtureTypeProfile* profile = findMut(id);
    if (profile == nullptr || (profile->locked && !force)) return false;
    if (profile->attributes.size() <= 1) return false;  // never empty
    return profile->attributes.erase(prog2::normalizeAttr(attribute)) > 0;
}
bool CapabilityBook::setLocked(int id, bool locked) {
    FixtureTypeProfile* profile = findMut(id);
    if (profile == nullptr) return false;
    profile->locked = locked;
    return true;
}
std::vector<FixtureTypeProfile> CapabilityBook::list() const {
    std::vector<FixtureTypeProfile> out;
    for (const auto& [id, profile] : profiles_) out.push_back(profile);
    return out;
}
std::vector<FixtureTypeProfile> CapabilityBook::search(
    const std::string& needle) const {
    std::vector<FixtureTypeProfile> out;
    for (const auto& [id, profile] : profiles_) {
        bool hit = containsText(profile.name, needle) ||
                   containsText(profile.manufacturer, needle) ||
                   containsText(profile.model, needle) ||
                   containsText(profile.notes, needle);
        if (!hit)
            for (const std::string& attr : profile.attributes)
                if (containsText(attr, needle)) hit = true;
        if (hit) out.push_back(profile);
    }
    return out;
}
std::optional<int> CapabilityBook::nextFreeId(int from) const {
    return nextFree(profiles_, from);
}
std::size_t CapabilityBook::useStarterProfiles(bool replace) {
    struct Starter {
        const char* name;
        std::set<std::string> attributes;
    };
    const Starter starters[] = {
        {"Dimmer", {"dimmer"}},
        {"LED Wash",
         {"dimmer", "red", "green", "blue", "white", "strobe"}},
        {"Moving Spot",
         {"dimmer", "pan", "tilt", "color", "gobo", "focus", "iris",
          "zoom", "shutter", "strobe"}},
        {"Pixel Bar", {"dimmer", "red", "green", "blue", "strobe"}},
    };
    std::size_t added = 0;
    for (const Starter& starter : starters) {
        const FixtureTypeProfile* existing = findByName(starter.name);
        if (existing != nullptr && !replace) continue;
        FixtureTypeProfile profile;
        profile.id = existing != nullptr ? existing->id
                                         : nextFreeId().value_or(0);
        profile.name = starter.name;
        profile.attributes = starter.attributes;
        if (add(std::move(profile), replace, true)) ++added;
    }
    return added;
}

bool CapabilityBook::assign(FixtureId fixture, int profileId) {
    if (!prog2::validFixture(fixture) || find(profileId) == nullptr)
        return false;
    assignments_[fixture] = profileId;
    return true;
}
bool CapabilityBook::assignRange(const std::vector<FixtureId>& fixtures,
                                 int profileId) {
    if (find(profileId) == nullptr) return false;
    bool any = false;
    for (FixtureId fixture : dedupFixtures(fixtures))
        any = assign(fixture, profileId) || any;
    return any;
}
bool CapabilityBook::unassign(FixtureId fixture) {
    return assignments_.erase(fixture) > 0;
}
std::optional<int> CapabilityBook::typeOf(FixtureId fixture) const {
    auto it = assignments_.find(fixture);
    if (it == assignments_.end() || find(it->second) == nullptr)
        return std::nullopt;
    return it->second;
}
const FixtureTypeProfile* CapabilityBook::profileOf(
    FixtureId fixture) const {
    std::optional<int> id = typeOf(fixture);
    return id ? find(*id) : nullptr;
}
std::vector<FixtureId> CapabilityBook::fixturesOfType(int profileId) const {
    std::vector<FixtureId> out;
    for (const auto& [fixture, id] : assignments_)
        if (id == profileId) out.push_back(fixture);
    return out;
}
Support CapabilityBook::support(FixtureId fixture,
                                const std::string& attribute) const {
    const FixtureTypeProfile* profile = profileOf(fixture);
    if (profile == nullptr) return Support::Unknown;
    return profile->supports(attribute) ? Support::Supported
                                        : Support::Unsupported;
}
CapabilityAudit CapabilityBook::audit(const ValueMap& values) const {
    CapabilityAudit out;
    for (const auto& [fixture, attrs] : sanitiseValues(values)) {
        const FixtureTypeProfile* profile = profileOf(fixture);
        if (profile == nullptr) out.unknownFixtures.insert(fixture);
        for (const auto& [attr, value] : attrs) {
            ++out.checked;
            if (profile == nullptr) continue;
            if (profile->supports(attr))
                ++out.supported;
            else
                out.unsupported.push_back({fixture, attr, profile->name});
        }
    }
    return out;
}
ValueMap CapabilityBook::filterSupported(const ValueMap& values,
                                         bool keepUnknown) const {
    ValueMap out;
    for (const auto& [fixture, attrs] : sanitiseValues(values))
        for (const auto& [attr, value] : attrs) {
            Support verdict = support(fixture, attr);
            if (verdict == Support::Supported ||
                (verdict == Support::Unknown && keepUnknown))
                out[fixture][attr] = value;
        }
    return out;
}
std::set<std::string> CapabilityBook::commonAttributes(
    const std::vector<FixtureId>& fixtures) const {
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (ids.empty()) return {};
    const FixtureTypeProfile* first = profileOf(ids.front());
    if (first == nullptr) return {};
    std::set<std::string> common = first->attributes;
    for (std::size_t i = 1; i < ids.size() && !common.empty(); ++i) {
        const FixtureTypeProfile* profile = profileOf(ids[i]);
        if (profile == nullptr) return {};
        std::set<std::string> next;
        std::set_intersection(common.begin(), common.end(),
                              profile->attributes.begin(),
                              profile->attributes.end(),
                              std::inserter(next, next.begin()));
        common = std::move(next);
    }
    return common;
}
std::map<std::string, std::size_t> CapabilityBook::coverage(
    const std::vector<FixtureId>& fixtures) const {
    std::map<std::string, std::size_t> out;
    for (FixtureId fixture : dedupFixtures(fixtures)) {
        const FixtureTypeProfile* profile = profileOf(fixture);
        if (profile == nullptr) continue;
        for (const std::string& attr : profile->attributes) ++out[attr];
    }
    return out;
}
std::vector<std::string> CapabilityBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, profile] : profiles_) {
        for (const std::string& p : profile.validate())
            problems.push_back(p);
        if (!names.insert(lower(profile.name)).second)
            problems.push_back("duplicate profile name '" + profile.name +
                               "'");
    }
    for (const auto& [fixture, id] : assignments_) {
        if (!prog2::validFixture(fixture))
            problems.push_back("assignment for invalid fixture " +
                               std::to_string(fixture));
        if (find(id) == nullptr)
            problems.push_back("fixture " + std::to_string(fixture) +
                               " assigned to missing profile " +
                               std::to_string(id));
    }
    return problems;
}
void CapabilityBook::setAll(std::map<int, FixtureTypeProfile> profiles,
                            std::map<FixtureId, int> assignments) {
    profiles_.clear();
    assignments_.clear();
    for (auto& [id, profile] : profiles) {
        profile.id = id;
        add(std::move(profile));
    }
    for (const auto& [fixture, id] : assignments) assign(fixture, id);
}

// ======================================================= distribution tools
std::size_t Histogram::peakBin() const {
    std::size_t best = 0;
    for (std::size_t i = 1; i < bins.size(); ++i)
        if (bins[i] > bins[best]) best = i;
    return best;
}
std::size_t Histogram::emptyBins() const {
    return static_cast<std::size_t>(
        std::count(bins.begin(), bins.end(), std::size_t{0}));
}
double Histogram::entropyBits() const {
    if (count == 0) return 0.0;
    double entropy = 0.0;
    for (std::size_t bin : bins) {
        if (bin == 0) continue;
        double p = static_cast<double>(bin) / static_cast<double>(count);
        entropy -= p * (std::log(p) / std::log(2.0));
    }
    return entropy;
}
Histogram histogram(const std::vector<double>& values, std::size_t bins) {
    Histogram out;
    std::size_t binCount = std::min<std::size_t>(256, std::max<std::size_t>(1, bins));
    out.bins.assign(binCount, 0);
    bool first = true;
    for (double raw : values) {
        if (!finite(raw)) {
            ++out.ignored;
            continue;
        }
        double v = prog2::clamp01(raw);
        std::size_t bin = static_cast<std::size_t>(v * static_cast<double>(binCount));
        if (bin >= binCount) bin = binCount - 1;  // v == 1
        ++out.bins[bin];
        ++out.count;
        if (first) {
            out.min = out.max = v;
            first = false;
        } else {
            out.min = std::min(out.min, v);
            out.max = std::max(out.max, v);
        }
    }
    return out;
}
Histogram histogramAttribute(const ValueMap& values,
                             const std::string& attribute,
                             std::size_t bins,
                             const std::vector<FixtureId>& fixtures) {
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<double> samples;
    if (fixtures.empty()) {
        for (const auto& [fixture, attrs] : values)
            if (auto v = valueAt(values, fixture, attr)) samples.push_back(*v);
    } else {
        for (FixtureId fixture : dedupFixtures(fixtures))
            if (auto v = valueAt(values, fixture, attr)) samples.push_back(*v);
    }
    return histogram(samples, bins);
}

namespace {
// Present (fixture, value) pairs in input order + missing list.
struct PresentValues {
    std::vector<std::pair<FixtureId, double>> present;
    std::vector<FixtureId> missing;
    double min = 0.0, max = 0.0;
};
PresentValues collectPresent(const std::vector<FixtureId>& fixtures,
                             const std::string& attribute,
                             const ValueMap& current) {
    PresentValues out;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) {
        out.missing = dedupFixtures(fixtures);
        return out;
    }
    for (FixtureId fixture : dedupFixtures(fixtures)) {
        if (auto v = valueAt(current, fixture, attr)) {
            if (out.present.empty())
                out.min = out.max = *v;
            else {
                out.min = std::min(out.min, *v);
                out.max = std::max(out.max, *v);
            }
            out.present.push_back({fixture, *v});
        } else {
            out.missing.push_back(fixture);
        }
    }
    return out;
}
DistributionPlan finishPlan(const PresentValues& in,
                            const std::string& attribute,
                            const std::vector<double>& mapped) {
    DistributionPlan plan;
    plan.missing = in.missing;
    plan.sourceMin = in.min;
    plan.sourceMax = in.max;
    std::string attr = prog2::normalizeAttr(attribute);
    for (std::size_t i = 0; i < in.present.size(); ++i)
        plan.values[in.present[i].first][attr] =
            prog2::clamp01(mapped[i]);
    return plan;
}
} // namespace

DistributionPlan planEqualise(const std::vector<FixtureId>& fixtures,
                              const std::string& attribute,
                              const ValueMap& current, double lo, double hi) {
    PresentValues in = collectPresent(fixtures, attribute, current);
    double targetLo = prog2::clamp01(lo);
    double targetHi = prog2::clamp01(hi);
    std::size_t n = in.present.size();
    std::vector<double> mapped(n, (targetLo + targetHi) / 2.0);
    if (n >= 2) {
        std::vector<std::size_t> order(n);
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return in.present[a].second < in.present[b].second;
        });
        for (std::size_t begin = 0; begin < n;) {
            std::size_t end = begin + 1;
            while (end < n &&
                   in.present[order[end]].second ==
                       in.present[order[begin]].second)
                ++end;
            // Average rank of the tie group [begin, end).
            double rank = (static_cast<double>(begin) +
                           static_cast<double>(end - 1)) /
                          2.0;
            double t = rank / static_cast<double>(n - 1);
            for (std::size_t k = begin; k < end; ++k)
                mapped[order[k]] = targetLo + (targetHi - targetLo) * t;
            begin = end;
        }
    }
    return finishPlan(in, attribute, mapped);
}
DistributionPlan planNormalise(const std::vector<FixtureId>& fixtures,
                               const std::string& attribute,
                               const ValueMap& current, double lo, double hi) {
    PresentValues in = collectPresent(fixtures, attribute, current);
    double targetLo = prog2::clamp01(lo);
    double targetHi = prog2::clamp01(hi);
    std::vector<double> mapped;
    double span = in.max - in.min;
    for (const auto& [fixture, v] : in.present) {
        double t = span > 0.0 ? (v - in.min) / span : 0.5;
        mapped.push_back(targetLo + (targetHi - targetLo) * t);
    }
    return finishPlan(in, attribute, mapped);
}
DistributionPlan planCompress(const std::vector<FixtureId>& fixtures,
                              const std::string& attribute,
                              const ValueMap& current, double centre,
                              double ratio) {
    PresentValues in = collectPresent(fixtures, attribute, current);
    double c = prog2::clamp01(centre);
    double r = clampRange(ratio, 0.0, 8.0);
    std::vector<double> mapped;
    for (const auto& [fixture, v] : in.present)
        mapped.push_back(c + (v - c) * r);
    return finishPlan(in, attribute, mapped);
}

// ===================================================== neighbour smoothing
std::string smoothKernelName(SmoothKernel k) {
    switch (k) {
        case SmoothKernel::Box: return "box";
        case SmoothKernel::Triangle: return "triangle";
        case SmoothKernel::Gaussian: return "gaussian";
    }
    return "triangle";
}
std::optional<SmoothKernel> smoothKernelFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (SmoothKernel k :
         {SmoothKernel::Box, SmoothKernel::Triangle, SmoothKernel::Gaussian})
        if (smoothKernelName(k) == n) return k;
    return std::nullopt;
}
std::string edgeModeName(EdgeMode m) {
    switch (m) {
        case EdgeMode::Shrink: return "shrink";
        case EdgeMode::Clamp: return "clamp";
        case EdgeMode::Wrap: return "wrap";
        case EdgeMode::Zero: return "zero";
    }
    return "shrink";
}
std::optional<EdgeMode> edgeModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (EdgeMode m :
         {EdgeMode::Shrink, EdgeMode::Clamp, EdgeMode::Wrap, EdgeMode::Zero})
        if (edgeModeName(m) == n) return m;
    return std::nullopt;
}
std::vector<std::string> SmoothSpec::validate() const {
    std::vector<std::string> problems;
    if (radius < 0 || radius > 64)
        problems.push_back("smooth radius out of range 0..64");
    if (!finite(strength) || strength < 0.0 || strength > 1.0)
        problems.push_back("smooth strength out of range 0..1");
    if (iterations < 1 || iterations > 16)
        problems.push_back("smooth iterations out of range 1..16");
    return problems;
}
std::vector<double> kernelWeights(SmoothKernel kernel, int radius) {
    int r = std::min(64, std::max(0, radius));
    std::vector<double> weights;
    double sigma = std::max(0.5, static_cast<double>(r) / 2.0);
    double sum = 0.0;
    for (int offset = -r; offset <= r; ++offset) {
        double w = 1.0;
        switch (kernel) {
            case SmoothKernel::Box: w = 1.0; break;
            case SmoothKernel::Triangle:
                w = static_cast<double>(r + 1 - std::abs(offset));
                break;
            case SmoothKernel::Gaussian:
                w = std::exp(-(offset * offset) / (2.0 * sigma * sigma));
                break;
        }
        weights.push_back(w);
        sum += w;
    }
    if (sum > 0.0)
        for (double& w : weights) w /= sum;
    return weights;
}
std::vector<double> smoothValues(const std::vector<double>& values,
                                 const SmoothSpec& spec) {
    std::vector<double> current;
    current.reserve(values.size());
    for (double v : values)
        current.push_back(finite(v) ? prog2::clamp01(v) : 0.0);
    if (current.empty()) return current;
    int radius = std::min(64, std::max(0, spec.radius));
    double strength = clampRange(spec.strength, 0.0, 1.0);
    int iterations = std::min(16, std::max(1, spec.iterations));
    if (radius == 0 || strength == 0.0) return current;
    std::vector<double> weights = kernelWeights(spec.kernel, radius);
    long long n = static_cast<long long>(current.size());
    for (int pass = 0; pass < iterations; ++pass) {
        std::vector<double> next(current.size());
        for (long long i = 0; i < n; ++i) {
            double acc = 0.0, weightSum = 0.0;
            for (int offset = -radius; offset <= radius; ++offset) {
                double w = weights[static_cast<std::size_t>(offset + radius)];
                long long j = i + offset;
                double sample = 0.0;
                bool include = true;
                if (j < 0 || j >= n) {
                    switch (spec.edge) {
                        case EdgeMode::Shrink: include = false; break;
                        case EdgeMode::Clamp:
                            sample = current[static_cast<std::size_t>(
                                std::min(n - 1, std::max(0LL, j)))];
                            break;
                        case EdgeMode::Wrap:
                            sample = current[static_cast<std::size_t>(
                                ((j % n) + n) % n)];
                            break;
                        case EdgeMode::Zero: sample = 0.0; break;
                    }
                } else {
                    sample = current[static_cast<std::size_t>(j)];
                }
                if (!include) continue;
                acc += w * sample;
                weightSum += w;
            }
            double smoothed = weightSum > 0.0 ? acc / weightSum
                                              : current[static_cast<std::size_t>(i)];
            next[static_cast<std::size_t>(i)] = prog2::clamp01(
                current[static_cast<std::size_t>(i)] +
                (smoothed - current[static_cast<std::size_t>(i)]) * strength);
        }
        current = std::move(next);
    }
    return current;
}
SmoothPlan planSmooth(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const ValueMap& current, const SmoothSpec& spec) {
    SmoothPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> present;
    std::vector<double> samples;
    for (FixtureId fixture : dedupFixtures(fixtures)) {
        if (!attr.empty()) {
            if (auto v = valueAt(current, fixture, attr)) {
                present.push_back(fixture);
                samples.push_back(*v);
                continue;
            }
        }
        plan.missing.push_back(fixture);
    }
    std::vector<double> smoothed = smoothValues(samples, spec);
    for (std::size_t i = 0; i < present.size(); ++i)
        plan.values[present[i]][attr] = smoothed[i];
    return plan;
}

// ============================================================ noise fields
std::string noiseKindName(NoiseKind k) {
    switch (k) {
        case NoiseKind::ValueNoise: return "value-noise";
        case NoiseKind::RandomWalk: return "random-walk";
    }
    return "value-noise";
}
std::optional<NoiseKind> noiseKindFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (NoiseKind k : {NoiseKind::ValueNoise, NoiseKind::RandomWalk})
        if (noiseKindName(k) == n) return k;
    return std::nullopt;
}
std::string noiseApplyName(NoiseApply a) {
    switch (a) {
        case NoiseApply::Absolute: return "absolute";
        case NoiseApply::Additive: return "additive";
    }
    return "absolute";
}
std::optional<NoiseApply> noiseApplyFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (NoiseApply a : {NoiseApply::Absolute, NoiseApply::Additive})
        if (noiseApplyName(a) == n) return a;
    return std::nullopt;
}
std::vector<std::string> NoiseSpec::validate() const {
    std::vector<std::string> problems;
    if (!finite(offset) || offset < 0.0 || offset > 1.0)
        problems.push_back("noise offset out of range 0..1");
    if (!finite(amplitude) || amplitude < 0.0 || amplitude > 1.0)
        problems.push_back("noise amplitude out of range 0..1");
    if (!finite(wavelength) || wavelength < 1.0 || wavelength > 4096.0)
        problems.push_back("noise wavelength out of range 1..4096");
    if (octaves < 1 || octaves > 4)
        problems.push_back("noise octaves out of range 1..4");
    if (!finite(persistence) || persistence < 0.0 || persistence > 1.0)
        problems.push_back("noise persistence out of range 0..1");
    if (!finite(stepLimit) || stepLimit < 0.0 || stepLimit > 1.0)
        problems.push_back("noise step limit out of range 0..1");
    return problems;
}

namespace {
// splitmix64 finaliser: a platform-independent bit mixer.
std::uint64_t mix64(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
// Deterministic uniform in [0, 1) for (seed, stream, index).
double unitHash(std::uint64_t seed, std::uint64_t stream,
                std::uint64_t index) {
    std::uint64_t h = mix64(seed ^ mix64(stream * 0x2545f4914f6cdd1dULL +
                                         index + 0x9e3779b97f4a7c15ULL));
    return static_cast<double>(h >> 11) *
           (1.0 / static_cast<double>(1ULL << 53));
}
double smoothstep(double t) { return t * t * (3.0 - 2.0 * t); }
double valueNoiseAt(const NoiseSpec& spec, double position) {
    double total = 0.0, weightSum = 0.0;
    double wavelength = std::max(1.0, clampRange(spec.wavelength, 1.0, 4096.0));
    double weight = 1.0;
    int octaves = std::min(4, std::max(1, spec.octaves));
    double persistence = clampRange(spec.persistence, 0.0, 1.0);
    for (int octave = 0; octave < octaves; ++octave) {
        double scaled = position / wavelength;
        double knot = std::floor(scaled);
        double frac = scaled - knot;
        auto knotIndex = static_cast<std::uint64_t>(
            static_cast<long long>(knot) + (1LL << 40));
        double a = unitHash(spec.seed, static_cast<std::uint64_t>(octave),
                            knotIndex);
        double b = unitHash(spec.seed, static_cast<std::uint64_t>(octave),
                            knotIndex + 1);
        total += weight * (a + (b - a) * smoothstep(frac));
        weightSum += weight;
        weight *= persistence;
        wavelength = std::max(1.0, wavelength / 2.0);
    }
    return weightSum > 0.0 ? total / weightSum : 0.5;  // 0..1
}
double reflectInto(double v, double lo, double hi) {
    if (hi <= lo) return lo;
    // Reflect repeatedly (steps are bounded, one bounce is the
    // norm; the loop only guards pathological specs).
    for (int guard = 0; guard < 8 && (v < lo || v > hi); ++guard) {
        if (v < lo) v = lo + (lo - v);
        if (v > hi) v = hi - (v - hi);
    }
    return clampRange(v, lo, hi);
}
} // namespace

std::vector<double> noiseField(std::size_t count, const NoiseSpec& spec) {
    std::vector<double> out;
    out.reserve(count);
    double offset = prog2::clamp01(spec.offset);
    double amplitude = clampRange(spec.amplitude, 0.0, 1.0);
    double lo = prog2::clamp01(offset - amplitude);
    double hi = prog2::clamp01(offset + amplitude);
    if (spec.kind == NoiseKind::RandomWalk) {
        double step = clampRange(spec.stepLimit, 0.0, 1.0);
        double v = offset;
        for (std::size_t i = 0; i < count; ++i) {
            if (i > 0) {
                double delta =
                    (unitHash(spec.seed, 0x77616c6bULL, i) * 2.0 - 1.0) *
                    step;
                v = reflectInto(v + delta, lo, hi);
            }
            out.push_back(prog2::clamp01(v));
        }
        return out;
    }
    for (std::size_t i = 0; i < count; ++i) {
        double unit = valueNoiseAt(spec, static_cast<double>(i));
        out.push_back(prog2::clamp01(lo + (hi - lo) * unit));
    }
    return out;
}
NoisePlan planNoise(const std::vector<FixtureId>& fixtures,
                    const std::string& attribute, const NoiseSpec& spec,
                    NoiseApply apply, const ValueMap& current) {
    NoisePlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (attr.empty()) {
        plan.missing = ids;
        return plan;
    }
    std::vector<double> field = noiseField(ids.size(), spec);
    double offset = prog2::clamp01(spec.offset);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (apply == NoiseApply::Absolute) {
            plan.values[ids[i]][attr] = field[i];
        } else if (auto v = valueAt(current, ids[i], attr)) {
            plan.values[ids[i]][attr] =
                prog2::clamp01(*v + (field[i] - offset));
        } else {
            plan.missing.push_back(ids[i]);
        }
    }
    return plan;
}

// ======================================================== attribute routing
std::vector<std::string> RouteSpec::validate() const {
    std::vector<std::string> problems;
    if (prog2::normalizeAttr(source).empty())
        problems.push_back("route source attribute is empty");
    if (prog2::normalizeAttr(target).empty())
        problems.push_back("route target attribute is empty");
    if (!finite(scale) || scale < -4.0 || scale > 4.0)
        problems.push_back("route scale out of range -4..4");
    if (!finite(offset) || offset < -1.0 || offset > 1.0)
        problems.push_back("route offset out of range -1..1");
    if (fixtureShift < -4096 || fixtureShift > 4096)
        problems.push_back("route fixture shift out of range");
    return problems;
}
RoutePlan planRoute(const std::vector<FixtureId>& fixtures,
                    const ValueMap& current, const RouteSpec& spec) {
    RoutePlan plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    std::string source = prog2::normalizeAttr(spec.source);
    std::string target = prog2::normalizeAttr(spec.target);
    if (source.empty() || target.empty() || ids.empty()) {
        plan.missingSource = ids;
        return plan;
    }
    double scale = clampRange(spec.scale, -4.0, 4.0);
    double offset = clampRange(spec.offset, -1.0, 1.0);
    long long n = static_cast<long long>(ids.size());
    for (long long i = 0; i < n; ++i) {
        FixtureId from = ids[static_cast<std::size_t>(i)];
        long long j = i + spec.fixtureShift;
        if (spec.wrapShift) {
            j = ((j % n) + n) % n;
        } else if (j < 0 || j >= n) {
            plan.outOfRange.push_back(from);
            continue;
        }
        auto v = valueAt(current, from, source);
        if (!v) {
            plan.missingSource.push_back(from);
            continue;
        }
        double shaped = spec.invert ? 1.0 - *v : *v;
        plan.values[ids[static_cast<std::size_t>(j)]][target] =
            prog2::clamp01(scale * shaped + offset);
    }
    return plan;
}
RoutePlan planCopyAttribute(const std::vector<FixtureId>& fixtures,
                            const ValueMap& current,
                            const std::string& from, const std::string& to,
                            double scale, double offset, bool invert) {
    RouteSpec spec;
    spec.source = from;
    spec.target = to;
    spec.scale = scale;
    spec.offset = offset;
    spec.invert = invert;
    return planRoute(fixtures, current, spec);
}
SwapPlan planSwapAttributes(const std::vector<FixtureId>& fixtures,
                            const ValueMap& current,
                            const std::string& attrA,
                            const std::string& attrB) {
    SwapPlan plan;
    std::string a = prog2::normalizeAttr(attrA);
    std::string b = prog2::normalizeAttr(attrB);
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (a.empty() || b.empty() || a == b) {
        plan.incomplete = ids;
        return plan;
    }
    for (FixtureId fixture : ids) {
        auto va = valueAt(current, fixture, a);
        auto vb = valueAt(current, fixture, b);
        if (va && vb) {
            plan.values[fixture][a] = *vb;
            plan.values[fixture][b] = *va;
        } else if (va || vb) {
            plan.incomplete.push_back(fixture);
        }
    }
    return plan;
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog18Desk::desk() {
    return prog17.prog16.prog15.prog14.prog13.prog12.prog11.prog10.prog9
        .prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog18Desk::desk() const {
    return prog17.prog16.prog15.prog14.prog13.prog12.prog11.prog10.prog9
        .prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
void Prog18Desk::journal(const std::string& kind,
                         const std::string& label, std::size_t applied,
                         std::size_t skipped, bool ok) {
    prog17.prog16.prog15.prog14.prog13.prog12.prog11.prog10.prog9.prog8
        .prog7.prog6.prog5.journal.record(kind, label, "", applied,
                                          skipped, ok);
}
EditReport18 Prog18Desk::writePlan(const ValueMap& plan,
                                   prog14::ProvenanceSource source,
                                   const std::string& label, bool merge) {
    EditReport18 report;
    report.blind = desk().blind();
    if (plan.empty()) {
        report.skippedOther = 1;
        return report;
    }
    return fromReport14(prog17.prog16.prog15.prog14.applyValues(
        plan, merge, source, label));
}
std::vector<FixtureId> Prog18Desk::selectionIds() const {
    return desk().activeProgrammer().selection().ids();
}
ValueMap Prog18Desk::activeValues() const {
    return desk().activeProgrammer().activeValues();
}
EditReport18 Prog18Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    return fromReport17(
        prog17.setAttribute(attribute, value, fade, delay));
}
EditReport18 Prog18Desk::applyValues(const ValueMap& values, bool merge) {
    return fromReport17(prog17.applyValues(values, merge));
}

CapabilityAudit Prog18Desk::capabilityAudit() const {
    return capabilities.audit(activeValues());
}
EditReport18 Prog18Desk::applySupported(const ValueMap& values,
                                        bool keepUnknown, bool merge) {
    CapabilityAudit audit = capabilities.audit(values);
    ValueMap filtered = capabilities.filterSupported(values, keepUnknown);
    EditReport18 report = writePlan(filtered,
                                    prog14::ProvenanceSource::Imported,
                                    "capability-filtered apply", merge);
    report.skippedOther += audit.unsupported.size();
    if (!keepUnknown) {
        std::size_t unknownKeys = 0;
        ValueMap clean = sanitiseValues(values);
        for (FixtureId fixture : audit.unknownFixtures) {
            auto it = clean.find(fixture);
            if (it != clean.end()) unknownKeys += it->second.size();
        }
        report.skippedOther += unknownKeys;
    }
    journal("capabilities", "apply supported", report.applied,
            report.skipped(), report.applied > 0);
    return report;
}
std::set<std::string> Prog18Desk::selectionCommonAttributes() const {
    return capabilities.commonAttributes(selectionIds());
}

Histogram Prog18Desk::selectionHistogram(const std::string& attribute,
                                         std::size_t bins) const {
    return histogramAttribute(activeValues(), attribute, bins,
                              selectionIds());
}
EditReport18 Prog18Desk::equaliseSelection(const std::string& attribute,
                                           double lo, double hi) {
    DistributionPlan plan =
        planEqualise(selectionIds(), attribute, activeValues(), lo, hi);
    EditReport18 report = writePlan(plan.values,
                                    prog14::ProvenanceSource::Relative,
                                    "equalise " +
                                        prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("distribution",
            "equalise " + prog2::normalizeAttr(attribute), report.applied,
            report.skipped(), report.applied > 0);
    return report;
}
EditReport18 Prog18Desk::normaliseSelection(const std::string& attribute,
                                            double lo, double hi) {
    DistributionPlan plan =
        planNormalise(selectionIds(), attribute, activeValues(), lo, hi);
    EditReport18 report = writePlan(plan.values,
                                    prog14::ProvenanceSource::Relative,
                                    "normalise " +
                                        prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("distribution",
            "normalise " + prog2::normalizeAttr(attribute), report.applied,
            report.skipped(), report.applied > 0);
    return report;
}
EditReport18 Prog18Desk::compressSelection(const std::string& attribute,
                                           double centre, double ratio) {
    DistributionPlan plan = planCompress(selectionIds(), attribute,
                                         activeValues(), centre, ratio);
    EditReport18 report = writePlan(plan.values,
                                    prog14::ProvenanceSource::Relative,
                                    "compress " +
                                        prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("distribution",
            "compress " + prog2::normalizeAttr(attribute), report.applied,
            report.skipped(), report.applied > 0);
    return report;
}

SmoothPlan Prog18Desk::previewSmooth(const std::string& attribute) const {
    return planSmooth(selectionIds(), attribute, activeValues(), smooth);
}
EditReport18 Prog18Desk::smoothSelection(const std::string& attribute) {
    SmoothPlan plan = previewSmooth(attribute);
    EditReport18 report = writePlan(plan.values,
                                    prog14::ProvenanceSource::Relative,
                                    "smooth " +
                                        prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("smooth", "smooth " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

std::vector<double> Prog18Desk::previewNoise() const {
    return noiseField(selectionIds().size(), noise);
}
EditReport18 Prog18Desk::applyNoiseSelection(const std::string& attribute,
                                             NoiseApply apply) {
    NoisePlan plan = planNoise(selectionIds(), attribute, noise, apply,
                               activeValues());
    EditReport18 report = writePlan(plan.values,
                                    prog14::ProvenanceSource::Effect,
                                    "noise " +
                                        prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("noise",
            "noise " + prog2::normalizeAttr(attribute) + " " +
                noiseKindName(noise.kind),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

EditReport18 Prog18Desk::routeSelection() { return routeSelection(route); }
EditReport18 Prog18Desk::routeSelection(const RouteSpec& spec) {
    RoutePlan plan = planRoute(selectionIds(), activeValues(), spec);
    EditReport18 report = writePlan(
        plan.values, prog14::ProvenanceSource::Clone,
        "route " + prog2::normalizeAttr(spec.source) + "->" +
            prog2::normalizeAttr(spec.target));
    report.skippedOther += plan.missingSource.size() + plan.outOfRange.size();
    journal("route",
            "route " + prog2::normalizeAttr(spec.source) + "->" +
                prog2::normalizeAttr(spec.target),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
EditReport18 Prog18Desk::copyAttributeSelection(const std::string& from,
                                                const std::string& to,
                                                double scale, double offset,
                                                bool invert) {
    RouteSpec spec;
    spec.source = from;
    spec.target = to;
    spec.scale = scale;
    spec.offset = offset;
    spec.invert = invert;
    return routeSelection(spec);
}
EditReport18 Prog18Desk::swapSelection(const std::string& attrA,
                                       const std::string& attrB) {
    SwapPlan plan =
        planSwapAttributes(selectionIds(), activeValues(), attrA, attrB);
    EditReport18 report = writePlan(
        plan.values, prog14::ProvenanceSource::Clone,
        "swap " + prog2::normalizeAttr(attrA) + "<->" +
            prog2::normalizeAttr(attrB));
    report.skippedOther += plan.incomplete.size();
    journal("route",
            "swap " + prog2::normalizeAttr(attrA) + "<->" +
                prog2::normalizeAttr(attrB),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

std::vector<std::string> Prog18Desk::validateAll(
    double loopDuration) const {
    std::vector<std::string> problems = prog17.validateAll(loopDuration);
    for (const std::string& p : capabilities.validate())
        problems.push_back("capabilities: " + p);
    for (const std::string& p : smooth.validate())
        problems.push_back("smooth: " + p);
    for (const std::string& p : noise.validate())
        problems.push_back("noise: " + p);
    for (const std::string& p : route.validate())
        problems.push_back("route: " + p);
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
} // namespace

std::string Prog18Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(18);
    root.object["prog17"] = Json::makeString(prog17.toJson());

    Json profilesJson = Json::makeArray();
    for (const FixtureTypeProfile& profile : capabilities.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(profile.id);
        j.object["name"] = Json::makeString(profile.name);
        Json attrs = Json::makeArray();
        for (const std::string& attr : profile.attributes)
            attrs.array.push_back(Json::makeString(attr));
        j.object["attributes"] = std::move(attrs);
        j.object["manufacturer"] = Json::makeString(profile.manufacturer);
        j.object["model"] = Json::makeString(profile.model);
        j.object["locked"] = Json::makeBool(profile.locked);
        j.object["notes"] = Json::makeString(profile.notes);
        profilesJson.array.push_back(std::move(j));
    }
    root.object["capabilityProfiles"] = std::move(profilesJson);

    Json assignmentsJson = Json::makeArray();
    for (const auto& [fixture, profileId] : capabilities.assignments()) {
        Json j = Json::makeObject();
        j.object["fixture"] = Json::makeNumber(fixture);
        j.object["profile"] = Json::makeNumber(profileId);
        assignmentsJson.array.push_back(std::move(j));
    }
    root.object["capabilityAssignments"] = std::move(assignmentsJson);

    Json smoothJson = Json::makeObject();
    smoothJson.object["kernel"] =
        Json::makeString(smoothKernelName(smooth.kernel));
    smoothJson.object["radius"] = Json::makeNumber(smooth.radius);
    smoothJson.object["strength"] = Json::makeNumber(smooth.strength);
    smoothJson.object["iterations"] = Json::makeNumber(smooth.iterations);
    smoothJson.object["edge"] = Json::makeString(edgeModeName(smooth.edge));
    root.object["smooth"] = std::move(smoothJson);

    Json noiseJson = Json::makeObject();
    noiseJson.object["kind"] = Json::makeString(noiseKindName(noise.kind));
    // Seed as a string: JSON numbers cannot hold every uint64.
    noiseJson.object["seed"] = Json::makeString(std::to_string(noise.seed));
    noiseJson.object["offset"] = Json::makeNumber(noise.offset);
    noiseJson.object["amplitude"] = Json::makeNumber(noise.amplitude);
    noiseJson.object["wavelength"] = Json::makeNumber(noise.wavelength);
    noiseJson.object["octaves"] = Json::makeNumber(noise.octaves);
    noiseJson.object["persistence"] = Json::makeNumber(noise.persistence);
    noiseJson.object["stepLimit"] = Json::makeNumber(noise.stepLimit);
    root.object["noise"] = std::move(noiseJson);

    Json routeJson = Json::makeObject();
    routeJson.object["source"] = Json::makeString(route.source);
    routeJson.object["target"] = Json::makeString(route.target);
    routeJson.object["fixtureShift"] = Json::makeNumber(route.fixtureShift);
    routeJson.object["scale"] = Json::makeNumber(route.scale);
    routeJson.object["offset"] = Json::makeNumber(route.offset);
    routeJson.object["invert"] = Json::makeBool(route.invert);
    routeJson.object["wrapShift"] = Json::makeBool(route.wrapShift);
    root.object["route"] = std::move(routeJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog18Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog18: malformed JSON");
    const Json* prog17Json = root->find("prog17");
    if (prog17Json == nullptr || prog17Json->type != Json::Type::String)
        return fail("prog18: missing prog17 document");

    // Build into a scratch desk first: malformed input (including
    // a malformed nested prog17 document) mutates nothing.
    Prog18Desk scratch;
    std::string nestedError;
    if (!scratch.prog17.fromJson(prog17Json->str, &nestedError))
        return fail("prog18: nested prog17 invalid: " + nestedError);

    std::map<int, FixtureTypeProfile> profiles;
    if (const Json* list = root->find("capabilityProfiles");
        list && list->type == Json::Type::Array) {
        for (const Json& item : list->array) {
            FixtureTypeProfile profile;
            if (const Json* v = item.find("id"))
                profile.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) profile.name = v->text();
            if (const Json* v = item.find("attributes");
                v && v->type == Json::Type::Array)
                for (const Json& attr : v->array)
                    profile.attributes.insert(attr.text());
            if (const Json* v = item.find("manufacturer"))
                profile.manufacturer = v->text();
            if (const Json* v = item.find("model"))
                profile.model = v->text();
            if (const Json* v = item.find("locked"))
                profile.locked = v->flag();
            if (const Json* v = item.find("notes"))
                profile.notes = v->text();
            if (profile.id > 0) profiles[profile.id] = std::move(profile);
        }
    }
    std::map<FixtureId, int> assignments;
    if (const Json* list = root->find("capabilityAssignments");
        list && list->type == Json::Type::Array) {
        for (const Json& item : list->array) {
            FixtureId fixture = 0;
            int profileId = 0;
            if (const Json* v = item.find("fixture"))
                fixture = static_cast<FixtureId>(v->num());
            if (const Json* v = item.find("profile"))
                profileId = static_cast<int>(v->num());
            if (prog2::validFixture(fixture) && profileId > 0)
                assignments[fixture] = profileId;
        }
    }
    scratch.capabilities.setAll(std::move(profiles), std::move(assignments));

    if (const Json* j = root->find("smooth"); j && j->type == Json::Type::Object) {
        SmoothSpec spec;
        if (const Json* v = j->find("kernel"))
            if (auto parsed = smoothKernelFromName(v->text()))
                spec.kernel = *parsed;
        if (const Json* v = j->find("radius"))
            spec.radius = static_cast<int>(v->num(1.0));
        if (const Json* v = j->find("strength"))
            spec.strength = clampRange(v->num(1.0), 0.0, 1.0);
        if (const Json* v = j->find("iterations"))
            spec.iterations = static_cast<int>(v->num(1.0));
        if (const Json* v = j->find("edge"))
            if (auto parsed = edgeModeFromName(v->text())) spec.edge = *parsed;
        spec.radius = std::min(64, std::max(0, spec.radius));
        spec.iterations = std::min(16, std::max(1, spec.iterations));
        scratch.smooth = spec;
    }
    if (const Json* j = root->find("noise"); j && j->type == Json::Type::Object) {
        NoiseSpec spec;
        if (const Json* v = j->find("kind"))
            if (auto parsed = noiseKindFromName(v->text())) spec.kind = *parsed;
        if (const Json* v = j->find("seed")) {
            if (v->type == Json::Type::String) {
                char* tail = nullptr;
                unsigned long long parsed =
                    std::strtoull(v->str.c_str(), &tail, 10);
                if (tail != v->str.c_str())
                    spec.seed = static_cast<std::uint64_t>(parsed);
            } else if (v->type == Json::Type::Number && v->num() >= 0.0) {
                spec.seed = static_cast<std::uint64_t>(v->num());
            }
        }
        if (const Json* v = j->find("offset"))
            spec.offset = prog2::clamp01(v->num(0.5));
        if (const Json* v = j->find("amplitude"))
            spec.amplitude = clampRange(v->num(0.5), 0.0, 1.0);
        if (const Json* v = j->find("wavelength"))
            spec.wavelength = clampRange(v->num(4.0), 1.0, 4096.0);
        if (const Json* v = j->find("octaves"))
            spec.octaves =
                std::min(4, std::max(1, static_cast<int>(v->num(1.0))));
        if (const Json* v = j->find("persistence"))
            spec.persistence = clampRange(v->num(0.5), 0.0, 1.0);
        if (const Json* v = j->find("stepLimit"))
            spec.stepLimit = clampRange(v->num(0.1), 0.0, 1.0);
        scratch.noise = spec;
    }
    if (const Json* j = root->find("route"); j && j->type == Json::Type::Object) {
        RouteSpec spec;
        if (const Json* v = j->find("source"))
            spec.source = prog2::normalizeAttr(v->text());
        if (const Json* v = j->find("target"))
            spec.target = prog2::normalizeAttr(v->text());
        if (const Json* v = j->find("fixtureShift"))
            spec.fixtureShift = static_cast<int>(v->num());
        if (const Json* v = j->find("scale"))
            spec.scale = clampRange(v->num(1.0), -4.0, 4.0);
        if (const Json* v = j->find("offset"))
            spec.offset = clampRange(v->num(), -1.0, 1.0);
        if (const Json* v = j->find("invert")) spec.invert = v->flag();
        if (const Json* v = j->find("wrapShift")) spec.wrapShift = v->flag();
        scratch.route = spec;
    }

    *this = std::move(scratch);
    return true;
}

} // namespace lumen::prog18
