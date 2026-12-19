// Home / default values core. See home.hpp. TX OFF.
#include "lumen/home/home.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <sstream>

namespace lumen::home {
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
bool parseNum(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == '\0' && finiteIn(out);
}
bool validScope(const std::string& s) {
    return s == "all" || s == "dimmer" || s == "position" ||
           s == "color" || s == "beam";
}

}  // namespace

Engine::Engine() : homes_(defaultHomes()) {}

std::map<std::string, double> Engine::defaultHomes() {
    // Desk defaults (editable): intensity closed, position centred,
    // colour open-white off, beam neutral, shutter open.
    return {{"DIMMER", 0.0},   {"PAN", 0.5},      {"TILT", 0.5},
            {"RED", 0.0},      {"GREEN", 0.0},    {"BLUE", 0.0},
            {"WHITE", 0.0},    {"AMBER", 0.0},    {"UV", 0.0},
            {"CYAN", 0.0},     {"MAGENTA", 0.0},  {"YELLOW", 0.0},
            {"ZOOM", 0.5},     {"FOCUS", 0.5},    {"IRIS", 1.0},
            {"FROST", 0.0},    {"PRISM", 0.0},    {"GOBO", 0.0},
            {"SHUTTER", 1.0},  {"STROBE", 0.0}};
}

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

Engine::Snapshot Engine::snap() const {
    return {selection_, scope_, homes_, live_, hasLive_};
}
void Engine::restore(const Snapshot& s) {
    selection_ = s.selection; scope_ = s.scope; homes_ = s.homes;
    live_ = s.live; hasLive_ = s.hasLive; capturing_ = false;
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

bool Engine::homeValue(const std::string& attribute, double& out) const {
    const auto it = homes_.find(attribute);
    if (it == homes_.end()) return false;
    out = it->second;
    return true;
}

bool Engine::setSelection(const std::vector<std::string>& fixtures,
                          std::string& err) {
    if (fixtures.empty()) { err = "selezione vuota"; return false; }
    if (fixtures.size() > 512) {
        err = "selezione oltre 512 fixture"; return false;
    }
    std::set<std::string> seen;
    for (const std::string& f : fixtures) {
        if (!validFixture(f)) {
            err = "fixture id non valido: " + f; return false;
        }
        if (!seen.insert(f).second) {
            err = "fixture duplicata in selezione: " + f; return false;
        }
    }
    pushUndo();
    selection_ = fixtures;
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

bool Engine::setHome(const std::string& attribute, double value,
                     std::string& err) {
    if (!validAttribute(attribute)) {
        err = "attributo non valido (A-Z 0-9 _, max 64)"; return false;
    }
    if (!finiteIn(value)) {
        err = "valore home fuori 0..1 per " + attribute; return false;
    }
    if (homes_.size() >= 256 && !homes_.count(attribute)) {
        err = "registro home oltre 256 attributi"; return false;
    }
    pushUndo();
    homes_[attribute] = value;
    return true;
}

bool Engine::removeHome(const std::string& attribute, std::string& err) {
    if (!homes_.count(attribute)) {
        err = "nessun home registrato per " + attribute; return false;
    }
    pushUndo();
    homes_.erase(attribute);
    return true;
}

bool Engine::resetHomes(std::string& err) {
    (void)err;
    pushUndo();
    homes_ = defaultHomes();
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
    if (!hasLive_ || selection_.empty()) return rows;
    // Attribute universe for the scope: registered homes plus live
    // attributes of selected fixtures (the latter surface no-home).
    std::set<std::string> attrs;
    for (const auto& [attr, v] : homes_) {
        (void)v;
        if (inScope(scope_, attr)) attrs.insert(attr);
    }
    const std::set<std::string> sel(selection_.begin(), selection_.end());
    std::map<std::pair<std::string, std::string>, double> liveMap;
    for (const LiveRow& r : live_) {
        liveMap[{r.fixture, r.attribute}] = r.value;
        if (sel.count(r.fixture) && inScope(scope_, r.attribute))
            attrs.insert(r.attribute);
    }
    for (const std::string& f : selection_) {
        for (const std::string& attr : attrs) {
            PreviewRow p;
            p.fixture = f; p.attribute = attr;
            const auto li = liveMap.find({f, attr});
            p.hasLive = li != liveMap.end();
            if (p.hasLive) p.live = li->second;
            p.hasHome = homeValue(attr, p.home);
            if (!p.hasHome) {
                p.role = "no-home"; p.changed = false;
            } else if (!p.hasLive) {
                p.role = "missing-live"; p.changed = true;
            } else if (std::abs(p.live - p.home) <= 1e-9) {
                p.role = "already"; p.changed = false;
            } else {
                p.role = "home"; p.changed = true;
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
        if (r.role == "missing-live") ++n;
    return n;
}
int Engine::noHomeCount() const {
    int n = 0;
    for (const PreviewRow& r : previewRows())
        if (r.role == "no-home") ++n;
    return n;
}

bool Engine::importText(const std::string& text, std::string& err) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line != "LHM1") {
        err = "header LHM1 mancante";
        return false;
    }
    Snapshot next = snap();
    next.selection.clear(); next.scope = "all"; next.homes.clear();
    bool haveScope = false;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string key, a, b, extra;
        ls >> key >> a;
        if (key == "SCOPE") {
            if (!validScope(a)) {
                err = "SCOPE non valido: " + a; return false;
            }
            next.scope = a; haveScope = true;
        } else if (key == "SEL") {
            if (!validFixture(a)) {
                err = "SEL non valido: " + a; return false;
            }
            if (std::find(next.selection.begin(), next.selection.end(),
                          a) != next.selection.end()) {
                err = "SEL duplicato: " + a; return false;
            }
            if (next.selection.size() >= 512) {
                err = "SEL oltre 512 fixture"; return false;
            }
            next.selection.push_back(a);
        } else if (key == "HOME") {
            ls >> b;
            double v = 0.0;
            if (!validAttribute(a) || !parseNum(b, v)) {
                err = "HOME non valido: " + line; return false;
            }
            if (next.homes.count(a)) {
                err = "HOME duplicato: " + a; return false;
            }
            if (next.homes.size() >= 256) {
                err = "HOME oltre 256 attributi"; return false;
            }
            next.homes[a] = v;
        } else {
            err = "riga LHM1 sconosciuta: " + key;
            return false;
        }
        if (ls >> extra) {
            err = "riga LHM1 con campi extra: " + line; return false;
        }
    }
    if (!haveScope) { err = "SCOPE mancante in LHM1"; return false; }
    pushUndo();
    selection_ = next.selection; scope_ = next.scope; homes_ = next.homes;
    return true;
}

std::string Engine::stateJson() const {
    std::ostringstream o;
    o << "{\"scope\":\"" << scope_ << "\",\"selection\":[";
    for (size_t i = 0; i < selection_.size(); ++i)
        o << (i ? "," : "") << "\"" << selection_[i] << "\"";
    o << "],\"homes\":{";
    bool first = true;
    for (const auto& [attr, v] : homes_) {
        o << (first ? "" : ",") << "\"" << attr << "\":" << num(v);
        first = false;
    }
    o << "},\"hasLive\":" << (hasLive_ ? "true" : "false")
      << ",\"live\":" << liveCount()
      << ",\"changed\":" << changedCount()
      << ",\"already\":" << alreadyCount()
      << ",\"missing\":" << missingCount()
      << ",\"noHome\":" << noHomeCount()
      << ",\"canUndo\":" << (canUndo() ? "true" : "false")
      << ",\"canRedo\":" << (canRedo() ? "true" : "false")
      << ",\"rows\":[";
    const std::vector<PreviewRow> rows = previewRows();
    for (size_t i = 0; i < rows.size(); ++i) {
        const PreviewRow& r = rows[i];
        o << (i ? "," : "") << "{\"fixture\":\"" << r.fixture
          << "\",\"attribute\":\"" << r.attribute << "\",\"live\":"
          << (r.hasLive ? num(r.live) : std::string("null"))
          << ",\"home\":"
          << (r.hasHome ? num(r.home) : std::string("null"))
          << ",\"changed\":" << (r.changed ? "true" : "false")
          << ",\"role\":\"" << r.role << "\"}";
    }
    o << "]}";
    return o.str();
}

std::string Engine::report() const {
    std::ostringstream o;
    o << "Home/default · ambito " << scope_ << " · selezione "
      << selection_.size() << " fixture · home registrati "
      << homes_.size() << " · da cambiare " << changedCount()
      << " (senza live " << missingCount() << ") · gia home "
      << alreadyCount() << " · senza home " << noHomeCount()
      << " · TX OFF\n";
    if (!hasLive_)
        o << "live non catturato: preview non calcolata "
             "(nessun valore inventato)\n";
    for (const PreviewRow& r : previewRows())
        o << r.fixture << "." << r.attribute << " live "
          << (r.hasLive ? pct(r.live) : std::string("—")) << " -> home "
          << (r.hasHome ? pct(r.home) : std::string("—"))
          << " [" << r.role << "]\n";
    o << "LHM1\nSCOPE " << scope_ << "\n";
    for (const std::string& f : selection_) o << "SEL " << f << "\n";
    for (const auto& [attr, v] : homes_)
        o << "HOME " << attr << " " << num(v) << "\n";
    return o.str();
}

std::string Engine::summary() const {
    std::ostringstream o;
    o << "home ambito " << scope_ << " · selezione " << selection_.size()
      << " · da cambiare " << changedCount() << " · TX OFF";
    return o.str();
}

}  // namespace lumen::home
