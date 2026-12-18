// Docking layout model: panels, tab groups, windows, multi-monitor, presets,
// save/restore via LayoutStore. Pure model; the shell renders it.
#include "lumen/workspace/workspace.hpp"
#include "json_util.hpp"
#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::workspace {
using namespace detail;

Rect Rect::intersection(const Rect& o) const {
    double x1 = std::max(x, o.x), y1 = std::max(y, o.y);
    double x2 = std::min(x + w, o.x + o.w), y2 = std::min(y + h, o.y + o.h);
    if (x2 <= x1 || y2 <= y1) return {x1, y1, 0, 0};
    return {x1, y1, x2 - x1, y2 - y1};
}
Rect Rect::clampedWithin(const Rect& b) const {
    Rect r = *this;
    r.w = std::min(r.w, b.w);
    r.h = std::min(r.h, b.h);
    r.x = std::clamp(r.x, b.x, b.x + b.w - r.w);
    r.y = std::clamp(r.y, b.y, b.y + b.h - r.h);
    return r;
}

const char* toString(PanelKind k) {
    switch (k) {
    case PanelKind::Stage3D: return "stage-3d";
    case PanelKind::Stage2D: return "stage-2d";
    case PanelKind::FixtureGrid: return "fixture-grid";
    case PanelKind::Programmer: return "programmer";
    case PanelKind::Playback: return "playback";
    case PanelKind::CueList: return "cue-list";
    case PanelKind::Effects: return "effects";
    case PanelKind::AudioAnalysis: return "audio-analysis";
    case PanelKind::AiDirector: return "ai-director";
    case PanelKind::Copilot: return "copilot";
    case PanelKind::Inspector: return "inspector";
    case PanelKind::FixtureBrowser: return "fixture-browser";
    case PanelKind::Timeline: return "timeline";
    case PanelKind::OutputMonitor: return "output-monitor";
    case PanelKind::CommandLine: return "command-line";
    case PanelKind::Patch: return "patch";
    case PanelKind::Groups: return "groups";
    case PanelKind::Presets: return "presets";
    case PanelKind::Help: return "help";
    case PanelKind::Custom: return "custom";
    }
    return "custom";
}
const char* toString(DockArea a) {
    switch (a) {
    case DockArea::Left: return "left";
    case DockArea::Right: return "right";
    case DockArea::Top: return "top";
    case DockArea::Bottom: return "bottom";
    case DockArea::Center: return "center";
    case DockArea::Floating: return "floating";
    case DockArea::Hidden: return "hidden";
    }
    return "center";
}
std::optional<PanelKind> panelKindFromString(const std::string& s) {
    for (int i = 0; i <= static_cast<int>(PanelKind::Custom); ++i) {
        auto k = static_cast<PanelKind>(i);
        if (s == toString(k)) return k;
    }
    return std::nullopt;
}
std::optional<DockArea> dockAreaFromString(const std::string& s) {
    for (int i = 0; i <= static_cast<int>(DockArea::Hidden); ++i) {
        auto a = static_cast<DockArea>(i);
        if (s == toString(a)) return a;
    }
    return std::nullopt;
}
bool panelKindIsSingleton(PanelKind k) {
    switch (k) {
    case PanelKind::Stage3D: case PanelKind::Stage2D: case PanelKind::Custom:
    case PanelKind::OutputMonitor: case PanelKind::CueList:
        return false; // multiple views of these make sense (multi-monitor)
    default:
        return true;
    }
}

// ------------------------------------------------------------------- Layout
Panel* Layout::findPanel(const std::string& id) {
    for (auto& p : panels) if (p.id == id) return &p;
    return nullptr;
}
const Panel* Layout::findPanel(const std::string& id) const {
    for (const auto& p : panels) if (p.id == id) return &p;
    return nullptr;
}
TabGroup* Layout::findTabGroup(const std::string& id) {
    for (auto& g : tabGroups) if (g.id == id) return &g;
    return nullptr;
}
const Monitor* Layout::findMonitor(const std::string& id) const {
    for (const auto& m : monitors) if (m.id == id) return &m;
    return nullptr;
}
const Monitor* Layout::primaryMonitor() const {
    for (const auto& m : monitors) if (m.primary) return &m;
    return monitors.empty() ? nullptr : &monitors.front();
}

namespace {
void detachFromTabs(Layout& l, const std::string& panelId) {
    for (auto& g : l.tabGroups) {
        auto it = std::remove(g.panelIds.begin(), g.panelIds.end(), panelId);
        g.panelIds.erase(it, g.panelIds.end());
        if (g.activePanelId == panelId)
            g.activePanelId = g.panelIds.empty() ? std::string{} : g.panelIds.front();
    }
}
std::string uniqueId(const Layout& l, std::string base) {
    if (!l.findPanel(base)) return base;
    for (int i = 2;; ++i) {
        std::string cand = base + "-" + std::to_string(i);
        if (!l.findPanel(cand)) return cand;
    }
}
} // namespace

std::string Layout::addPanel(Panel panel, std::string* error) {
    if (panelKindIsSingleton(panel.kind)) {
        for (const auto& p : panels)
            if (p.kind == panel.kind) return p.id; // focus existing instead of duplicating
    }
    if (panel.id.empty()) panel.id = std::string(toString(panel.kind));
    panel.id = uniqueId(*this, panel.id);
    if (panel.title.empty()) panel.title = toString(panel.kind);
    if (!panel.tabGroupId.empty()) {
        TabGroup* g = findTabGroup(panel.tabGroupId);
        if (!g) {
            if (error) *error = "unknown tab group: " + panel.tabGroupId;
            return {};
        }
        panel.area = g->area;
        g->panelIds.push_back(panel.id);
        if (g->activePanelId.empty()) g->activePanelId = panel.id;
    }
    if (panel.area == DockArea::Floating && panel.monitorId.empty() && primaryMonitor())
        panel.monitorId = primaryMonitor()->id;
    panel.sizeFraction = std::clamp(panel.sizeFraction, 0.02, 1.0);
    std::string id = panel.id;
    panels.push_back(std::move(panel));
    if (activePanelId.empty()) activePanelId = id;
    return id;
}

bool Layout::removePanel(const std::string& id, std::string* error) {
    Panel* p = findPanel(id);
    if (!p) { if (error) *error = "unknown panel: " + id; return false; }
    if (p->locked) { if (error) *error = "panel is locked: " + id; return false; }
    detachFromTabs(*this, id);
    panels.erase(std::remove_if(panels.begin(), panels.end(),
                                 [&](const Panel& x) { return x.id == id; }),
                 panels.end());
    if (activePanelId == id)
        activePanelId = panels.empty() ? std::string{} : panels.front().id;
    return true;
}

bool Layout::movePanel(const std::string& id, DockArea area, const std::string& tabGroupId) {
    Panel* p = findPanel(id);
    if (!p || p->locked) return false;
    if (!tabGroupId.empty() && !findTabGroup(tabGroupId)) return false;
    detachFromTabs(*this, id);
    p = findPanel(id); // detach may not invalidate, but stay safe
    p->area = area;
    p->tabGroupId = tabGroupId;
    if (!tabGroupId.empty()) {
        TabGroup* g = findTabGroup(tabGroupId);
        p->area = g->area;
        g->panelIds.push_back(id);
        g->activePanelId = id;
    }
    if (area != DockArea::Floating) p->monitorId.clear();
    p->visible = area != DockArea::Hidden;
    return true;
}

bool Layout::floatPanel(const std::string& id, const std::string& monitorId, Rect rect) {
    Panel* p = findPanel(id);
    const Monitor* m = findMonitor(monitorId);
    if (!p || p->locked || !m) return false;
    detachFromTabs(*this, id);
    p = findPanel(id);
    p->area = DockArea::Floating;
    p->tabGroupId.clear();
    p->monitorId = monitorId;
    p->floatingRect = rect.clampedWithin(m->geometry);
    p->visible = true;
    return true;
}
bool Layout::dockPanel(const std::string& id, DockArea area) {
    if (area == DockArea::Floating) return false;
    return movePanel(id, area, {});
}
bool Layout::setPanelVisible(const std::string& id, bool visible) {
    Panel* p = findPanel(id);
    if (!p) return false;
    p->visible = visible;
    if (!visible && activePanelId == id) {
        activePanelId.clear();
        for (const auto& x : panels)
            if (x.visible && x.area != DockArea::Hidden) { activePanelId = x.id; break; }
    }
    return true;
}
bool Layout::activatePanel(const std::string& id) {
    Panel* p = findPanel(id);
    if (!p) return false;
    p->visible = true;
    if (p->area == DockArea::Hidden) p->area = DockArea::Center;
    activePanelId = id;
    if (!p->tabGroupId.empty())
        if (TabGroup* g = findTabGroup(p->tabGroupId)) g->activePanelId = id;
    return true;
}
bool Layout::reorderTab(const std::string& tabGroupId, const std::string& panelId,
                        std::size_t newIndex) {
    TabGroup* g = findTabGroup(tabGroupId);
    if (!g) return false;
    auto it = std::find(g->panelIds.begin(), g->panelIds.end(), panelId);
    if (it == g->panelIds.end()) return false;
    g->panelIds.erase(it);
    newIndex = std::min(newIndex, g->panelIds.size());
    g->panelIds.insert(g->panelIds.begin() + static_cast<long>(newIndex), panelId);
    return true;
}
bool Layout::resizePanel(const std::string& id, double sizeFraction) {
    Panel* p = findPanel(id);
    if (!p || p->locked || !(sizeFraction > 0.0) || sizeFraction > 1.0) return false;
    p->sizeFraction = sizeFraction;
    // Renormalize siblings in same area (standalone panels only; tab groups share).
    double sum = 0;
    for (const auto& x : panels)
        if (x.area == p->area && x.tabGroupId.empty() && x.visible) sum += x.sizeFraction;
    if (sum > 0)
        for (auto& x : panels)
            if (x.area == p->area && x.tabGroupId.empty() && x.visible)
                x.sizeFraction /= sum;
    return true;
}
bool Layout::assignWindowToMonitor(const std::string& windowId, const std::string& monitorId) {
    const Monitor* m = findMonitor(monitorId);
    if (!m) return false;
    for (auto& w : windows) {
        if (w.id != windowId) continue;
        w.monitorId = monitorId;
        w.rect = w.rect.clampedWithin(m->geometry);
        return true;
    }
    return false;
}
std::vector<const Panel*> Layout::panelsInArea(DockArea area) const {
    std::vector<const Panel*> out;
    for (const auto& p : panels)
        if (p.area == area) out.push_back(&p);
    return out;
}

std::vector<std::string> Layout::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> ids;
    for (const auto& p : panels) {
        if (p.id.empty()) problems.push_back("panel with empty id");
        if (!ids.insert(p.id).second) problems.push_back("duplicate panel id: " + p.id);
        if (!p.tabGroupId.empty()) {
            bool found = false;
            for (const auto& g : tabGroups) if (g.id == p.tabGroupId) found = true;
            if (!found) problems.push_back("panel " + p.id + " references missing tab group " + p.tabGroupId);
        }
        if (p.area == DockArea::Floating && !findMonitor(p.monitorId))
            problems.push_back("floating panel " + p.id + " on unknown monitor");
        if (p.sizeFraction <= 0 || p.sizeFraction > 1)
            problems.push_back("panel " + p.id + " size fraction out of range");
    }
    for (const auto& g : tabGroups) {
        for (const auto& pid : g.panelIds)
            if (!findPanel(pid)) problems.push_back("tab group " + g.id + " references missing panel " + pid);
        if (!g.activePanelId.empty() &&
            std::find(g.panelIds.begin(), g.panelIds.end(), g.activePanelId) == g.panelIds.end())
            problems.push_back("tab group " + g.id + " active panel not in group");
    }
    if (!activePanelId.empty() && !findPanel(activePanelId))
        problems.push_back("active panel does not exist: " + activePanelId);
    int primaries = 0;
    for (const auto& m : monitors) if (m.primary) ++primaries;
    if (!monitors.empty() && primaries != 1)
        problems.push_back("expected exactly one primary monitor, found " + std::to_string(primaries));
    for (const auto& w : windows)
        if (!w.monitorId.empty() && !findMonitor(w.monitorId))
            problems.push_back("window " + w.id + " on unknown monitor " + w.monitorId);
    return problems;
}

std::vector<std::string> Layout::repair() {
    std::vector<std::string> fixes;
    if (monitors.empty()) {
        monitors.push_back(Monitor{"mon-0", "Primary", {0, 0, 1920, 1080}, 1.0, true});
        fixes.push_back("added default primary monitor");
    }
    int primaries = 0;
    for (auto& m : monitors) if (m.primary) ++primaries;
    if (primaries == 0) { monitors.front().primary = true; fixes.push_back("marked first monitor primary"); }
    if (primaries > 1) {
        bool seen = false;
        for (auto& m : monitors) {
            if (m.primary && seen) m.primary = false;
            if (m.primary) seen = true;
        }
        fixes.push_back("demoted extra primary monitors");
    }
    for (auto& m : monitors) {
        m.scaleFactor = std::clamp(m.scaleFactor, 0.5, 4.0);
        if (m.geometry.w < 320) m.geometry.w = 320;
        if (m.geometry.h < 240) m.geometry.h = 240;
    }
    // duplicate panel ids -> rename later ones
    std::set<std::string> seen;
    for (auto& p : panels) {
        if (p.id.empty()) p.id = toString(p.kind);
        if (!seen.insert(p.id).second) {
            std::string old = p.id;
            p.id = uniqueId(*this, p.id);
            seen.insert(p.id);
            fixes.push_back("renamed duplicate panel " + old + " -> " + p.id);
        }
        p.sizeFraction = std::clamp(p.sizeFraction, 0.02, 1.0);
        if (p.minWidth < 80) p.minWidth = 80;
        if (p.minHeight < 60) p.minHeight = 60;
    }
    // tab groups: drop missing refs, dedupe, fix active, sync member area/group
    for (auto& g : tabGroups) {
        std::vector<std::string> clean;
        for (const auto& pid : g.panelIds)
            if (findPanel(pid) && std::find(clean.begin(), clean.end(), pid) == clean.end())
                clean.push_back(pid);
        if (clean.size() != g.panelIds.size()) fixes.push_back("cleaned tab group " + g.id);
        g.panelIds = clean;
        if (std::find(g.panelIds.begin(), g.panelIds.end(), g.activePanelId) == g.panelIds.end())
            g.activePanelId = g.panelIds.empty() ? std::string{} : g.panelIds.front();
        for (const auto& pid : g.panelIds) {
            Panel* p = findPanel(pid);
            p->tabGroupId = g.id;
            if (p->area != DockArea::Floating) p->area = g.area;
        }
    }
    tabGroups.erase(std::remove_if(tabGroups.begin(), tabGroups.end(),
                                    [&](const TabGroup& g) { return g.panelIds.empty(); }),
                    tabGroups.end());
    for (auto& p : panels) {
        if (!p.tabGroupId.empty() && !findTabGroup(p.tabGroupId)) {
            p.tabGroupId.clear();
            fixes.push_back("detached panel " + p.id + " from missing tab group");
        }
        if (p.area == DockArea::Floating) {
            const Monitor* m = findMonitor(p.monitorId);
            if (!m) {
                m = primaryMonitor();
                p.monitorId = m->id;
                fixes.push_back("moved floating panel " + p.id + " to primary monitor");
            }
            Rect clamped = p.floatingRect.clampedWithin(m->geometry);
            if (!(clamped == p.floatingRect)) {
                p.floatingRect = clamped;
                fixes.push_back("clamped floating panel " + p.id + " into monitor");
            }
        }
    }
    for (auto& w : windows) {
        const Monitor* m = findMonitor(w.monitorId);
        if (!m) {
            m = primaryMonitor();
            w.monitorId = m->id;
            fixes.push_back("moved window " + w.id + " to primary monitor");
        }
        if (!w.maximized && !w.fullscreen) w.rect = w.rect.clampedWithin(m->geometry);
    }
    if (activePanelId.empty() || !findPanel(activePanelId)) {
        activePanelId.clear();
        for (const auto& p : panels)
            if (p.visible && p.area != DockArea::Hidden) { activePanelId = p.id; break; }
        if (!activePanelId.empty()) fixes.push_back("active panel reset to " + activePanelId);
    }
    return fixes;
}

// --------------------------------------------------------------- JSON (layout)
namespace {
Value rectJson(const Rect& r) {
    Value::Object o;
    o.emplace_back("x", Value(r.x)); o.emplace_back("y", Value(r.y));
    o.emplace_back("w", Value(r.w)); o.emplace_back("h", Value(r.h));
    return Value(std::move(o));
}
Rect rectFrom(const Value* v, Rect fb) {
    if (!v || !v->isObject()) return fb;
    return {getD(*v, "x", fb.x), getD(*v, "y", fb.y), getD(*v, "w", fb.w), getD(*v, "h", fb.h)};
}
} // namespace

std::string Layout::toJson() const {
    Value::Object o;
    o.emplace_back("id", Value(id));
    o.emplace_back("name", Value(name));
    o.emplace_back("builtIn", Value(builtIn));
    o.emplace_back("activePanelId", Value(activePanelId));
    Value::Array mons;
    for (const auto& m : monitors) {
        Value::Object mo;
        mo.emplace_back("id", Value(m.id)); mo.emplace_back("name", Value(m.name));
        mo.emplace_back("geometry", rectJson(m.geometry));
        mo.emplace_back("scaleFactor", Value(m.scaleFactor));
        mo.emplace_back("primary", Value(m.primary));
        mons.push_back(Value(std::move(mo)));
    }
    o.emplace_back("monitors", Value(std::move(mons)));
    Value::Array wins;
    for (const auto& w : windows) {
        Value::Object wo;
        wo.emplace_back("id", Value(w.id)); wo.emplace_back("monitorId", Value(w.monitorId));
        wo.emplace_back("rect", rectJson(w.rect));
        wo.emplace_back("maximized", Value(w.maximized));
        wo.emplace_back("fullscreen", Value(w.fullscreen));
        wins.push_back(Value(std::move(wo)));
    }
    o.emplace_back("windows", Value(std::move(wins)));
    Value::Array ps;
    for (const auto& p : panels) {
        Value::Object po;
        po.emplace_back("id", Value(p.id));
        po.emplace_back("kind", Value(toString(p.kind)));
        po.emplace_back("title", Value(p.title));
        po.emplace_back("area", Value(toString(p.area)));
        po.emplace_back("tabGroupId", Value(p.tabGroupId));
        po.emplace_back("monitorId", Value(p.monitorId));
        po.emplace_back("floatingRect", rectJson(p.floatingRect));
        po.emplace_back("sizeFraction", Value(p.sizeFraction));
        po.emplace_back("minWidth", Value(p.minWidth));
        po.emplace_back("minHeight", Value(p.minHeight));
        po.emplace_back("visible", Value(p.visible));
        po.emplace_back("pinned", Value(p.pinned));
        po.emplace_back("locked", Value(p.locked));
        ps.push_back(Value(std::move(po)));
    }
    o.emplace_back("panels", Value(std::move(ps)));
    Value::Array gs;
    for (const auto& g : tabGroups) {
        Value::Object go;
        go.emplace_back("id", Value(g.id));
        go.emplace_back("area", Value(toString(g.area)));
        go.emplace_back("panelIds", strArray(g.panelIds));
        go.emplace_back("activePanelId", Value(g.activePanelId));
        gs.push_back(Value(std::move(go)));
    }
    o.emplace_back("tabGroups", Value(std::move(gs)));
    return Value(std::move(o)).dump(true);
}

Layout Layout::fromJson(const std::string& text, std::string* error) {
    auto parsed = lumen::core::json::parse(text);
    Layout l;
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = parsed.ok ? "layout JSON is not an object" : parsed.error;
        return l;
    }
    const Value& o = parsed.value;
    l.id = getS(o, "id");
    l.name = getS(o, "name");
    l.builtIn = getB(o, "builtIn");
    l.activePanelId = getS(o, "activePanelId");
    if (const Value* v = get(o, "monitors"); v && v->isArray())
        for (const auto& e : v->asArray()) {
            if (!e.isObject()) continue;
            Monitor m;
            m.id = getS(e, "id"); m.name = getS(e, "name");
            m.geometry = rectFrom(get(e, "geometry"), m.geometry);
            m.scaleFactor = getD(e, "scaleFactor", 1.0);
            m.primary = getB(e, "primary");
            l.monitors.push_back(std::move(m));
        }
    if (const Value* v = get(o, "windows"); v && v->isArray())
        for (const auto& e : v->asArray()) {
            if (!e.isObject()) continue;
            WindowPlacement w;
            w.id = getS(e, "id"); w.monitorId = getS(e, "monitorId");
            w.rect = rectFrom(get(e, "rect"), w.rect);
            w.maximized = getB(e, "maximized");
            w.fullscreen = getB(e, "fullscreen");
            l.windows.push_back(std::move(w));
        }
    if (const Value* v = get(o, "panels"); v && v->isArray())
        for (const auto& e : v->asArray()) {
            if (!e.isObject()) continue;
            Panel p;
            p.id = getS(e, "id");
            p.kind = panelKindFromString(getS(e, "kind")).value_or(PanelKind::Custom);
            p.title = getS(e, "title");
            p.area = dockAreaFromString(getS(e, "area")).value_or(DockArea::Center);
            p.tabGroupId = getS(e, "tabGroupId");
            p.monitorId = getS(e, "monitorId");
            p.floatingRect = rectFrom(get(e, "floatingRect"), p.floatingRect);
            p.sizeFraction = getD(e, "sizeFraction", 0.25);
            p.minWidth = getD(e, "minWidth", 180);
            p.minHeight = getD(e, "minHeight", 120);
            p.visible = getB(e, "visible", true);
            p.pinned = getB(e, "pinned");
            p.locked = getB(e, "locked");
            l.panels.push_back(std::move(p));
        }
    if (const Value* v = get(o, "tabGroups"); v && v->isArray())
        for (const auto& e : v->asArray()) {
            if (!e.isObject()) continue;
            TabGroup g;
            g.id = getS(e, "id");
            g.area = dockAreaFromString(getS(e, "area")).value_or(DockArea::Center);
            g.panelIds = toStrVec(e, "panelIds");
            g.activePanelId = getS(e, "activePanelId");
            l.tabGroups.push_back(std::move(g));
        }
    l.repair();
    return l;
}

// ------------------------------------------------------------------ presets
std::vector<std::string> presetLayoutIds() {
    return {"programming", "live", "stage-design", "audio-ai", "minimal", "dual-monitor"};
}

namespace {
Panel mkPanel(PanelKind kind, DockArea area, double frac = 0.25, std::string title = {}) {
    Panel p;
    p.kind = kind; p.area = area; p.sizeFraction = frac; p.title = std::move(title);
    return p;
}
Layout baseLayout(const std::string& id, const std::string& name) {
    Layout l;
    l.id = id; l.name = name; l.builtIn = true;
    l.monitors.push_back(Monitor{"mon-0", "Primary", {0, 0, 1920, 1080}, 1.0, true});
    l.windows.push_back(WindowPlacement{"main", "mon-0", {0, 0, 1600, 950}, false, false});
    return l;
}
} // namespace

Layout makePresetLayout(const std::string& presetId) {
    if (presetId == "live") {
        Layout l = baseLayout("live", "Live");
        l.addPanel(mkPanel(PanelKind::Playback, DockArea::Bottom, 0.35, "Playback"));
        l.addPanel(mkPanel(PanelKind::Stage3D, DockArea::Center, 0.65, "Stage 3D"));
        l.addPanel(mkPanel(PanelKind::CueList, DockArea::Right, 0.3, "Cue List"));
        l.addPanel(mkPanel(PanelKind::Groups, DockArea::Left, 0.2, "Groups"));
        l.addPanel(mkPanel(PanelKind::CommandLine, DockArea::Bottom, 0.1, "Command Line"));
        l.activatePanel("playback");
        return l;
    }
    if (presetId == "stage-design") {
        Layout l = baseLayout("stage-design", "Stage Design");
        l.tabGroups.push_back(TabGroup{"stage-tabs", DockArea::Center, {}, {}});
        Panel s3 = mkPanel(PanelKind::Stage3D, DockArea::Center, 0.7, "Stage 3D");
        s3.tabGroupId = "stage-tabs"; l.addPanel(s3);
        Panel s2 = mkPanel(PanelKind::Stage2D, DockArea::Center, 0.7, "Stage 2D Plot");
        s2.tabGroupId = "stage-tabs"; l.addPanel(s2);
        l.addPanel(mkPanel(PanelKind::Inspector, DockArea::Right, 0.3, "Inspector"));
        l.addPanel(mkPanel(PanelKind::FixtureBrowser, DockArea::Left, 0.25, "Fixture Browser"));
        l.addPanel(mkPanel(PanelKind::Patch, DockArea::Bottom, 0.25, "Patch"));
        l.activatePanel("stage-3d");
        return l;
    }
    if (presetId == "audio-ai") {
        Layout l = baseLayout("audio-ai", "Audio + AI Director");
        l.addPanel(mkPanel(PanelKind::Stage3D, DockArea::Center, 0.6, "Stage 3D"));
        l.addPanel(mkPanel(PanelKind::AudioAnalysis, DockArea::Bottom, 0.3, "Audio Analysis"));
        l.addPanel(mkPanel(PanelKind::AiDirector, DockArea::Right, 0.3, "AI Director"));
        l.tabGroups.push_back(TabGroup{"side-tabs", DockArea::Left, {}, {}});
        Panel pb = mkPanel(PanelKind::Playback, DockArea::Left, 0.25, "Playback");
        pb.tabGroupId = "side-tabs"; l.addPanel(pb);
        Panel cp = mkPanel(PanelKind::Copilot, DockArea::Left, 0.25, "Copilot");
        cp.tabGroupId = "side-tabs"; l.addPanel(cp);
        l.activatePanel("ai-director");
        return l;
    }
    if (presetId == "minimal") {
        Layout l = baseLayout("minimal", "Minimal");
        l.addPanel(mkPanel(PanelKind::Stage3D, DockArea::Center, 0.8, "Stage 3D"));
        l.addPanel(mkPanel(PanelKind::Playback, DockArea::Bottom, 0.2, "Playback"));
        l.addPanel(mkPanel(PanelKind::Help, DockArea::Hidden, 0.2, "Help"));
        l.activatePanel("stage-3d");
        return l;
    }
    if (presetId == "dual-monitor") {
        Layout l = baseLayout("dual-monitor", "Dual Monitor");
        l.monitors.push_back(Monitor{"mon-1", "Secondary", {1920, 0, 1920, 1080}, 1.0, false});
        l.windows.push_back(WindowPlacement{"detached-1", "mon-1", {1920, 0, 1600, 950}, false, false});
        l.addPanel(mkPanel(PanelKind::Programmer, DockArea::Right, 0.3, "Programmer"));
        l.addPanel(mkPanel(PanelKind::FixtureGrid, DockArea::Center, 0.7, "Fixture Grid"));
        Panel stage = mkPanel(PanelKind::Stage3D, DockArea::Floating, 0.5, "Stage 3D (monitor 2)");
        stage.monitorId = "mon-1";
        stage.floatingRect = {1960, 60, 1500, 860};
        l.addPanel(stage);
        Panel out = mkPanel(PanelKind::OutputMonitor, DockArea::Floating, 0.3, "Output Monitor");
        out.monitorId = "mon-1";
        out.floatingRect = {1960, 940, 900, 120};
        l.addPanel(out);
        l.addPanel(mkPanel(PanelKind::Playback, DockArea::Bottom, 0.25, "Playback"));
        l.activatePanel("programmer");
        return l;
    }
    // programming (default)
    Layout l = baseLayout("programming", "Programming");
    l.addPanel(mkPanel(PanelKind::FixtureGrid, DockArea::Center, 0.55, "Fixture Grid"));
    l.addPanel(mkPanel(PanelKind::Programmer, DockArea::Right, 0.3, "Programmer"));
    l.tabGroups.push_back(TabGroup{"left-tabs", DockArea::Left, {}, {}});
    Panel gr = mkPanel(PanelKind::Groups, DockArea::Left, 0.22, "Groups");
    gr.tabGroupId = "left-tabs"; l.addPanel(gr);
    Panel pr = mkPanel(PanelKind::Presets, DockArea::Left, 0.22, "Presets");
    pr.tabGroupId = "left-tabs"; l.addPanel(pr);
    Panel fx = mkPanel(PanelKind::Effects, DockArea::Left, 0.22, "Effects");
    fx.tabGroupId = "left-tabs"; l.addPanel(fx);
    l.addPanel(mkPanel(PanelKind::Stage3D, DockArea::Top, 0.35, "Stage 3D"));
    l.addPanel(mkPanel(PanelKind::CommandLine, DockArea::Bottom, 0.12, "Command Line"));
    l.activatePanel("programmer");
    return l;
}

// -------------------------------------------------------------- LayoutStore
LayoutStore::LayoutStore() {
    for (const auto& id : presetLayoutIds()) layouts.push_back(makePresetLayout(id));
    activeLayoutId = "programming";
}
Layout* LayoutStore::find(const std::string& id) {
    for (auto& l : layouts) if (l.id == id) return &l;
    return nullptr;
}
const Layout* LayoutStore::find(const std::string& id) const {
    for (const auto& l : layouts) if (l.id == id) return &l;
    return nullptr;
}
Layout* LayoutStore::active() { return find(activeLayoutId); }

bool LayoutStore::save(Layout layout, std::string* error) {
    if (layout.id.empty()) {
        // derive slug from name
        std::string slug;
        for (char c : lower(layout.name))
            slug += (std::isalnum(static_cast<unsigned char>(c)) ? c : '-');
        while (!slug.empty() && slug.back() == '-') slug.pop_back();
        layout.id = slug.empty() ? "custom-layout" : slug;
    }
    if (layout.name.empty()) layout.name = layout.id;
    Layout* existing = find(layout.id);
    if (existing && existing->builtIn) {
        if (error) *error = "built-in layout is read-only; duplicate it first: " + layout.id;
        return false;
    }
    layout.builtIn = false;
    layout.repair();
    if (existing) *existing = std::move(layout);
    else layouts.push_back(std::move(layout));
    return true;
}
bool LayoutStore::activate(const std::string& id) {
    if (!find(id)) return false;
    activeLayoutId = id;
    return true;
}
bool LayoutStore::remove(const std::string& id, std::string* error) {
    Layout* l = find(id);
    if (!l) { if (error) *error = "unknown layout: " + id; return false; }
    if (l->builtIn) { if (error) *error = "built-in layouts cannot be deleted"; return false; }
    if (id == activeLayoutId) { if (error) *error = "cannot delete the active layout"; return false; }
    layouts.erase(std::remove_if(layouts.begin(), layouts.end(),
                                  [&](const Layout& x) { return x.id == id; }),
                  layouts.end());
    return true;
}
std::string LayoutStore::duplicate(const std::string& id, const std::string& newName,
                                   std::string* error) {
    const Layout* src = find(id);
    if (!src) { if (error) *error = "unknown layout: " + id; return {}; }
    Layout copy = *src;
    copy.builtIn = false;
    copy.name = newName.empty() ? src->name + " Copy" : newName;
    copy.id.clear();
    if (!save(copy, error)) return {};
    // save() derived the id from name; find it (last matching name)
    for (auto it = layouts.rbegin(); it != layouts.rend(); ++it)
        if (it->name == copy.name && !it->builtIn) return it->id;
    return {};
}
bool LayoutStore::rename(const std::string& id, const std::string& newName) {
    Layout* l = find(id);
    if (!l || l->builtIn || trim(newName).empty()) return false;
    l->name = newName;
    return true;
}
std::string LayoutStore::exportJson(const std::string& id) const {
    const Layout* l = find(id);
    return l ? l->toJson() : std::string{};
}
bool LayoutStore::importJson(const std::string& text, std::string* error) {
    std::string err;
    Layout l = Layout::fromJson(text, &err);
    if (!err.empty()) { if (error) *error = err; return false; }
    if (l.id.empty() && l.name.empty()) {
        if (error) *error = "imported layout has no id or name";
        return false;
    }
    l.builtIn = false;
    if (find(l.id)) { // collision: keep both, suffix the import
        std::string base = l.id;
        for (int i = 2;; ++i) {
            l.id = base + "-" + std::to_string(i);
            if (!find(l.id)) break;
        }
        l.name += " (imported)";
    }
    return save(std::move(l), error);
}
std::string LayoutStore::toJson() const {
    Value::Object o;
    o.emplace_back("activeLayoutId", Value(activeLayoutId));
    Value::Array arr;
    for (const auto& l : layouts) {
        auto parsed = lumen::core::json::parse(l.toJson());
        arr.push_back(parsed.value);
    }
    o.emplace_back("layouts", Value(std::move(arr)));
    return Value(std::move(o)).dump(true);
}
LayoutStore LayoutStore::fromJson(const std::string& text, std::string* error) {
    auto parsed = lumen::core::json::parse(text);
    LayoutStore store;
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = parsed.ok ? "layout store JSON is not an object" : parsed.error;
        return store;
    }
    const Value& o = parsed.value;
    if (const Value* v = get(o, "layouts"); v && v->isArray() && !v->asArray().empty()) {
        store.layouts.clear();
        for (const auto& e : v->asArray()) {
            if (!e.isObject()) continue;
            Layout l = Layout::fromJson(e.dump());
            if (!l.id.empty()) store.layouts.push_back(std::move(l));
        }
        // Re-seed any missing built-in presets so upgrades gain new presets.
        for (const auto& pid : presetLayoutIds())
            if (!store.find(pid)) store.layouts.push_back(makePresetLayout(pid));
    }
    store.activeLayoutId = getS(o, "activeLayoutId", "programming");
    if (!store.find(store.activeLayoutId)) store.activeLayoutId = "programming";
    return store;
}

} // namespace lumen::workspace
