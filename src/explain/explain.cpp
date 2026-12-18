#include "lumen/explain/explain.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::explain {
namespace {
bool unit(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }
std::string num(double v) {
    char b[40]; std::snprintf(b, sizeof b, "%.4g", v); return b;
}
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b;
                } else o += c;
        }
    }
    return o;
}
double bestAlt(const Decision& d, const Alternative** which) {
    double best = -1.0; *which = nullptr;
    for (const auto& a : d.alternatives)
        if (a.score > best) { best = a.score; *which = &a; }
    return best;
}
}  // namespace

const char* errorName(Error e) {
    switch (e) {
        case Error::None: return "none";
        case Error::InvalidArgument: return "invalid_argument";
        case Error::OutOfRange: return "out_of_range";
        case Error::Empty: return "empty";
        case Error::NotFound: return "not_found";
    }
    return "unknown";
}
const char* kindName(Kind k) {
    switch (k) {
        case Kind::Intent: return "intent";
        case Kind::Palette: return "palette";
        case Kind::Movement: return "movement";
        case Kind::Intensity: return "intensity";
        case Kind::Effect: return "effect";
        case Kind::Safety: return "safety";
    }
    return "intent";
}
const char* sectionName(Section s) {
    switch (s) {
        case Section::Unknown: return "unknown";
        case Section::Intro: return "intro";
        case Section::Verse: return "verse";
        case Section::Build: return "build";
        case Section::Drop: return "drop";
        case Section::Break: return "break";
        case Section::Outro: return "outro";
    }
    return "unknown";
}
bool kindFromName(const std::string& n, Kind& out) {
    for (Kind k : {Kind::Intent, Kind::Palette, Kind::Movement,
                   Kind::Intensity, Kind::Effect, Kind::Safety})
        if (n == kindName(k)) { out = k; return true; }
    return false;
}
bool sectionFromName(const std::string& n, Section& out) {
    for (Section s : {Section::Unknown, Section::Intro, Section::Verse,
                      Section::Build, Section::Drop, Section::Break, Section::Outro})
        if (n == sectionName(s)) { out = s; return true; }
    return false;
}

Journal::Journal(std::size_t capacity) : capacity_(capacity ? capacity : 1) {}

Error Journal::setCapacity(std::size_t capacity) {
    if (capacity == 0) return Error::InvalidArgument;
    capacity_ = capacity;
    while (entries_.size() > capacity_) { entries_.pop_front(); ++dropped_; }
    if (cursorId_ && std::none_of(entries_.begin(), entries_.end(),
            [&](const Decision& d) { return d.id == *cursorId_; }))
        cursorId_ = entries_.empty() ? std::nullopt
                                     : std::optional<std::uint64_t>(entries_.front().id);
    return Error::None;
}

bool Journal::matches(const Decision& d) const {
    if (filter_.kind && d.kind != *filter_.kind) return false;
    if (filter_.section && d.inputs.section != *filter_.section) return false;
    if (d.inputs.confidence < filter_.minConfidence) return false;
    if (filter_.safetyClampsOnly &&
        std::none_of(d.constraints.begin(), d.constraints.end(),
                     [](const Constraint& c) { return c.safetyClamp; }))
        return false;
    return true;
}

Error Journal::record(Decision d, std::uint64_t& idOut) {
    const Inputs& in = d.inputs;
    if (d.chosenIntent.empty() || d.source.empty() || !unit(d.chosenScore) ||
        !unit(in.beatPhase) || !unit(in.energy) || !unit(in.confidence) ||
        !std::isfinite(in.timestampSec) || in.timestampSec < 0.0 ||
        !std::isfinite(in.bpm) || (in.bpm != 0.0 && (in.bpm < 20.0 || in.bpm > 300.0)))
        return Error::InvalidArgument;
    if (!entries_.empty() && in.timestampSec < entries_.back().inputs.timestampSec)
        return Error::InvalidArgument;  // journal is chronological
    for (const auto& a : d.alternatives)
        if (a.intent.empty() || !unit(a.score)) return Error::InvalidArgument;
    for (const auto& c : d.constraints)
        if (c.name.empty() || (c.hasValues &&
            (!std::isfinite(c.before) || !std::isfinite(c.after))))
            return Error::InvalidArgument;
    for (const auto& f : d.factors)
        if (f.name.empty() || !std::isfinite(f.contribution))
            return Error::InvalidArgument;

    const bool liveTail = !cursorId_ || cursorPos() ==
        static_cast<long>(filteredCount()) - 1;
    d.id = nextId_++;
    idOut = d.id;
    entries_.push_back(std::move(d));
    while (entries_.size() > capacity_) { entries_.pop_front(); ++dropped_; }
    if (liveTail && matches(entries_.back())) cursorId_ = entries_.back().id;
    else if (cursorId_ && std::none_of(entries_.begin(), entries_.end(),
                 [&](const Decision& e) { return e.id == *cursorId_; }))
        cursorId_ = entries_.empty() ? std::nullopt
                                     : std::optional<std::uint64_t>(entries_.front().id);
    return Error::None;
}

Error Journal::seedSimulated(std::size_t count) {
    if (count == 0) return Error::InvalidArgument;
    static const Section secs[] = {Section::Intro, Section::Verse, Section::Build,
                                   Section::Drop, Section::Drop, Section::Break,
                                   Section::Build, Section::Outro};
    static const Kind kinds[] = {Kind::Palette, Kind::Intensity, Kind::Movement,
                                 Kind::Effect, Kind::Safety, Kind::Palette,
                                 Kind::Intent, Kind::Intensity};
    static const char* chosen[] = {"warm_wash", "raise_intensity", "fan_sweep",
                                   "strobe_burst", "strobe_capped", "cool_break",
                                   "peak_look", "fade_out"};
    static const char* runner[] = {"cool_wash", "hold_intensity", "static_beams",
                                   "chase", "strobe_burst", "warm_hold",
                                   "hold_look", "snap_blackout"};
    const double t0 = entries_.empty() ? 0.0 : entries_.back().inputs.timestampSec + 4.0;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t k = i % 8;
        Decision d;
        d.kind = kinds[k];
        d.simulated = true; d.source = "sim";
        d.inputs.timestampSec = t0 + 4.0 * static_cast<double>(i);
        d.inputs.section = secs[k];
        d.inputs.beatPhase = 0.25 * static_cast<double>(i % 4);
        d.inputs.bpm = 124.0;
        d.inputs.energy = 0.25 + 0.09 * static_cast<double>((i * 3) % 8);
        d.inputs.confidence = 0.62 + 0.04 * static_cast<double>(i % 8);
        d.chosenIntent = chosen[k];
        d.chosenScore = 0.58 + 0.04 * static_cast<double>(i % 8);
        d.alternatives = {{runner[k], d.chosenScore - 0.14},
                          {"hold_previous", d.chosenScore - 0.27}};
        d.factors = {{"energy", 0.30 * d.inputs.energy, "section energy"},
                     {"section", 0.18, sectionName(secs[k])},
                     {"confidence", 0.20 * d.inputs.confidence, "input confidence"},
                     {"beat_phase", 0.05, "on-beat alignment"}};
        if (kinds[k] == Kind::Safety || kinds[k] == Kind::Effect)
            d.constraints.push_back({"strobe_rate_cap", "photosafety cap (SIM)",
                                     true, true, 14.0, 6.0});
        if (kinds[k] == Kind::Intensity)
            d.constraints.push_back({"intensity_ceiling", "venue ceiling (SIM)",
                                     false, true, 1.0, 0.9});
        std::uint64_t id = 0;
        if (Error e = record(std::move(d), id); e != Error::None) return e;
    }
    return Error::None;
}

Error Journal::byId(std::uint64_t id, Decision& out) const {
    for (const auto& d : entries_) if (d.id == id) { out = d; return Error::None; }
    return Error::NotFound;
}
void Journal::clear() { entries_.clear(); cursorId_.reset(); }

std::vector<std::size_t> Journal::filteredIndices() const {
    std::vector<std::size_t> idx;
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (matches(entries_[i])) idx.push_back(i);
    return idx;
}
long Journal::cursorPos() const {
    if (!cursorId_) return -1;
    auto idx = filteredIndices();
    for (std::size_t i = 0; i < idx.size(); ++i)
        if (entries_[idx[i]].id == *cursorId_) return static_cast<long>(i);
    return -1;
}
Error Journal::setFilter(Filter f) {
    if (!unit(f.minConfidence)) return Error::InvalidArgument;
    filter_ = f;
    auto idx = filteredIndices();
    if (idx.empty()) { cursorId_.reset(); return Error::None; }
    if (cursorPos() < 0) cursorId_ = entries_[idx.front()].id;
    return Error::None;
}
Error Journal::current(Decision& out) const {
    long pos = cursorPos();
    if (pos < 0) return Error::Empty;
    out = entries_[filteredIndices()[static_cast<std::size_t>(pos)]];
    return Error::None;
}
Error Journal::jumpToFiltered(std::size_t pos) {
    auto idx = filteredIndices();
    if (idx.empty()) return Error::Empty;
    if (pos >= idx.size()) return Error::OutOfRange;
    cursorId_ = entries_[idx[pos]].id;
    return Error::None;
}
Error Journal::stepForward() {
    long pos = cursorPos();
    if (pos < 0) return Error::Empty;
    return jumpToFiltered(static_cast<std::size_t>(pos) + 1);
}
Error Journal::stepBack() {
    long pos = cursorPos();
    if (pos < 0) return Error::Empty;
    if (pos == 0) return Error::OutOfRange;
    return jumpToFiltered(static_cast<std::size_t>(pos) - 1);
}
Error Journal::jumpToId(std::uint64_t id) {
    Decision d;
    if (Error e = byId(id, d); e != Error::None) return e;
    if (!matches(d)) return Error::NotFound;  // hidden by active filter
    cursorId_ = id;
    return Error::None;
}
Error Journal::jumpToLatest() {
    auto idx = filteredIndices();
    if (idx.empty()) return Error::Empty;
    cursorId_ = entries_[idx.back()].id;
    return Error::None;
}

Error Journal::explain(std::uint64_t id, Explanation& out) const {
    Decision d;
    if (Error e = byId(id, d); e != Error::None) return e;
    out = Explanation{};
    out.id = id;
    out.topFactors = d.factors;
    std::sort(out.topFactors.begin(), out.topFactors.end(),
              [](const Factor& a, const Factor& b) {
                  return std::abs(a.contribution) > std::abs(b.contribution); });
    const Alternative* alt = nullptr;
    const double best = bestAlt(d, &alt);
    out.margin = alt ? d.chosenScore - best : d.chosenScore;
    if (alt) out.runnerUp = alt->intent;
    out.summary = std::string(d.simulated ? "[SIM] " : "") + "chose '" +
        d.chosenIntent + "' (" + kindName(d.kind) + ", " +
        sectionName(d.inputs.section) + ", energy " + num(d.inputs.energy) +
        ", confidence " + num(d.inputs.confidence) + ", score " +
        num(d.chosenScore) + ")" +
        (alt ? " over '" + alt->intent + "' (" + num(best) + "), margin " +
               num(out.margin) : " with no alternative recorded") + ".";
    for (const auto& c : d.constraints)
        out.constraintNotes.push_back(
            std::string(c.safetyClamp ? "SAFETY CLAMP " : "constraint ") +
            c.name + ": " + c.detail +
            (c.hasValues ? " (" + num(c.before) + " -> " + num(c.after) + ")" : ""));
    if (!alt) {
        out.counterfactual = "No alternative recorded: counterfactual unavailable.";
    } else if (out.topFactors.empty()) {
        out.counterfactual = "No factors recorded: counterfactual unavailable.";
    } else {
        const Factor& top = out.topFactors.front();
        out.counterfactualFactorDelta = out.margin + 0.01;
        out.counterfactual = "If factor '" + top.name + "' contribution fell by " +
            num(out.counterfactualFactorDelta) + " (from " + num(top.contribution) +
            " to " + num(top.contribution - out.counterfactualFactorDelta) +
            "), all else equal, '" + alt->intent + "' would win.";
        // Linear-proportionality input estimate for named numeric inputs.
        double inputVal = -1.0;
        if (top.name == "energy") inputVal = d.inputs.energy;
        else if (top.name == "confidence") inputVal = d.inputs.confidence;
        else if (top.name == "beat_phase") inputVal = d.inputs.beatPhase;
        if (inputVal > 0.0 && std::abs(top.contribution) > 1e-9) {
            const double dv = inputVal * out.counterfactualFactorDelta /
                              std::abs(top.contribution);
            out.counterfactual += " Linear estimate: " + top.name + " " +
                num(inputVal) + " -> " + num(std::max(0.0, inputVal - dv)) +
                " would flip it.";
        }
    }
    return Error::None;
}
Error Journal::explainCurrent(Explanation& out) const {
    Decision d;
    if (Error e = current(d); e != Error::None) return e;
    return explain(d.id, out);
}

Stats Journal::stats() const {
    Stats s; s.size = entries_.size(); s.dropped = dropped_;
    double conf = 0.0, margin = 0.0;
    for (const auto& d : entries_) {
        conf += d.inputs.confidence;
        const Alternative* alt = nullptr;
        const double best = bestAlt(d, &alt);
        margin += alt ? d.chosenScore - best : d.chosenScore;
        for (const auto& c : d.constraints) if (c.safetyClamp) ++s.safetyClamps;
    }
    if (!entries_.empty()) {
        s.avgConfidence = conf / static_cast<double>(entries_.size());
        s.avgMargin = margin / static_cast<double>(entries_.size());
    }
    return s;
}

std::string Journal::decisionJson(const Decision& d) const {
    std::string o = "{\"id\":" + std::to_string(d.id) +
        ",\"kind\":\"" + kindName(d.kind) + "\"" +
        ",\"simulated\":" + (d.simulated ? "true" : "false") +
        ",\"source\":\"" + esc(d.source) + "\"" +
        ",\"timestampSec\":" + num(d.inputs.timestampSec) +
        ",\"section\":\"" + sectionName(d.inputs.section) + "\"" +
        ",\"beatPhase\":" + num(d.inputs.beatPhase) +
        ",\"bpm\":" + num(d.inputs.bpm) +
        ",\"energy\":" + num(d.inputs.energy) +
        ",\"confidence\":" + num(d.inputs.confidence) +
        ",\"chosen\":\"" + esc(d.chosenIntent) + "\"" +
        ",\"chosenScore\":" + num(d.chosenScore) + ",\"alternatives\":[";
    for (std::size_t i = 0; i < d.alternatives.size(); ++i)
        o += (i ? "," : "") + std::string("{\"intent\":\"") +
             esc(d.alternatives[i].intent) + "\",\"score\":" +
             num(d.alternatives[i].score) + "}";
    o += "],\"constraints\":[";
    for (std::size_t i = 0; i < d.constraints.size(); ++i) {
        const auto& c = d.constraints[i];
        o += (i ? "," : "") + std::string("{\"name\":\"") + esc(c.name) +
             "\",\"detail\":\"" + esc(c.detail) + "\",\"safetyClamp\":" +
             (c.safetyClamp ? "true" : "false") +
             (c.hasValues ? ",\"before\":" + num(c.before) +
                            ",\"after\":" + num(c.after) : "") + "}";
    }
    o += "],\"factors\":[";
    for (std::size_t i = 0; i < d.factors.size(); ++i)
        o += (i ? "," : "") + std::string("{\"name\":\"") + esc(d.factors[i].name) +
             "\",\"contribution\":" + num(d.factors[i].contribution) +
             ",\"detail\":\"" + esc(d.factors[i].detail) + "\"}";
    return o + "]}";
}
std::string Journal::exportJson() const {
    std::string o = "{\"schema\":\"lumen.explain/1\",\"dropped\":" +
                    std::to_string(dropped_) + ",\"decisions\":[";
    for (std::size_t i = 0; i < entries_.size(); ++i)
        o += (i ? "," : "") + decisionJson(entries_[i]);
    return o + "]}";
}
std::string Journal::exportText() const {
    std::string o = "LUMEN decision journal (S29.03) size=" +
        std::to_string(entries_.size()) + " dropped=" + std::to_string(dropped_) + "\n";
    for (const auto& d : entries_) {
        Explanation ex; explain(d.id, ex);
        o += "#" + std::to_string(d.id) + " t=" + num(d.inputs.timestampSec) +
             "s " + ex.summary + "\n  why:";
        for (const auto& f : ex.topFactors)
            o += " " + f.name + "=" + num(f.contribution);
        o += "\n  counterfactual: " + ex.counterfactual + "\n";
        for (const auto& n : ex.constraintNotes) o += "  " + n + "\n";
    }
    return o;
}

}  // namespace lumen::explain
