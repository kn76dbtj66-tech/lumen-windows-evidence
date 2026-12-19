// LUMEN rig check: lamp life tracking implementation.
#include "lumen/rigcheck/lamp_hours.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>

namespace lumen::rigcheck {

const char* toString(SourceType t) {
    switch (t) {
        case SourceType::Discharge: return "discharge";
        case SourceType::Led: return "led";
        case SourceType::Tungsten: return "tungsten";
        case SourceType::Laser: return "laser";
        case SourceType::Unknown: return "unknown";
    }
    return "unknown";
}
std::optional<SourceType> sourceTypeFromString(const std::string& s) {
    if (s == "discharge") return SourceType::Discharge;
    if (s == "led") return SourceType::Led;
    if (s == "tungsten") return SourceType::Tungsten;
    if (s == "laser") return SourceType::Laser;
    if (s == "unknown") return SourceType::Unknown;
    return std::nullopt;
}
const char* toString(LampHealth h) {
    switch (h) {
        case LampHealth::Ok: return "ok";
        case LampHealth::Watch: return "watch";
        case LampHealth::DueSoon: return "due-soon";
        case LampHealth::Overdue: return "overdue";
        case LampHealth::Failed: return "failed";
        case LampHealth::Unknown: return "unknown";
    }
    return "unknown";
}

double defaultRatedHours(SourceType t) {
    switch (t) {
        case SourceType::Discharge: return 2000.0;   // typical MSR/HMI class
        case SourceType::Led: return 20000.0;        // L70 class planning value
        case SourceType::Tungsten: return 300.0;     // halogen stage lamp class
        case SourceType::Laser: return 10000.0;
        case SourceType::Unknown: return 0.0;
    }
    return 0.0;
}
std::uint32_t defaultRatedStrikes(SourceType t) {
    // Only discharge ignition meaningfully consumes electrode life.
    return t == SourceType::Discharge ? 4000u : 0u;
}

double wearWeight(SourceType t, double drive01) {
    const double d = std::clamp(drive01, 0.0, 1.0);
    switch (t) {
        case SourceType::Discharge: return 0.55 + 0.45 * d;       // struck = ageing
        case SourceType::Led: return d * d;                        // thermal
        case SourceType::Tungsten: return 0.02 + 0.98 * d * d * d; // evaporation
        case SourceType::Laser: return 0.10 + 0.90 * d;
        case SourceType::Unknown: return d;
    }
    return d;
}

bool LampConfig::validate(std::string* error) const {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (ratedHours < 0) return fail("ratedHours must be >= 0");
    if (!(watchFraction > 0 && watchFraction < dueSoonFraction && dueSoonFraction <= 1.0))
        return fail("need 0 < watchFraction < dueSoonFraction <= 1");
    if (strikeCostHours < 0) return fail("strikeCostHours must be >= 0");
    return true;
}

double LampTracker::ratedHours() const {
    return cfg_.ratedHours > 0 ? cfg_.ratedHours : defaultRatedHours(cfg_.type);
}
std::uint32_t LampTracker::ratedStrikes() const {
    return cfg_.ratedStrikes > 0 ? cfg_.ratedStrikes : defaultRatedStrikes(cfg_.type);
}
double LampTracker::strikeCostHours() const {
    if (cfg_.strikeCostHours > 0) return cfg_.strikeCostHours;
    return cfg_.type == SourceType::Discharge ? 0.25 : 0.0;  // ~15 min per strike
}

bool LampTracker::seedFromCounters(double clockHoursIn, std::uint32_t strikesIn,
                                   std::string* error) {
    if (!(clockHoursIn >= 0) || !std::isfinite(clockHoursIn)) {
        if (error) *error = "lamp hours must be a finite value >= 0";
        return false;
    }
    clockSeconds_ = clockHoursIn * 3600.0;
    // Fixture counters report clock hours; assume full-drive equivalence
    // plus strike cost until live ticking refines it.
    equivSeconds_ = clockSeconds_ + strikesIn * strikeCostHours() * 3600.0;
    strikes_ = strikesIn;
    return true;
}

bool LampTracker::strike(std::int64_t nowEpoch) {
    if (on_ || failed_) return false;
    on_ = true;
    ++strikes_;
    lastStrikeAt_ = nowEpoch;
    equivSeconds_ += strikeCostHours() * 3600.0;
    return true;
}
bool LampTracker::douse(std::int64_t) {
    if (!on_) return false;
    on_ = false;
    return true;
}
void LampTracker::markFailed(std::string) { failed_ = true; on_ = false; }

double LampTracker::tick(double dtSeconds, double drive01) {
    if (!on_ || !(dtSeconds > 0)) return 0.0;
    clockSeconds_ += dtSeconds;
    const double equiv = dtSeconds * wearWeight(cfg_.type, drive01);
    equivSeconds_ += equiv;
    return equiv / 3600.0;
}
double LampTracker::tickSamples(const std::vector<double>& drive01, double samplePeriodSeconds) {
    double total = 0.0;
    for (double d : drive01) total += tick(samplePeriodSeconds, d);
    return total;
}

LampHistoryEntry LampTracker::replace(std::int64_t nowEpoch, std::string reason) {
    LampHistoryEntry e;
    e.installedAt = installedAt_;
    e.removedAt = nowEpoch;
    e.clockHours = clockHours();
    e.equivalentHours = equivalentHours();
    e.strikes = strikes_;
    e.reason = std::move(reason);
    history_.push_back(e);
    on_ = false;
    failed_ = false;
    clockSeconds_ = equivSeconds_ = 0.0;
    strikes_ = 0;
    installedAt_ = nowEpoch;
    return e;
}

double LampTracker::lifeFraction() const {
    double f = 0.0;
    if (ratedHours() > 0) f = std::max(f, equivalentHours() / ratedHours());
    if (ratedStrikes() > 0)
        f = std::max(f, static_cast<double>(strikes_) / ratedStrikes());
    return f;
}
double LampTracker::remainingEquivalentHours() const {
    return ratedHours() - equivalentHours();
}
std::uint32_t LampTracker::remainingStrikes() const {
    if (ratedStrikes() == 0 || strikes_ >= ratedStrikes()) return 0;
    return ratedStrikes() - strikes_;
}
LampHealth LampTracker::health() const {
    if (failed_) return LampHealth::Failed;
    if (ratedHours() <= 0 && ratedStrikes() == 0) return LampHealth::Unknown;
    const double f = lifeFraction();
    if (f >= 1.0) return LampHealth::Overdue;
    if (f >= cfg_.dueSoonFraction) return LampHealth::DueSoon;
    if (f >= cfg_.watchFraction) return LampHealth::Watch;
    return LampHealth::Ok;
}
std::optional<double> LampTracker::forecastDaysToReplacement(double equivHoursPerDay) const {
    if (!(equivHoursPerDay > 0) || ratedHours() <= 0) return std::nullopt;
    const double rem = remainingEquivalentHours();
    return rem <= 0 ? 0.0 : rem / equivHoursPerDay;
}
std::optional<double> LampTracker::averageHoursPerDay(std::int64_t nowEpoch) const {
    if (installedAt_ <= 0 || nowEpoch <= installedAt_) return std::nullopt;
    const double days = static_cast<double>(nowEpoch - installedAt_) / 86400.0;
    return equivalentHours() / days;
}

// --- persistence -------------------------------------------------------------
namespace {
std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
bool parseDouble(const std::string& s, double& out) {
    try { std::size_t n = 0; out = std::stod(s, &n); return n == s.size(); }
    catch (...) { return false; }
}
bool parseI64(const std::string& s, std::int64_t& out) {
    try { std::size_t n = 0; out = std::stoll(s, &n); return n == s.size(); }
    catch (...) { return false; }
}
}  // namespace

std::string LampTracker::serialize() const {
    std::ostringstream o;
    o << "lumen-lamp v1\n";
    o << "type=" << toString(cfg_.type) << "\n";
    o << "rated_hours=" << num(cfg_.ratedHours) << "\n";
    o << "rated_strikes=" << cfg_.ratedStrikes << "\n";
    o << "watch_fraction=" << num(cfg_.watchFraction) << "\n";
    o << "due_soon_fraction=" << num(cfg_.dueSoonFraction) << "\n";
    o << "strike_cost_hours=" << num(cfg_.strikeCostHours) << "\n";
    o << "clock_seconds=" << num(clockSeconds_) << "\n";
    o << "equiv_seconds=" << num(equivSeconds_) << "\n";
    o << "strikes=" << strikes_ << "\n";
    o << "power_cycles=" << powerCycles_ << "\n";
    o << "installed_at=" << installedAt_ << "\n";
    o << "failed=" << (failed_ ? 1 : 0) << "\n";
    for (const auto& e : history_) {
        // reason is last field; strip newlines so the format stays line-based.
        std::string reason = e.reason;
        std::replace(reason.begin(), reason.end(), '\n', ' ');
        o << "history=" << e.installedAt << "," << e.removedAt << ","
          << num(e.clockHours) << "," << num(e.equivalentHours) << ","
          << e.strikes << "," << reason << "\n";
    }
    return o.str();
}

bool LampTracker::deserialize(const std::string& text, std::string* error) {
    auto fail = [&](const std::string& m) { if (error) *error = m; return false; };
    LampTracker t;
    bool sawHeader = false;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (!sawHeader) {
            if (line != "lumen-lamp v1") return fail("missing 'lumen-lamp v1' header");
            sawHeader = true;
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) return fail("bad line: " + line);
        const std::string key = line.substr(0, eq), val = line.substr(eq + 1);
        double d; std::int64_t i;
        if (key == "type") {
            auto v = sourceTypeFromString(val);
            if (!v) return fail("unknown source type: " + val);
            t.cfg_.type = *v;
        } else if (key == "rated_hours" && parseDouble(val, d)) t.cfg_.ratedHours = d;
        else if (key == "rated_strikes" && parseI64(val, i) && i >= 0) t.cfg_.ratedStrikes = (std::uint32_t)i;
        else if (key == "watch_fraction" && parseDouble(val, d)) t.cfg_.watchFraction = d;
        else if (key == "due_soon_fraction" && parseDouble(val, d)) t.cfg_.dueSoonFraction = d;
        else if (key == "strike_cost_hours" && parseDouble(val, d)) t.cfg_.strikeCostHours = d;
        else if (key == "clock_seconds" && parseDouble(val, d) && d >= 0) t.clockSeconds_ = d;
        else if (key == "equiv_seconds" && parseDouble(val, d) && d >= 0) t.equivSeconds_ = d;
        else if (key == "strikes" && parseI64(val, i) && i >= 0) t.strikes_ = (std::uint32_t)i;
        else if (key == "power_cycles" && parseI64(val, i) && i >= 0) t.powerCycles_ = (std::uint32_t)i;
        else if (key == "installed_at" && parseI64(val, i)) t.installedAt_ = i;
        else if (key == "failed") t.failed_ = (val == "1");
        else if (key == "history") {
            // installed,removed,clock,equiv,strikes,reason...
            std::vector<std::string> parts;
            std::size_t pos = 0;
            for (int n = 0; n < 5; ++n) {
                const auto comma = val.find(',', pos);
                if (comma == std::string::npos) return fail("bad history line");
                parts.push_back(val.substr(pos, comma - pos));
                pos = comma + 1;
            }
            LampHistoryEntry e;
            double c, q; std::int64_t a, b, s;
            if (!parseI64(parts[0], a) || !parseI64(parts[1], b) ||
                !parseDouble(parts[2], c) || !parseDouble(parts[3], q) ||
                !parseI64(parts[4], s))
                return fail("bad history numbers");
            e.installedAt = a; e.removedAt = b; e.clockHours = c;
            e.equivalentHours = q; e.strikes = (std::uint32_t)std::max<std::int64_t>(s, 0);
            e.reason = val.substr(pos);
            t.history_.push_back(std::move(e));
        } else {
            return fail("unknown or invalid key: " + key);
        }
    }
    if (!sawHeader) return fail("empty lamp record");
    std::string cfgErr;
    if (!t.cfg_.validate(&cfgErr)) return fail(cfgErr);
    t.on_ = false;  // a restored lamp is never assumed struck
    *this = std::move(t);
    return true;
}

}  // namespace lumen::rigcheck
