// S02.91 shelldata implementation (model only, demo, deterministic).
#include "lumen/shelldata/shelldata.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::shelldata {
namespace {

constexpr std::size_t kHistoryCap = 64;

std::string lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return true;
    return lower(hay).find(lower(needle)) != std::string::npos;
}
bool noControl(std::string_view s) {
    for (unsigned char c : s) if (c < 0x20 || c == 0x7f) return false;
    return true;
}
bool slugOk(std::string_view s, std::size_t maxLen, bool underscore) {
    if (s.empty() || s.size() > maxLen) return false;
    auto alnum = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    if (!alnum(s.front())) return false;
    for (char c : s) {
        if (alnum(c) || c == '-') continue;
        if (underscore && c == '_') continue;
        return false;
    }
    return true;
}

std::string escapeField(std::string_view s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '%': out += "%25"; break;
            case '|': out += "%7C"; break;
            case ',': out += "%2C"; break;
            case '\n': out += "%0A"; break;
            case '\r': out += "%0D"; break;
            default: out += c;
        }
    }
    return out;
}
std::optional<std::string> unescapeField(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { out += s[i]; continue; }
        if (i + 2 >= s.size()) return std::nullopt;
        auto hex = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        const int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
        if (hi < 0 || lo < 0) return std::nullopt;
        out += static_cast<char>(hi * 16 + lo);
        i += 2;
    }
    return out;
}
std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = s.find(sep, start);
        if (pos == std::string_view::npos) { parts.push_back(s.substr(start)); break; }
        parts.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}
std::optional<std::vector<std::string>> parseList(std::string_view s) {
    std::vector<std::string> out;
    if (s == "-") return out;
    if (s.empty()) return std::nullopt;
    for (std::string_view item : split(s, ',')) {
        auto v = unescapeField(item);
        if (!v || v->empty()) return std::nullopt;
        out.push_back(*v);
    }
    return out;
}
std::string joinList(const std::vector<std::string>& items) {
    if (items.empty()) return "-";
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i) out += ',';
        out += escapeField(items[i]);
    }
    return out;
}
std::optional<long long> parseInt(std::string_view s) {
    if (s.empty()) return std::nullopt;
    long long v = 0;
    bool neg = false;
    std::size_t i = 0;
    if (s[0] == '-') { neg = true; i = 1; if (s.size() == 1) return std::nullopt; }
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return std::nullopt;
        v = v * 10 + (s[i] - '0');
        if (v > 100000000LL) return std::nullopt;
    }
    return neg ? -v : v;
}
std::uint32_t fnv1a(std::string_view s) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : s) { h ^= c; h *= 16777619u; }
    return h;
}
std::string csvCell(const std::string& s) {
    if (s.find_first_of(",\"\n") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) { if (c == '"') out += "\"\""; else out += c; }
    return out + '"';
}
std::string mdCell(const std::string& s) {
    std::string out;
    for (char c : s) { if (c == '|') out += "\\|"; else out += c; }
    return out;
}

} // namespace

std::string kindName(Kind kind) {
    switch (kind) {
        case Kind::Workspace: return "workspace";
        case Kind::Layout: return "layout";
        case Kind::Theme: return "theme";
    }
    return "workspace";
}
std::optional<Kind> parseKind(std::string_view text) {
    const std::string t = lower(text);
    if (t == "workspace") return Kind::Workspace;
    if (t == "layout") return Kind::Layout;
    if (t == "theme") return Kind::Theme;
    return std::nullopt;
}
bool validColor(std::string_view text) {
    if (text.size() != 7 || text[0] != '#') return false;
    for (std::size_t i = 1; i < text.size(); ++i)
        if (!std::isxdigit(static_cast<unsigned char>(text[i]))) return false;
    return true;
}
bool validPreset(const Preset& p) {
    if (!slugOk(p.id, 64, true)) return false;
    if (p.name.empty() || p.name.size() > 80 || !noControl(p.name)) return false;
    if (p.group.empty() || p.group.size() > 48 || !noControl(p.group)) return false;
    if (p.description.size() > 240 || !noControl(p.description)) return false;
    if (p.tags.size() > 16) return false;
    std::set<std::string> seenTags;
    for (const std::string& t : p.tags) {
        if (!slugOk(t, 32, false)) return false;
        if (!seenTags.insert(t).second) return false;
    }
    if (p.panels.size() > 64) return false;
    if (p.kind == Kind::Theme && !p.panels.empty()) return false;
    if (p.kind != Kind::Theme && p.panels.empty()) return false;
    std::set<std::string> seenPanels;
    for (const std::string& panel : p.panels) {
        if (!slugOk(panel, 64, true)) return false;
        if (!seenPanels.insert(panel).second) return false;
    }
    if (p.columns < 1 || p.columns > 12) return false;
    if (p.rows < 1 || p.rows > 8) return false;
    if (p.monitors < 1 || p.monitors > 8) return false;
    if (!std::isfinite(p.scale) || p.scale < 0.5 || p.scale > 3.0) return false;
    if (std::abs(p.scale * 1000.0 - std::round(p.scale * 1000.0)) > 1e-9) return false;
    if (!validColor(p.accent) || !validColor(p.background)) return false;
    if (p.radius < 0 || p.radius > 16) return false;
    if (p.fontSize < 9 || p.fontSize > 24) return false;
    if (p.updatedDay < 0 || p.updatedDay > 100000) return false;
    if (p.usageCount < 0 || p.usageCount > 1000000) return false;
    return true;
}

std::vector<Preset> builtinTemplates() {
    auto base = [](const char* id, const char* name, const char* group, Kind kind,
                   std::vector<std::string> tags, std::vector<std::string> panels) {
        Preset p;
        p.id = id; p.name = name; p.group = group; p.kind = kind;
        p.tags = std::move(tags); p.panels = std::move(panels);
        p.isTemplate = true; p.builtin = true;
        return p;
    };
    std::vector<Preset> out;
    Preset wsLive = base("ws-live", "Live Workspace", "Workspaces", Kind::Workspace,
                         {"live", "playback"}, {"playback", "masters", "cue-list", "monitor"});
    wsLive.columns = 3; wsLive.rows = 2; wsLive.description = "Playback-first live workspace";
    out.push_back(wsLive);
    Preset wsProg = base("ws-programmer", "Programmer Workspace", "Workspaces", Kind::Workspace,
                         {"programmer", "patch"}, {"patch", "programmer", "fixture-grid", "stage-3d"});
    wsProg.columns = 2; wsProg.rows = 2; wsProg.description = "Patch and programmer workspace";
    out.push_back(wsProg);
    Preset single = base("layout-single", "Single Monitor Layout", "Layouts", Kind::Layout,
                         {"single", "laptop"}, {"main", "inspector"});
    single.columns = 2; single.rows = 1; single.monitors = 1;
    out.push_back(single);
    Preset dual = base("layout-dual", "Dual Monitor Layout", "Layouts", Kind::Layout,
                       {"dual", "booth"}, {"main", "stage-3d", "cue-list", "inspector"});
    dual.columns = 2; dual.rows = 2; dual.monitors = 2;
    out.push_back(dual);
    Preset photon = base("theme-photon", "Photon Dark", "Themes", Kind::Theme,
                         {"photon", "dark"}, {});
    photon.favorite = true; photon.description = "Graphite shell, cyan prism accent, sharp 4px";
    out.push_back(photon);
    Preset contrast = base("theme-contrast", "Photon Contrast", "Themes", Kind::Theme,
                           {"photon", "contrast", "a11y"}, {});
    contrast.background = "#0d0d0d"; contrast.fontSize = 15;
    contrast.description = "High-contrast Photon variant for bright booths";
    out.push_back(contrast);
    Preset light = base("theme-light", "Photon Light", "Themes", Kind::Theme,
                        {"photon", "light"}, {});
    light.background = "#f4f5f7"; light.accent = "#0891b2";
    light.description = "Light Photon variant for daylight setup";
    out.push_back(light);
    return out;
}

// ---- registry internals -------------------------------------------------
void Registry::pushHistory() {
    undo_.push_back(presets_);
    if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin());
    redo_.clear();
}
std::optional<std::size_t> Registry::indexOf(std::string_view id) const {
    for (std::size_t i = 0; i < presets_.size(); ++i)
        if (presets_[i].id == id) return i;
    return std::nullopt;
}
Preset* Registry::findMut(std::string_view id) {
    auto i = indexOf(id);
    return i ? &presets_[*i] : nullptr;
}
const Preset* Registry::find(std::string_view id) const {
    auto i = indexOf(id);
    return i ? &presets_[*i] : nullptr;
}
std::vector<std::string> Registry::ids() const {
    std::vector<std::string> out;
    for (const Preset& p : presets_) out.push_back(p.id);
    return out;
}
bool Registry::add(Preset preset) {
    if (!validPreset(preset) || indexOf(preset.id)) return false;
    pushHistory();
    presets_.push_back(std::move(preset));
    return true;
}
bool Registry::remove(std::string_view id) {
    auto i = indexOf(id);
    if (!i || presets_[*i].locked) return false;
    pushHistory();
    presets_.erase(presets_.begin() + static_cast<std::ptrdiff_t>(*i));
    return true;
}
bool Registry::rename(std::string_view id, std::string name) {
    Preset* p = findMut(id);
    if (!p || p->locked) return false;
    Preset copy = *p; copy.name = std::move(name);
    if (!validPreset(copy)) return false;
    pushHistory();
    p->name = std::move(copy.name);
    return true;
}
bool Registry::duplicate(std::string_view id, std::string newId) {
    const Preset* src = find(id);
    if (!src || indexOf(newId)) return false;
    Preset copy = *src;
    copy.id = std::move(newId);
    copy.builtin = false;
    copy.locked = false;
    copy.usageCount = 0;
    if (!validPreset(copy)) return false;
    pushHistory();
    presets_.push_back(std::move(copy));
    return true;
}
bool Registry::move(std::string_view id, std::size_t newIndex) {
    auto i = indexOf(id);
    if (!i || newIndex >= presets_.size()) return false;
    if (*i == newIndex) return true;
    pushHistory();
    Preset p = presets_[*i];
    presets_.erase(presets_.begin() + static_cast<std::ptrdiff_t>(*i));
    presets_.insert(presets_.begin() + static_cast<std::ptrdiff_t>(newIndex), std::move(p));
    return true;
}

bool Registry::commitEdit(std::size_t index, Preset copy) {
    if (index >= presets_.size() || presets_[index].locked) return false;
    if (copy.id != presets_[index].id || !validPreset(copy)) return false;
    pushHistory();
    presets_[index] = std::move(copy);
    return true;
}
bool Registry::setFavorite(std::string_view id, bool value) {
    auto i = indexOf(id); if (!i) return false;
    Preset c = presets_[*i]; c.favorite = value;
    return commitEdit(*i, std::move(c));
}
bool Registry::setLocked(std::string_view id, bool value) {
    auto i = indexOf(id); if (!i) return false;
    if (!value) { // unlocking a locked preset must always be possible
        pushHistory();
        presets_[*i].locked = false;
        return true;
    }
    Preset c = presets_[*i]; c.locked = true;
    return commitEdit(*i, std::move(c));
}
bool Registry::setTemplate(std::string_view id, bool value) {
    auto i = indexOf(id); if (!i) return false;
    Preset c = presets_[*i]; c.isTemplate = value;
    return commitEdit(*i, std::move(c));
}
bool Registry::setGroup(std::string_view id, std::string group) {
    auto i = indexOf(id); if (!i) return false;
    Preset c = presets_[*i]; c.group = std::move(group);
    return commitEdit(*i, std::move(c));
}
bool Registry::setTags(std::string_view id, std::vector<std::string> tags) {
    auto i = indexOf(id); if (!i) return false;
    Preset c = presets_[*i]; c.tags = std::move(tags);
    return commitEdit(*i, std::move(c));
}
bool Registry::addTag(std::string_view id, std::string tag) {
    auto i = indexOf(id); if (!i) return false;
    if (std::find(presets_[*i].tags.begin(), presets_[*i].tags.end(), tag) !=
        presets_[*i].tags.end())
        return false;
    Preset c = presets_[*i]; c.tags.push_back(std::move(tag));
    return commitEdit(*i, std::move(c));
}
bool Registry::removeTag(std::string_view id, std::string_view tag) {
    auto i = indexOf(id); if (!i) return false;
    Preset c = presets_[*i];
    auto it = std::find(c.tags.begin(), c.tags.end(), std::string(tag));
    if (it == c.tags.end()) return false;
    c.tags.erase(it);
    return commitEdit(*i, std::move(c));
}
bool Registry::setScale(std::string_view id, double scale) {
    auto i = indexOf(id); if (!i) return false;
    Preset c = presets_[*i]; c.scale = scale;
    return commitEdit(*i, std::move(c));
}
bool Registry::setAccent(std::string_view id, std::string accent) {
    auto i = indexOf(id); if (!i) return false;
    Preset c = presets_[*i]; c.accent = std::move(accent);
    return commitEdit(*i, std::move(c));
}
bool Registry::setPanels(std::string_view id, std::vector<std::string> panels) {
    auto i = indexOf(id); if (!i) return false;
    Preset c = presets_[*i]; c.panels = std::move(panels);
    return commitEdit(*i, std::move(c));
}
bool Registry::movePanel(std::string_view id, std::size_t from, std::size_t to) {
    auto i = indexOf(id); if (!i) return false;
    Preset c = presets_[*i];
    if (from >= c.panels.size() || to >= c.panels.size()) return false;
    if (from == to) return !c.locked;
    std::string panel = c.panels[from];
    c.panels.erase(c.panels.begin() + static_cast<std::ptrdiff_t>(from));
    c.panels.insert(c.panels.begin() + static_cast<std::ptrdiff_t>(to), std::move(panel));
    return commitEdit(*i, std::move(c));
}
bool Registry::recordUse(std::string_view id, int day) {
    auto i = indexOf(id); if (!i) return false;
    Preset c = presets_[*i];
    c.usageCount += 1;
    c.updatedDay = day;
    return commitEdit(*i, std::move(c));
}

// ---- templates ----------------------------------------------------------
int Registry::loadTemplates() {
    int added = 0;
    std::vector<Preset> before = presets_;
    for (Preset& p : builtinTemplates()) {
        if (indexOf(p.id) || !validPreset(p)) continue;
        presets_.push_back(std::move(p));
        ++added;
    }
    if (added > 0) {
        undo_.push_back(std::move(before));
        if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin());
        redo_.clear();
    }
    return added;
}
bool Registry::instantiateTemplate(std::string_view templateId, std::string newId,
                                   std::string name, int day) {
    const Preset* src = find(templateId);
    if (!src || !src->isTemplate || indexOf(newId)) return false;
    Preset copy = *src;
    copy.id = std::move(newId);
    copy.name = std::move(name);
    copy.isTemplate = false;
    copy.builtin = false;
    copy.locked = false;
    copy.usageCount = 0;
    copy.updatedDay = day;
    if (!validPreset(copy)) return false;
    pushHistory();
    presets_.push_back(std::move(copy));
    return true;
}

// ---- search / filter / sort ---------------------------------------------
std::vector<std::string> Registry::search(const Filter& f) const {
    std::vector<const Preset*> hits;
    for (const Preset& p : presets_) {
        if (f.kind && p.kind != *f.kind) continue;
        if (f.favoritesOnly && !p.favorite) continue;
        if (f.templatesOnly && !p.isTemplate) continue;
        if (f.builtinOnly && !p.builtin) continue;
        if (static_cast<int>(p.panels.size()) < f.minPanels) continue;
        if (p.monitors < f.minMonitors) continue;
        if (!f.group.empty() && lower(p.group) != lower(f.group)) continue;
        if (!f.tag.empty()) {
            bool ok = false;
            for (const std::string& t : p.tags) if (lower(t) == lower(f.tag)) ok = true;
            if (!ok) continue;
        }
        if (!f.query.empty()) {
            bool ok = containsCi(p.id, f.query) || containsCi(p.name, f.query) ||
                      containsCi(p.group, f.query) || containsCi(p.description, f.query) ||
                      containsCi(p.accent, f.query) || containsCi(p.background, f.query) ||
                      containsCi(kindName(p.kind), f.query);
            if (!ok)
                for (const std::string& t : p.tags) if (containsCi(t, f.query)) ok = true;
            if (!ok)
                for (const std::string& panel : p.panels)
                    if (containsCi(panel, f.query)) ok = true;
            if (!ok) continue;
        }
        hits.push_back(&p);
    }
    if (f.sort != SortKey::Registry) {
        std::stable_sort(hits.begin(), hits.end(), [&f](const Preset* a, const Preset* b) {
            int cmp = 0;
            switch (f.sort) {
                case SortKey::Name: {
                    const std::string la = lower(a->name), lb = lower(b->name);
                    cmp = la < lb ? -1 : (la > lb ? 1 : 0);
                    break;
                }
                case SortKey::Kind:
                    cmp = static_cast<int>(a->kind) - static_cast<int>(b->kind);
                    if (cmp == 0) {
                        const std::string la = lower(a->name), lb = lower(b->name);
                        cmp = la < lb ? -1 : (la > lb ? 1 : 0);
                    }
                    break;
                case SortKey::Updated: cmp = a->updatedDay - b->updatedDay; break;
                case SortKey::Usage: cmp = a->usageCount - b->usageCount; break;
                case SortKey::Panels:
                    cmp = static_cast<int>(a->panels.size()) -
                          static_cast<int>(b->panels.size());
                    break;
                case SortKey::Registry: break;
            }
            if (cmp != 0) return f.ascending ? cmp < 0 : cmp > 0;
            return a->id < b->id; // deterministic tie-break, always ascending
        });
    } else if (!f.ascending) {
        std::reverse(hits.begin(), hits.end());
    }
    std::vector<std::string> out;
    for (const Preset* p : hits) out.push_back(p->id);
    return out;
}
std::vector<std::pair<std::string, int>> Registry::groups() const {
    std::map<std::string, int> counts;
    for (const Preset& p : presets_) counts[p.group] += 1;
    return {counts.begin(), counts.end()};
}
std::vector<std::pair<std::string, int>> Registry::tags() const {
    std::map<std::string, int> counts;
    for (const Preset& p : presets_)
        for (const std::string& t : p.tags) counts[t] += 1;
    return {counts.begin(), counts.end()};
}
Stats Registry::stats() const {
    Stats s;
    s.total = presets_.size();
    double scaleSum = 0.0;
    int bestUsage = -1;
    for (const Preset& p : presets_) {
        if (p.kind == Kind::Workspace) ++s.workspaces;
        if (p.kind == Kind::Layout) ++s.layouts;
        if (p.kind == Kind::Theme) ++s.themes;
        if (p.favorite) ++s.favorites;
        if (p.isTemplate) ++s.templates;
        s.totalPanels += p.panels.size();
        scaleSum += p.scale;
        if (p.usageCount > bestUsage) { bestUsage = p.usageCount; s.mostUsedId = p.id; }
    }
    if (s.total) s.averageScale = scaleSum / static_cast<double>(s.total);
    return s;
}

// ---- batch ---------------------------------------------------------------
namespace {
template <typename F>
BatchResult batchOver(std::vector<Preset>& all, const std::vector<std::string>& ids, F&& fn,
                      bool deletable) {
    BatchResult r;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue; // duplicate ids count once
        auto it = std::find_if(all.begin(), all.end(),
                               [&id](const Preset& p) { return p.id == id; });
        if (it == all.end()) { ++r.missing; continue; }
        if (it->locked) { ++r.skippedLocked; continue; }
        if (deletable) {
            all.erase(it);
            ++r.changed;
            continue;
        }
        Preset copy = *it;
        if (!fn(copy)) continue; // no-op (e.g. tag already present)
        if (!validPreset(copy)) continue;
        *it = std::move(copy);
        ++r.changed;
    }
    return r;
}
} // namespace

BatchResult Registry::batchSetFavorite(const std::vector<std::string>& ids, bool value) {
    std::vector<Preset> before = presets_;
    BatchResult r = batchOver(presets_, ids,
        [value](Preset& p) { if (p.favorite == value) return false; p.favorite = value; return true; },
        false);
    if (r.changed) { undo_.push_back(std::move(before)); if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin()); redo_.clear(); }
    return r;
}
BatchResult Registry::batchAddTag(const std::vector<std::string>& ids, std::string tag) {
    std::vector<Preset> before = presets_;
    BatchResult r = batchOver(presets_, ids,
        [&tag](Preset& p) {
            if (std::find(p.tags.begin(), p.tags.end(), tag) != p.tags.end()) return false;
            p.tags.push_back(tag);
            return true;
        }, false);
    if (r.changed) { undo_.push_back(std::move(before)); if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin()); redo_.clear(); }
    return r;
}
BatchResult Registry::batchRemoveTag(const std::vector<std::string>& ids, std::string_view tag) {
    std::vector<Preset> before = presets_;
    const std::string t(tag);
    BatchResult r = batchOver(presets_, ids,
        [&t](Preset& p) {
            auto it = std::find(p.tags.begin(), p.tags.end(), t);
            if (it == p.tags.end()) return false;
            p.tags.erase(it);
            return true;
        }, false);
    if (r.changed) { undo_.push_back(std::move(before)); if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin()); redo_.clear(); }
    return r;
}
BatchResult Registry::batchMoveGroup(const std::vector<std::string>& ids, std::string group) {
    std::vector<Preset> before = presets_;
    BatchResult r = batchOver(presets_, ids,
        [&group](Preset& p) { if (p.group == group) return false; p.group = group; return true; },
        false);
    if (r.changed) { undo_.push_back(std::move(before)); if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin()); redo_.clear(); }
    return r;
}
BatchResult Registry::batchPrefixName(const std::vector<std::string>& ids, std::string_view prefix) {
    std::vector<Preset> before = presets_;
    const std::string pre(prefix);
    BatchResult r = batchOver(presets_, ids,
        [&pre](Preset& p) { p.name = pre + p.name; return true; }, false);
    if (r.changed) { undo_.push_back(std::move(before)); if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin()); redo_.clear(); }
    return r;
}
BatchResult Registry::batchDelete(const std::vector<std::string>& ids) {
    std::vector<Preset> before = presets_;
    BatchResult r = batchOver(presets_, ids, [](Preset&) { return true; }, true);
    if (r.changed) { undo_.push_back(std::move(before)); if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin()); redo_.clear(); }
    return r;
}

// ---- print / report ------------------------------------------------------
std::string Registry::report(ReportFormat format, const Filter& filter) const {
    const std::vector<std::string> order = search(filter);
    std::string out;
    char buf[256];
    if (format == ReportFormat::Csv) {
        out += "id,name,kind,group,panels,monitors,scale,accent,background,radius,"
               "font_size,favorite,template,builtin,updated_day,usage_count,tags\n";
        for (const std::string& id : order) {
            const Preset& p = *find(id);
            std::snprintf(buf, sizeof(buf), "%.3f", p.scale);
            std::string tags;
            for (std::size_t i = 0; i < p.tags.size(); ++i) {
                if (i) tags += ';';
                tags += p.tags[i];
            }
            out += csvCell(p.id) + ',' + csvCell(p.name) + ',' + kindName(p.kind) + ',' +
                   csvCell(p.group) + ',' + std::to_string(p.panels.size()) + ',' +
                   std::to_string(p.monitors) + ',' + buf + ',' + p.accent + ',' +
                   p.background + ',' + std::to_string(p.radius) + ',' +
                   std::to_string(p.fontSize) + ',' + (p.favorite ? "1" : "0") + ',' +
                   (p.isTemplate ? "1" : "0") + ',' + (p.builtin ? "1" : "0") + ',' +
                   std::to_string(p.updatedDay) + ',' + std::to_string(p.usageCount) + ',' +
                   csvCell(tags) + '\n';
        }
        return out;
    }
    if (format == ReportFormat::Markdown) {
        out += "| ID | Name | Kind | Group | Panels | Monitors | Scale | Accent |\n";
        out += "| --- | --- | --- | --- | ---: | ---: | ---: | --- |\n";
        for (const std::string& id : order) {
            const Preset& p = *find(id);
            std::snprintf(buf, sizeof(buf), "%.3f", p.scale);
            out += "| " + mdCell(p.id) + " | " + mdCell(p.name) + " | " + kindName(p.kind) +
                   " | " + mdCell(p.group) + " | " + std::to_string(p.panels.size()) +
                   " | " + std::to_string(p.monitors) + " | " + buf + " | " + p.accent + " |\n";
        }
        return out;
    }
    const Stats s = stats();
    std::snprintf(buf, sizeof(buf),
                  "Shell presets: %zu (workspace %zu, layout %zu, theme %zu, "
                  "favorites %zu, templates %zu)\n",
                  s.total, s.workspaces, s.layouts, s.themes, s.favorites, s.templates);
    out += buf;
    for (const std::string& id : order) {
        const Preset& p = *find(id);
        std::snprintf(buf, sizeof(buf), "panels=%zu monitors=%d scale=%.3f accent=%s%s%s",
                      p.panels.size(), p.monitors, p.scale, p.accent.c_str(),
                      p.favorite ? " favorite" : "", p.isTemplate ? " template" : "");
        out += "- " + p.id + " \"" + p.name + "\" [" + kindName(p.kind) + "/" + p.group +
               "] " + buf + "\n";
    }
    return out;
}

// ---- codec / import / export ---------------------------------------------
std::string Registry::encodePresets(const std::vector<Preset>& presets) {
    std::string out = "LUMEN-SHELLDATA 1\ncount=" + std::to_string(presets.size()) + "\n";
    for (const Preset& p : presets) {
        out += "preset|" + escapeField(p.id) + '|' + escapeField(p.name) + '|' +
               escapeField(p.group) + '|' + kindName(p.kind) + '|' +
               (p.favorite ? "1" : "0") + '|' + (p.locked ? "1" : "0") + '|' +
               (p.isTemplate ? "1" : "0") + '|' + (p.builtin ? "1" : "0") + '|' +
               std::to_string(p.columns) + '|' + std::to_string(p.rows) + '|' +
               std::to_string(p.monitors) + '|' +
               std::to_string(static_cast<long long>(std::llround(p.scale * 1000.0))) + '|' +
               p.accent + '|' + p.background + '|' + std::to_string(p.radius) + '|' +
               std::to_string(p.fontSize) + '|' + std::to_string(p.updatedDay) + '|' +
               std::to_string(p.usageCount) + '|' + joinList(p.tags) + '|' +
               joinList(p.panels) + '|' + escapeField(p.description) + "\n";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "checksum=%08x\n", fnv1a(out));
    out += buf;
    return out;
}
std::string Registry::encode() const { return encodePresets(presets_); }
std::string Registry::exportText(const std::vector<std::string>& ids) const {
    if (ids.empty()) return encode();
    std::vector<Preset> subset;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue;
        if (const Preset* p = find(id)) subset.push_back(*p);
    }
    return encodePresets(subset);
}

std::optional<std::vector<Preset>> Registry::parseProfile(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t pos = text.find('\n', start);
        if (pos == std::string_view::npos) { lines.push_back(text.substr(start)); break; }
        lines.push_back(text.substr(start, pos - start));
        start = pos + 1;
    }
    if (lines.size() < 3) return std::nullopt;
    if (lines[0] != "LUMEN-SHELLDATA 1") return std::nullopt;
    if (lines[1].substr(0, 6) != "count=") return std::nullopt;
    auto count = parseInt(lines[1].substr(6));
    if (!count || *count < 0 || *count > 100000) return std::nullopt;
    if (lines.size() != static_cast<std::size_t>(*count) + 3) return std::nullopt;
    const std::string_view last = lines.back();
    if (last.substr(0, 9) != "checksum=" || last.size() != 17) return std::nullopt;
    std::uint32_t expected = 0;
    for (std::size_t i = 9; i < last.size(); ++i) {
        const char c = last[i];
        int v = -1;
        if (c >= '0' && c <= '9') v = c - '0';
        if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        if (v < 0) return std::nullopt;
        expected = expected * 16 + static_cast<std::uint32_t>(v);
    }
    const std::size_t bodyLen = text.size() - (last.size() + 1);
    if (fnv1a(text.substr(0, bodyLen)) != expected) return std::nullopt;

    std::vector<Preset> out;
    std::set<std::string> seenIds;
    for (long long n = 0; n < *count; ++n) {
        const auto f = split(lines[static_cast<std::size_t>(n) + 2], '|');
        if (f.size() != 22 || f[0] != "preset") return std::nullopt;
        Preset p;
        auto id = unescapeField(f[1]), name = unescapeField(f[2]),
             group = unescapeField(f[3]), desc = unescapeField(f[21]);
        auto kind = parseKind(f[4]);
        if (!id || !name || !group || !desc || !kind) return std::nullopt;
        p.id = *id; p.name = *name; p.group = *group; p.description = *desc; p.kind = *kind;
        auto flag = [](std::string_view s) -> std::optional<bool> {
            if (s == "0") return false;
            if (s == "1") return true;
            return std::nullopt;
        };
        auto fav = flag(f[5]), locked = flag(f[6]), templ = flag(f[7]), builtin = flag(f[8]);
        if (!fav || !locked || !templ || !builtin) return std::nullopt;
        p.favorite = *fav; p.locked = *locked; p.isTemplate = *templ; p.builtin = *builtin;
        auto cols = parseInt(f[9]), rows = parseInt(f[10]), mons = parseInt(f[11]),
             scaleMilli = parseInt(f[12]), radius = parseInt(f[15]),
             font = parseInt(f[16]), day = parseInt(f[17]), usage = parseInt(f[18]);
        if (!cols || !rows || !mons || !scaleMilli || !radius || !font || !day || !usage)
            return std::nullopt;
        p.columns = static_cast<int>(*cols);
        p.rows = static_cast<int>(*rows);
        p.monitors = static_cast<int>(*mons);
        p.scale = static_cast<double>(*scaleMilli) / 1000.0;
        p.accent = std::string(f[13]);
        p.background = std::string(f[14]);
        p.radius = static_cast<int>(*radius);
        p.fontSize = static_cast<int>(*font);
        p.updatedDay = static_cast<int>(*day);
        p.usageCount = static_cast<int>(*usage);
        auto tags = parseList(f[19]);
        auto panels = parseList(f[20]);
        if (!tags || !panels) return std::nullopt;
        p.tags = *tags;
        p.panels = *panels;
        if (!validPreset(p)) return std::nullopt;
        if (!seenIds.insert(p.id).second) return std::nullopt;
        out.push_back(std::move(p));
    }
    return out;
}
bool Registry::decode(std::string_view text) {
    auto parsed = parseProfile(text);
    if (!parsed) return false;
    presets_ = std::move(*parsed);
    undo_.clear();
    redo_.clear();
    return true;
}
ImportResult Registry::importText(std::string_view text, MergePolicy policy) {
    ImportResult r;
    auto parsed = parseProfile(text);
    if (!parsed) { r.invalid = 1; return r; }
    std::vector<Preset> before = presets_;
    for (Preset& incoming : *parsed) {
        auto existing = indexOf(incoming.id);
        if (!existing) {
            presets_.push_back(incoming);
            ++r.added;
            continue;
        }
        if (policy == MergePolicy::SkipExisting) { ++r.skipped; continue; }
        if (policy == MergePolicy::ReplaceExisting) {
            if (presets_[*existing].locked) { ++r.skipped; continue; }
            presets_[*existing] = incoming;
            ++r.replaced;
            continue;
        }
        // RenameIncoming: mint id-2, id-3, ... until free (slug length cap).
        bool placed = false;
        for (int suffix = 2; suffix < 1000 && !placed; ++suffix) {
            Preset copy = incoming;
            copy.id = incoming.id + "-" + std::to_string(suffix);
            if (copy.id.size() > 64) break;
            if (indexOf(copy.id)) continue;
            if (!validPreset(copy)) break;
            presets_.push_back(std::move(copy));
            ++r.renamed;
            placed = true;
        }
        if (!placed) ++r.skipped;
    }
    if (r.added + r.replaced + r.renamed > 0) {
        undo_.push_back(std::move(before));
        if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin());
        redo_.clear();
    }
    return r;
}

// ---- a11y / undo / AI hooks ----------------------------------------------
std::vector<A11yNode> Registry::a11yNodes() const {
    std::vector<A11yNode> out;
    for (const Preset& p : presets_) {
        A11yNode n;
        n.id = p.id;
        n.label = p.name;
        n.role = kindName(p.kind) + " preset";
        n.description = p.group + ", " + std::to_string(p.panels.size()) + " panels, " +
                        std::to_string(p.monitors) + " monitors" +
                        (p.favorite ? ", favorite" : "") +
                        (p.isTemplate ? ", template" : "") +
                        (p.locked ? ", locked" : "");
        n.selected = p.favorite;
        out.push_back(std::move(n));
    }
    return out;
}
std::string Registry::announce(std::string_view id) const {
    const Preset* p = find(id);
    if (!p) return "Preset not found";
    return p->name + ", " + kindName(p->kind) + " preset in " + p->group + ", " +
           std::to_string(p->panels.size()) + " panels";
}
bool Registry::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(presets_);
    presets_ = undo_.back();
    undo_.pop_back();
    return true;
}
bool Registry::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(presets_);
    presets_ = redo_.back();
    redo_.pop_back();
    return true;
}
Intent Registry::proposeApply(std::string_view id) const {
    Intent intent;
    const Preset* p = find(id);
    if (!p) {
        intent.explanation = "Unknown shell preset; nothing to preview.";
        return intent;
    }
    intent.valid = true;
    intent.confidence = p->isTemplate ? 0.8 : 0.9;
    intent.explanation = "Preview applying " + kindName(p->kind) + " preset \"" + p->name +
                         "\" (" + std::to_string(p->panels.size()) + " panels, " +
                         std::to_string(p->monitors) +
                         " monitors). Shell layout only; physical output stays blocked "
                         "in demo mode.";
    intent.requiresOutputEnable = true;
    intent.physicalOutputBlocked = true;
    return intent;
}
void Registry::teach(bool accepted, bool edited) {
    if (accepted) ++teach_.accepted; else ++teach_.rejected;
    if (edited) ++teach_.edited;
}

} // namespace lumen::shelldata
