// Clone core. See clone.hpp. TX OFF.
#include "lumen/clone/clone.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>

namespace lumen::clone {
namespace {

bool validFixture(const std::string& s) {
    if (s.empty() || s.size() > 64) return false;
    for (char c : s) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}
bool validAttribute(const std::string& s) {
    if (s.empty() || s.size() > 64) return false;
    for (char c : s) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        c == '_';
        if (!ok) return false;
    }
    return true;
}
bool finiteIn(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }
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
bool validScope(const std::string& s) {
    return s == "all" || s == "dimmer" || s == "position" ||
           s == "color" || s == "beam";
}
bool validMode(const std::string& s) { return s == "copy" || s == "mirror"; }

}  // namespace

bool Engine::inScope(const std::string& scope,
                     const std::string& attribute) {
    if (scope == "all") return true;
    if (scope == "dimmer")
        return attribute == "DIMMER" || attribute == "SHUTTER" ||
               attribute == "STROBE";
    if (scope == "position")
        return attribute == "PAN" || attribute == "TILT";
    if (scope == "color") {
        static const std::set<std::string> k = {
            "RED", "GREEN", "BLUE", "WHITE", "AMBER", "UV",
            "CYAN", "MAGENTA", "YELLOW", "COLOR_WHEEL"};
        return k.count(attribute) > 0;
    }
    if (scope == "beam") {
        static const std::set<std::string> k = {
            "ZOOM", "FOCUS", "IRIS", "FROST", "PRISM", "GOBO",
            "GOBO_ROT", "ANIMATION"};
        return k.count(attribute) > 0;
    }
    return false;
}

double Engine::clonedValue(const std::string& mode,
                           const std::string& attribute, double v) {
    if (mode == "mirror" && (attribute == "PAN" || attribute == "TILT"))
        return 1.0 - v;
    return v;
}

Engine::Snapshot Engine::snap() const {
    return {source_, targets_, scope_, mode_, live_, hasLive_};
}
void Engine::restore(const Snapshot& s) {
    source_ = s.source; targets_ = s.targets; scope_ = s.scope;
    mode_ = s.mode; live_ = s.live; hasLive_ = s.hasLive;
    capturing_ = false;
}
void Engine::pushUndo() {
    undo_.push_back(snap());
    if (undo_.size() > 64) undo_.erase(undo_.begin());
    redo_.clear();
}
bool Engine::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snap());
    restore(undo_.back()); undo_.pop_back();
    return true;
}
bool Engine::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snap());
    restore(redo_.back()); redo_.pop_back();
    return true;
}

bool Engine::setSource(const std::string& fixture, std::string& err) {
    if (!validFixture(fixture)) {
        err = "fixture sorgente non valida: " + fixture; return false;
    }
    pushUndo();
    source_ = fixture;
    return true;
}

bool Engine::setTargets(const std::vector<std::string>& fixtures,
                        std::string& err) {
    if (fixtures.empty()) { err = "target vuoti"; return false; }
    if (fixtures.size() > 512) {
        err = "target oltre 512 fixture"; return false;
    }
    std::set<std::string> seen;
    for (const std::string& f : fixtures) {
        if (!validFixture(f)) {
            err = "fixture id non valido: " + f; return false;
        }
        if (!seen.insert(f).second) {
            err = "fixture duplicata nei target: " + f; return false;
        }
    }
    pushUndo();
    targets_ = fixtures;
    return true;
}

bool Engine::setScope(const std::string& scope, std::string& err) {
    if (!validScope(scope)) {
        err = "ambito sconosciuto: " + scope +
              " (all|dimmer|position|color|beam)";
        return false;
    }
    pushUndo();
    scope_ = scope;
    return true;
}

bool Engine::setMode(const std::string& mode, std::string& err) {
    if (!validMode(mode)) {
        err = "modo sconosciuto: " + mode + " (copy|mirror)";
        return false;
    }
    pushUndo();
    mode_ = mode;
    return true;
}

bool Engine::beginLive(std::string& err) {
    if (capturing_) { err = "cattura live gia in corso"; return false; }
    pushUndo();
    live_.clear(); hasLive_ = false; capturing_ = true;
    return true;
}
bool Engine::addLive(const std::string& fixture,
                     const std::string& attribute, double value,
                     std::string& err) {
    if (!capturing_) { err = "cattura live non iniziata"; return false; }
    if (!validFixture(fixture)) {
        err = "fixture id non valido: " + fixture; return false;
    }
    if (!validAttribute(attribute)) {
        err = "attributo non valido (A-Z 0-9 _, max 64)"; return false;
    }
    if (!finiteIn(value)) {
        err = "valore live fuori 0..1 per " + fixture; return false;
    }
    for (const LiveRow& r : live_)
        if (r.fixture == fixture && r.attribute == attribute) {
            err = "riga live duplicata: " + fixture + "." + attribute;
            return false;
        }
    if (live_.size() >= 8192) {
        err = "snapshot live oltre 8192 righe"; return false;
    }
    live_.push_back({fixture, attribute, value});
    return true;
}
bool Engine::finishLive(std::string& err) {
    if (!capturing_) { err = "cattura live non iniziata"; return false; }
    std::sort(live_.begin(), live_.end(),
              [](const LiveRow& a, const LiveRow& b) {
                  return a.fixture != b.fixture ? a.fixture < b.fixture
                                                : a.attribute < b.attribute;
              });
    capturing_ = false; hasLive_ = true;
    return true;
}

std::vector<PreviewRow> Engine::previewRows() const {
    std::vector<PreviewRow> rows;
    if (!hasLive_ || source_.empty() || targets_.empty()) return rows;
    // Attribute universe for the scope: source attributes plus target
    // attributes (the latter surface no-source rows).
    const std::set<std::string> tgt(targets_.begin(), targets_.end());
    std::set<std::string> attrs;
    std::map<std::pair<std::string, std::string>, double> liveMap;
    for (const LiveRow& r : live_) {
        liveMap[{r.fixture, r.attribute}] = r.value;
        if ((r.fixture == source_ || tgt.count(r.fixture)) &&
            inScope(scope_, r.attribute))
            attrs.insert(r.attribute);
    }
    for (const std::string& f : targets_) {
        for (const std::string& attr : attrs) {
            PreviewRow p;
            p.fixture = f; p.attribute = attr;
            const auto li = liveMap.find({f, attr});
            p.hasLive = li != liveMap.end();
            if (p.hasLive) p.live = li->second;
            const auto si = liveMap.find({source_, attr});
            p.hasSource = si != liveMap.end();
            if (p.hasSource) {
                p.source = si->second;
                p.cloned = clonedValue(mode_, attr, p.source);
            }
            if (f == source_) {
                p.role = "self"; p.changed = false;
            } else if (!p.hasSource) {
                p.role = "no-source"; p.changed = false;
            } else if (!p.hasLive) {
                p.role = "missing-target"; p.changed = true;
            } else if (std::abs(p.live - p.cloned) <= 1e-9) {
                p.role = "already"; p.changed = false;
            } else {
                p.role = "clone"; p.changed = true;
            }
            rows.push_back(p);
        }
    }
    return rows;
}
int Engine::changedCount() const {
    int n = 0;
    for (const PreviewRow& r : previewRows()) if (r.changed) ++n;
    return n;
}
int Engine::alreadyCount() const {
    int n = 0;
    for (const PreviewRow& r : previewRows())
        if (r.role == "already") ++n;
    return n;
}
int Engine::missingCount() const {
    int n = 0;
    for (const PreviewRow& r : previewRows())
        if (r.role == "missing-target") ++n;
    return n;
}
int Engine::noSourceCount() const {
    int n = 0;
    for (const PreviewRow& r : previewRows())
        if (r.role == "no-source") ++n;
    return n;
}
int Engine::selfCount() const {
    int n = 0;
    for (const PreviewRow& r : previewRows())
        if (r.role == "self") ++n;
    return n;
}

bool Engine::importText(const std::string& text, std::string& err) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line != "LCL1") {
        err = "header LCL1 mancante";
        return false;
    }
    Snapshot next = snap();
    next.source.clear(); next.targets.clear();
    next.scope = "all"; next.mode = "copy";
    bool haveScope = false, haveMode = false;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string key, a, extra;
        ls >> key >> a;
        if (key == "SOURCE") {
            if (!validFixture(a)) {
                err = "SOURCE non valido: " + a; return false;
            }
            if (!next.source.empty()) {
                err = "SOURCE duplicato"; return false;
            }
            next.source = a;
        } else if (key == "SCOPE") {
            if (!validScope(a)) {
                err = "SCOPE non valido: " + a; return false;
            }
            next.scope = a; haveScope = true;
        } else if (key == "MODE") {
            if (!validMode(a)) {
                err = "MODE non valido: " + a; return false;
            }
            next.mode = a; haveMode = true;
        } else if (key == "TGT") {
            if (!validFixture(a)) {
                err = "TGT non valido: " + a; return false;
            }
            if (std::find(next.targets.begin(), next.targets.end(), a) !=
                next.targets.end()) {
                err = "TGT duplicato: " + a; return false;
            }
            if (next.targets.size() >= 512) {
                err = "TGT oltre 512 fixture"; return false;
            }
            next.targets.push_back(a);
        } else {
            err = "riga LCL1 sconosciuta: " + key;
            return false;
        }
        if (ls >> extra) {
            err = "riga LCL1 con campi extra: " + line; return false;
        }
    }
    if (next.source.empty()) { err = "SOURCE mancante in LCL1"; return false; }
    if (!haveScope) { err = "SCOPE mancante in LCL1"; return false; }
    if (!haveMode) { err = "MODE mancante in LCL1"; return false; }
    pushUndo();
    source_ = next.source; targets_ = next.targets;
    scope_ = next.scope; mode_ = next.mode;
    return true;
}

std::string Engine::stateJson() const {
    std::ostringstream o;
    o << "{\"source\":\"" << source_ << "\",\"targets\":[";
    for (size_t i = 0; i < targets_.size(); ++i)
        o << (i ? "," : "") << "\"" << targets_[i] << "\"";
    o << "],\"scope\":\"" << scope_ << "\",\"mode\":\"" << mode_
      << "\",\"hasLive\":" << (hasLive_ ? "true" : "false")
      << ",\"live\":" << liveCount()
      << ",\"changed\":" << changedCount()
      << ",\"already\":" << alreadyCount()
      << ",\"missing\":" << missingCount()
      << ",\"noSource\":" << noSourceCount()
      << ",\"self\":" << selfCount()
      << ",\"canUndo\":" << (canUndo() ? "true" : "false")
      << ",\"canRedo\":" << (canRedo() ? "true" : "false")
      << ",\"rows\":[";
    const std::vector<PreviewRow> rows = previewRows();
    for (size_t i = 0; i < rows.size(); ++i) {
        const PreviewRow& r = rows[i];
        o << (i ? "," : "") << "{\"fixture\":\"" << r.fixture
          << "\",\"attribute\":\"" << r.attribute << "\",\"live\":"
          << (r.hasLive ? num(r.live) : std::string("null"))
          << ",\"source\":"
          << (r.hasSource ? num(r.source) : std::string("null"))
          << ",\"cloned\":"
          << (r.hasSource ? num(r.cloned) : std::string("null"))
          << ",\"changed\":" << (r.changed ? "true" : "false")
          << ",\"role\":\"" << r.role << "\"}";
    }
    o << "]}";
    return o.str();
}

std::string Engine::report() const {
    std::ostringstream o;
    o << "Clone · sorgente " << (source_.empty() ? "—" : source_)
      << " · target " << targets_.size() << " fixture · ambito " << scope_
      << " · modo " << mode_ << " · da cambiare " << changedCount()
      << " (senza live target " << missingCount() << ") · gia uguali "
      << alreadyCount() << " · senza sorgente " << noSourceCount()
      << " · self " << selfCount() << " · TX OFF\n";
    if (!hasLive_)
        o << "live non catturato: preview non calcolata "
             "(nessun valore inventato)\n";
    for (const PreviewRow& r : previewRows())
        o << r.fixture << "." << r.attribute << " live "
          << (r.hasLive ? pct(r.live) : std::string("—")) << " -> clone "
          << (r.hasSource ? pct(r.cloned) : std::string("—"))
          << " (sorgente " << source_ << " "
          << (r.hasSource ? pct(r.source) : std::string("—")) << ")"
          << " [" << r.role << "]\n";
    o << "LCL1\nSOURCE " << source_ << "\nSCOPE " << scope_
      << "\nMODE " << mode_ << "\n";
    for (const std::string& f : targets_) o << "TGT " << f << "\n";
    return o.str();
}

std::string Engine::summary() const {
    std::ostringstream o;
    o << "clone sorgente " << (source_.empty() ? "—" : source_)
      << " · target " << targets_.size() << " · modo " << mode_
      << " · da cambiare " << changedCount() << " · TX OFF";
    return o.str();
}

}  // namespace lumen::clone
