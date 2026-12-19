// Programmer align/fan tools core. See progtools.hpp. TX OFF.
#include "lumen/progtools/progtools.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::progtools {
namespace {

bool validName(const std::string& s, bool upperOnly) {
    if (s.empty() || s.size() > 64) return false;
    for (char c : s) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        c == '_' || (!upperOnly && ((c >= 'a' && c <= 'z') ||
                                                    c == '-'));
        if (!ok) return false;
    }
    return true;
}
bool finiteIn(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}
std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
std::string pct(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f%%", v * 100.0);
    return buf;
}
bool needsCurrent(Op op) {
    return op != Op::Fan && op != Op::Gradient && op != Op::FanX &&
           op != Op::FanY && op != Op::PhaseX && op != Op::PhaseY;
}
bool needsGrid(Op op) {
    return op == Op::FanX || op == Op::FanY || op == Op::PhaseX ||
           op == Op::PhaseY;
}
bool isPhase(Op op) { return op == Op::PhaseX || op == Op::PhaseY; }

}  // namespace

const char* opName(Op op) {
    switch (op) {
        case Op::AlignFirst: return "align-first";
        case Op::AlignLast: return "align-last";
        case Op::AlignMean: return "align-mean";
        case Op::AlignMin: return "align-min";
        case Op::AlignMax: return "align-max";
        case Op::Fan: return "fan";
        case Op::Gradient: return "gradient";
        case Op::Mirror: return "mirror";
        case Op::Invert: return "invert";
        case Op::Shuffle: return "shuffle";
        case Op::Step: return "step";
        case Op::FanX: return "fan-x";
        case Op::FanY: return "fan-y";
        case Op::PhaseX: return "phase-x";
        case Op::PhaseY: return "phase-y";
    }
    return "unknown";
}

bool opFromName(const std::string& name, Op& op) {
    for (Op o : {Op::AlignFirst, Op::AlignLast, Op::AlignMean, Op::AlignMin,
                 Op::AlignMax, Op::Fan, Op::Gradient, Op::Mirror, Op::Invert,
                 Op::Shuffle, Op::Step, Op::FanX, Op::FanY, Op::PhaseX,
                 Op::PhaseY}) {
        if (name == opName(o)) { op = o; return true; }
    }
    return false;
}

Session::Snapshot Session::snap() const {
    return {attribute_, rows_, captured_, lastOp_};
}
void Session::restore(const Snapshot& s) {
    attribute_ = s.attribute; rows_ = s.rows;
    captured_ = s.captured; lastOp_ = s.lastOp; capturing_ = false;
}
void Session::pushUndo() {
    undo_.push_back(snap());
    if (undo_.size() > 64) undo_.erase(undo_.begin());
    redo_.clear();
}
bool Session::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snap());
    restore(undo_.back()); undo_.pop_back();
    return true;
}
bool Session::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snap());
    restore(redo_.back()); redo_.pop_back();
    return true;
}

bool Session::beginCapture(const std::string& attribute, std::string& err) {
    if (!validName(attribute, true)) {
        err = "attributo non valido (A-Z 0-9 _, max 64)";
        return false;
    }
    pushUndo();
    attribute_ = attribute;
    rows_.clear(); captured_ = false; capturing_ = true; lastOp_.clear();
    return true;
}

bool Session::addFixture(const std::string& fixture, bool hasCurrent,
                         double current, std::string& err) {
    return addFixtureImpl(fixture, hasCurrent, current, false, 0.0, 0.0,
                          err);
}

bool Session::addFixtureGrid(const std::string& fixture, bool hasCurrent,
                             double current, double gridX, double gridY,
                             std::string& err) {
    return addFixtureImpl(fixture, hasCurrent, current, true, gridX,
                          gridY, err);
}

bool Session::addFixtureImpl(const std::string& fixture, bool hasCurrent,
                             double current, bool hasGrid, double gridX,
                             double gridY, std::string& err) {
    if (!capturing_) { err = "nessuna cattura in corso"; return false; }
    if (!validName(fixture, false)) {
        err = "fixture id non valido: " + fixture;
        return false;
    }
    if (hasCurrent && !finiteIn(current, 0.0, 1.0)) {
        err = "valore corrente fuori 0..1 per " + fixture;
        return false;
    }
    if (hasGrid && !(finiteIn(gridX, 0.0, 1.0) &&
                     finiteIn(gridY, 0.0, 1.0))) {
        err = "coordinate selgrid x/y fuori 0..1 per " + fixture;
        return false;
    }
    for (const Row& r : rows_)
        if (r.fixture == fixture) {
            err = "duplicate fixture in selection: " + fixture;
            return false;
        }
    if (rows_.size() >= 512) { err = "selezione oltre 512 fixture"; return false; }
    Row r; r.fixture = fixture; r.hasCurrent = hasCurrent;
    r.current = hasCurrent ? current : 0.0;
    r.hasGrid = hasGrid;
    r.gridX = hasGrid ? gridX : 0.0;
    r.gridY = hasGrid ? gridY : 0.0;
    rows_.push_back(r);
    return true;
}

bool Session::finishCapture(std::string& err) {
    if (!capturing_) { err = "nessuna cattura in corso"; return false; }
    if (rows_.empty()) { err = "selezione vuota"; return false; }
    capturing_ = false; captured_ = true;
    return true;
}

bool Session::hasPreview() const {
    return !rows_.empty() && rows_.front().hasPreview;
}
bool Session::hasPhasePreview() const {
    return !rows_.empty() && rows_.front().hasPhase;
}
int Session::gridCount() const {
    int n = 0;
    for (const Row& r : rows_) if (r.hasGrid) ++n;
    return n;
}
int Session::missingCount() const {
    int n = 0;
    for (const Row& r : rows_) if (!r.hasCurrent) ++n;
    return n;
}
int Session::clampedCount() const {
    int n = 0;
    for (const Row& r : rows_) if (r.hasPreview && r.clamped) ++n;
    return n;
}
int Session::changedCount() const {
    int n = 0;
    for (const Row& r : rows_)
        if (r.hasPreview &&
            (!r.hasCurrent || std::fabs(r.preview - r.current) > 1e-9)) ++n;
    return n;
}

bool Session::applyOp(Op op, double a, double b, std::uint32_t seed,
                      std::string& err) {
    if (!captured_ || rows_.empty()) {
        err = "cattura prima la selezione";
        return false;
    }
    if ((op == Op::Fan || op == Op::FanX || op == Op::FanY) &&
        !(finiteIn(a, 0.0, 1.0) && finiteIn(b, 0.0, 2.0))) {
        err = "fan: centro 0..1, spread 0..2";
        return false;
    }
    if (isPhase(op) && !(finiteIn(a, 0.0, 1.0) && finiteIn(b, -4.0, 4.0))) {
        err = "phase: offset 0..1 cicli, spread -4..4 cicli";
        return false;
    }
    if (needsGrid(op) && gridCount() != int(rows_.size())) {
        err = std::string(opName(op)) +
              " richiede coordinate selgrid x/y: " +
              std::to_string(rows_.size() - gridCount()) +
              " fixture senza x/y (cattura da Selgrid)";
        return false;
    }
    if (op == Op::Gradient && !(finiteIn(a, 0.0, 1.0) && finiteIn(b, 0.0, 1.0))) {
        err = "gradient: da/a in 0..1";
        return false;
    }
    if (op == Op::Step && !finiteIn(a, -1.0, 1.0)) {
        err = "step: delta -1..1";
        return false;
    }
    if (needsCurrent(op) && missingCount() > 0) {
        err = "op richiede valori correnti: " +
              std::to_string(missingCount()) +
              " fixture senza valore nel programmer "
              "(fan/gradient/fan-x/fan-y/phase ok)";
        return false;
    }
    const std::size_t n = rows_.size();
    std::vector<double> raw(n, 0.0);
    auto pos = [&](std::size_t i) {
        return n > 1 ? double(i) / double(n - 1) : 0.5;
    };
    switch (op) {
        case Op::AlignFirst:
            std::fill(raw.begin(), raw.end(), rows_.front().current); break;
        case Op::AlignLast:
            std::fill(raw.begin(), raw.end(), rows_.back().current); break;
        case Op::AlignMean: case Op::AlignMin: case Op::AlignMax: {
            double v = rows_.front().current;
            if (op == Op::AlignMean) {
                double s = 0; for (const Row& r : rows_) s += r.current;
                v = s / double(n);
            } else {
                for (const Row& r : rows_)
                    v = op == Op::AlignMin ? std::min(v, r.current)
                                           : std::max(v, r.current);
            }
            std::fill(raw.begin(), raw.end(), v); break;
        }
        case Op::Fan:
            for (std::size_t i = 0; i < n; ++i)
                raw[i] = n > 1 ? a + (pos(i) - 0.5) * b : a;
            break;
        case Op::Gradient:
            for (std::size_t i = 0; i < n; ++i)
                raw[i] = n > 1 ? a + (b - a) * pos(i) : a;
            break;
        case Op::Mirror:
            for (std::size_t i = 0; i < n; ++i)
                raw[i] = rows_[n - 1 - i].current;
            break;
        case Op::Invert:
            for (std::size_t i = 0; i < n; ++i) raw[i] = 1.0 - rows_[i].current;
            break;
        case Op::Shuffle: {
            for (std::size_t i = 0; i < n; ++i) raw[i] = rows_[i].current;
            std::uint32_t st = seed ? seed : 0x9e3779b9u;
            auto next = [&]() {  // xorshift32, deterministic per seed
                st ^= st << 13; st ^= st >> 17; st ^= st << 5; return st;
            };
            for (std::size_t i = n; i-- > 1;) {
                const std::size_t j = next() % (i + 1);
                std::swap(raw[i], raw[j]);
            }
            break;
        }
        case Op::Step:
            for (std::size_t i = 0; i < n; ++i) raw[i] = rows_[i].current + a;
            break;
        case Op::FanX:
            for (std::size_t i = 0; i < n; ++i)
                raw[i] = a + (rows_[i].gridX - 0.5) * b;
            break;
        case Op::FanY:
            for (std::size_t i = 0; i < n; ++i)
                raw[i] = a + (rows_[i].gridY - 0.5) * b;
            break;
        case Op::PhaseX: case Op::PhaseY:
            break;  // computed below into phaseDeg, not raw[]
    }
    if (isPhase(op)) {
        pushUndo();
        for (std::size_t i = 0; i < n; ++i) {
            const double coord = op == Op::PhaseX ? rows_[i].gridX
                                                  : rows_[i].gridY;
            double deg = (a + (coord - 0.5) * b) * 360.0;
            deg = std::fmod(deg, 360.0);
            if (deg < 0.0) deg += 360.0;
            rows_[i].hasPhase = true;
            rows_[i].phaseDeg = deg;
            // Phase must never be applied as an attribute value:
            // drop any stale attribute preview.
            rows_[i].hasPreview = false;
            rows_[i].clamped = false;
        }
        lastOp_ = opName(op);
        return true;
    }
    pushUndo();
    for (std::size_t i = 0; i < n; ++i) {
        rows_[i].hasPhase = false;
        rows_[i].hasPreview = true;
        rows_[i].clamped = raw[i] < 0.0 || raw[i] > 1.0;
        rows_[i].preview = std::clamp(raw[i], 0.0, 1.0);
    }
    lastOp_ = opName(op);
    return true;
}

bool Session::clearPreview(std::string& err) {
    if (!hasPreview() && !hasPhasePreview()) {
        err = "nessuna preview da cancellare"; return false;
    }
    pushUndo();
    for (Row& r : rows_) {
        r.hasPreview = false; r.clamped = false; r.hasPhase = false;
    }
    lastOp_.clear();
    return true;
}

std::string Session::stateJson() const {
    std::string j = "{\"captured\":";
    j += captured_ ? "true" : "false";
    j += ",\"attribute\":\"" + attribute_ + "\"";
    j += ",\"count\":" + std::to_string(rows_.size());
    j += ",\"missing\":" + std::to_string(missingCount());
    j += ",\"gridCount\":" + std::to_string(gridCount());
    j += ",\"hasPhase\":";
    j += hasPhasePreview() ? "true" : "false";
    j += ",\"hasPreview\":";
    j += hasPreview() ? "true" : "false";
    j += ",\"op\":\"" + lastOp_ + "\"";
    j += ",\"changed\":" + std::to_string(changedCount());
    j += ",\"clamped\":" + std::to_string(clampedCount());
    j += ",\"canUndo\":"; j += canUndo() ? "true" : "false";
    j += ",\"canRedo\":"; j += canRedo() ? "true" : "false";
    j += ",\"rows\":[";
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const Row& r = rows_[i];
        if (i) j += ",";
        j += "{\"fixture\":\"" + r.fixture + "\",\"current\":";
        j += r.hasCurrent ? num(r.current) : "null";
        j += ",\"preview\":";
        j += r.hasPreview ? num(r.preview) : "null";
        j += ",\"changed\":";
        j += (r.hasPreview && (!r.hasCurrent ||
              std::fabs(r.preview - r.current) > 1e-9)) ? "true" : "false";
        j += ",\"clamped\":";
        j += (r.hasPreview && r.clamped) ? "true" : "false";
        j += ",\"x\":"; j += r.hasGrid ? num(r.gridX) : "null";
        j += ",\"y\":"; j += r.hasGrid ? num(r.gridY) : "null";
        j += ",\"phase\":"; j += r.hasPhase ? num(r.phaseDeg) : "null";
        j += "}";
    }
    j += "]}";
    return j;
}

std::string Session::report() const {
    std::string out = "Align/Fan programmer · " +
        (attribute_.empty() ? std::string("-") : attribute_) + " · " +
        std::to_string(rows_.size()) + " fixture · op " +
        (lastOp_.empty() ? std::string("nessuna") : lastOp_) +
        " · cambiati " + std::to_string(changedCount()) + " · clamp " +
        std::to_string(clampedCount()) + " · senza valore " +
        std::to_string(missingCount()) + " · griglia x/y " +
        std::to_string(gridCount()) + "/" +
        std::to_string(rows_.size()) + " · TX OFF\n";
    for (const Row& r : rows_) {
        out += r.fixture + "." + attribute_ + " " +
               (r.hasCurrent ? pct(r.current) : std::string("—")) + " -> " +
               (r.hasPreview ? pct(r.preview) : std::string("—")) +
               (r.hasPreview && r.clamped ? " (clamp)" : "") +
               (r.hasGrid ? " x " + num(r.gridX) + " y " + num(r.gridY)
                          : std::string(" x/y -")) +
               (r.hasPhase ? " fase " + num(r.phaseDeg) + "deg"
                           : std::string()) + "\n";
    }
    out += "LPT1|attr=" + attribute_ + "|op=" + lastOp_ + "|rows=";
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const Row& r = rows_[i];
        if (i) out += ",";
        out += r.fixture + ":" +
               (r.hasCurrent ? num(r.current) : std::string("-")) + ">" +
               (r.hasPreview ? num(r.preview) : std::string("-")) +
               "@" + (r.hasGrid ? num(r.gridX) + "," + num(r.gridY)
                                : std::string("-")) +
               "#" + (r.hasPhase ? num(r.phaseDeg) : std::string("-"));
    }
    out += "\nPreview calcolata in core; nulla applicato finche' l'UI "
           "non scrive nel programmer virtuale. Fase x/y: preview/"
           "report, non e' un attributo: si invia all'editor "
           "effetti (distribuzione Explicit) dal pannello. TX OFF.\n";
    return out;
}

std::string Session::summary() const {
    if (!captured_)
        return "Align/Fan: nessuna selezione catturata · TX OFF";
    return "Align/Fan " + attribute_ + " · " +
           std::to_string(rows_.size()) + " fixture · griglia " +
           std::to_string(gridCount()) + " · op " +
           (lastOp_.empty() ? std::string("nessuna") : lastOp_) +
           " · cambiati " + std::to_string(changedCount()) +
           " · TX OFF";
}

}  // namespace lumen::progtools
