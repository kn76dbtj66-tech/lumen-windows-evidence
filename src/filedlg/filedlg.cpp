#include "lumen/filedlg/filedlg.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <set>
#include <sstream>

namespace lumen::filedlg {
namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool containsCI(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return true;
    return lower(hay).find(lower(needle)) != std::string::npos;
}
bool noControl(std::string_view s) {
    for (unsigned char c : s) if (c < 0x20 || c == 0x7f) return false;
    return true;
}
bool validSlug(std::string_view s) {
    if (s.empty() || s.size() > 64) return false;
    auto first = static_cast<unsigned char>(s[0]);
    if (!std::islower(first) && !std::isdigit(first)) return false;
    for (char c : s) {
        auto u = static_cast<unsigned char>(c);
        if (!std::islower(u) && !std::isdigit(u) && c != '-' && c != '_') return false;
    }
    return true;
}
bool validText(std::string_view s, std::size_t lo, std::size_t hi) {
    return s.size() >= lo && s.size() <= hi && noControl(s);
}
bool validExtension(std::string_view e) {
    if (e == "*") return true;
    if (e.empty() || e.size() > 16) return false;
    for (char c : e) {
        auto u = static_cast<unsigned char>(c);
        if (!std::islower(u) && !std::isdigit(u) && c != '+' && c != '-') return false;
    }
    return true;
}
std::vector<std::string> splitChar(std::string_view s, char sep) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= s.size()) {
        std::size_t pos = s.find(sep, start);
        if (pos == std::string_view::npos) { out.emplace_back(s.substr(start)); break; }
        out.emplace_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}
std::string joinVec(const std::vector<std::string>& v, std::string_view sep) {
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) out += sep;
        out += v[i];
    }
    return out;
}
// Percent-escape for the codec (deterministic, reversible).
std::string esc(std::string_view s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '/' ||
            c == ':' || c == '#')
            out += static_cast<char>(c);
        else {
            out += '%'; out += hex[c >> 4]; out += hex[c & 15];
        }
    }
    return out;
}
std::optional<std::string> unesc(std::string_view s) {
    std::string out;
    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { out += s[i]; continue; }
        if (i + 2 >= s.size()) return std::nullopt;
        int hi = hexVal(s[i + 1]), lo = hexVal(s[i + 2]);
        if (hi < 0 || lo < 0) return std::nullopt;
        out += static_cast<char>(hi * 16 + lo);
        i += 2;
    }
    return out;
}
std::uint32_t fnv1a(std::string_view s) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : s) { h ^= c; h *= 16777619u; }
    return h;
}
std::string hex32(std::uint32_t v) {
    static const char* hex = "0123456789abcdef";
    std::string out(8, '0');
    for (int i = 7; i >= 0; --i) { out[static_cast<std::size_t>(i)] = hex[v & 15]; v >>= 4; }
    return out;
}
bool parseInt(std::string_view s, int& out) {
    if (s.empty() || s.size() > 10) return false;
    long long v = 0;
    std::size_t i = (s[0] == '-') ? 1 : 0;
    if (i == s.size()) return false;
    for (; i < s.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
        v = v * 10 + (s[i] - '0');
    }
    if (s[0] == '-') v = -v;
    if (v < -2000000000LL || v > 2000000000LL) return false;
    out = static_cast<int>(v);
    return true;
}
std::string csvCell(std::string_view s) {
    if (s.find_first_of(",\"\n") == std::string_view::npos) return std::string(s);
    std::string out = "\"";
    for (char c : s) { if (c == '"') out += "\"\""; else out += c; }
    return out + "\"";
}
Issue issue(IssueCode code, const char* field, const char* msg) {
    return Issue{code, field, msg};
}
bool componentOk(std::string_view comp, Platform platform) {
    if (comp.empty() || comp.size() > 255) return false;
    if (!noControl(comp)) return false;
    if (platform == Platform::Windows) {
        if (comp.find_first_of("<>:\"|?*") != std::string_view::npos) return false;
        if (comp.back() == '.' || comp.back() == ' ') return false;
        if (isReservedName(comp)) return false;
    }
    return true;
}

}  // namespace

std::string_view toString(Platform p) {
    switch (p) {
        case Platform::Windows: return "windows";
        case Platform::MacOs: return "macos";
        case Platform::Portable: return "portable";
        case Platform::EmbeddedPi: return "embedded-pi";
    }
    return "portable";
}
std::string_view toString(DialogKind k) {
    switch (k) {
        case DialogKind::OpenFile: return "open-file";
        case DialogKind::OpenMultiple: return "open-multiple";
        case DialogKind::SaveFile: return "save-file";
        case DialogKind::PickFolder: return "pick-folder";
    }
    return "open-file";
}
std::optional<Platform> platformFromString(std::string_view s) {
    for (Platform p : {Platform::Windows, Platform::MacOs, Platform::Portable,
                       Platform::EmbeddedPi})
        if (toString(p) == s) return p;
    return std::nullopt;
}
std::optional<DialogKind> kindFromString(std::string_view s) {
    for (DialogKind k : {DialogKind::OpenFile, DialogKind::OpenMultiple,
                         DialogKind::SaveFile, DialogKind::PickFolder})
        if (toString(k) == s) return k;
    return std::nullopt;
}

bool isReservedName(std::string_view component) {
    std::string stem = lower(component.substr(0, component.find('.')));
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") return true;
    if (stem.size() == 4 && (stem.rfind("com", 0) == 0 || stem.rfind("lpt", 0) == 0) &&
        stem[3] >= '1' && stem[3] <= '9')
        return true;
    return false;
}

bool isAbsolutePath(std::string_view path, Platform platform) {
    if (path.empty()) return false;
    if (platform == Platform::Windows) {
        if (path.size() >= 3 && std::isalpha(static_cast<unsigned char>(path[0])) &&
            path[1] == ':' && (path[2] == '/' || path[2] == '\\'))
            return true;
        return path.size() >= 2 && ((path[0] == '\\' && path[1] == '\\') ||
                                    (path[0] == '/' && path[1] == '/'));
    }
    return path[0] == '/';
}

std::optional<std::string> normalizePath(std::string_view path, Platform platform) {
    if (path.empty() || path.size() > 1024 || !noControl(path)) return std::nullopt;
    std::string s(path);
    if (platform == Platform::Windows)
        std::replace(s.begin(), s.end(), '\\', '/');
    else if (s.find('\\') != std::string::npos)
        return std::nullopt;  // backslash is not a separator off Windows
    if (!isAbsolutePath(s, platform)) return std::nullopt;

    std::string root;
    std::string rest;
    if (platform == Platform::Windows && s.size() >= 2 && s[1] == ':') {
        root = std::string(1, static_cast<char>(
                   std::toupper(static_cast<unsigned char>(s[0])))) + ":/";
        rest = s.substr(3);
    } else if (platform == Platform::Windows && s.rfind("//", 0) == 0) {
        // UNC-style share root: //server/share/
        auto parts = splitChar(std::string_view(s).substr(2), '/');
        std::vector<std::string> head;
        for (const auto& part : parts)
            if (!part.empty() && head.size() < 2) head.push_back(part);
        if (head.size() < 2) return std::nullopt;
        for (const auto& h : head) if (!componentOk(h, platform)) return std::nullopt;
        root = "//" + head[0] + "/" + head[1] + "/";
        std::size_t consumed = 2 + head[0].size() + 1 + head[1].size();
        rest = consumed < s.size() ? s.substr(consumed) : "";
        if (!rest.empty() && rest[0] == '/') rest.erase(0, 1);
    } else {
        root = "/";
        rest = s.substr(1);
    }
    std::vector<std::string> comps;
    for (const auto& part : splitChar(rest, '/')) {
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (comps.empty()) return std::nullopt;  // escapes the root
            comps.pop_back();
            continue;
        }
        if (!componentOk(part, platform)) return std::nullopt;
        comps.push_back(part);
    }
    return root + joinVec(comps, "/");
}

std::string parentOf(std::string_view p) {
    std::size_t pos = p.rfind('/');
    if (pos == std::string_view::npos) return "";
    if (pos == 0) return "/";
    // Drive/share roots keep their trailing separator.
    if (pos + 1 == p.size()) return std::string(p);
    std::string parent(p.substr(0, pos));
    if (parent.size() == 2 && parent[1] == ':') parent += "/";
    return parent;
}
std::string fileNameOf(std::string_view p) {
    std::size_t pos = p.rfind('/');
    if (pos == std::string_view::npos) return std::string(p);
    if (pos + 1 == p.size()) return "";
    return std::string(p.substr(pos + 1));
}
std::string extensionOf(std::string_view p) {
    std::string name = fileNameOf(p);
    std::size_t pos = name.rfind('.');
    if (pos == std::string::npos || pos == 0 || pos + 1 == name.size()) return "";
    return lower(std::string_view(name).substr(pos + 1));
}
std::string stemOf(std::string_view p) {
    std::string name = fileNameOf(p);
    std::size_t pos = name.rfind('.');
    if (pos == std::string::npos || pos == 0) return name;
    return name.substr(0, pos);
}
std::optional<std::string> joinPath(std::string_view dir, std::string_view name,
                                    Platform platform) {
    if (name.empty() || name.find('/') != std::string_view::npos ||
        name.find('\\') != std::string_view::npos || name == "." || name == "..")
        return std::nullopt;
    auto base = normalizePath(dir, platform);
    if (!base) return std::nullopt;
    std::string joined = *base;
    if (joined.back() != '/') joined += '/';
    return normalizePath(joined + std::string(name), platform);
}
bool matchesFilter(std::string_view p, const FileFilter& filter) {
    std::string ext = extensionOf(p);
    for (const auto& e : filter.extensions)
        if (e == "*" || e == ext) return true;
    return false;
}
std::string ensureExtension(std::string_view p, const FileFilter& filter) {
    if (matchesFilter(p, filter) && !extensionOf(p).empty()) return std::string(p);
    for (const auto& e : filter.extensions)
        if (e != "*") return std::string(p) + "." + e;
    return std::string(p);
}

std::vector<Issue> validatePreset(const DialogPreset& p) {
    std::vector<Issue> out;
    if (!validSlug(p.id)) out.push_back(issue(IssueCode::BadId, "id", "bad slug"));
    if (!validText(p.name, 1, 80)) out.push_back(issue(IssueCode::BadName, "name", "1..80 chars"));
    if (!validText(p.title, 1, 80)) out.push_back(issue(IssueCode::BadTitle, "title", "1..80 chars"));
    if (!p.initialDir.empty()) {
        auto n = normalizePath(p.initialDir, p.platform);
        if (!n || *n != p.initialDir)
            out.push_back(issue(IssueCode::BadInitialDir, "initialDir", "must be normalized absolute"));
    }
    if (p.kind != DialogKind::SaveFile && !p.defaultName.empty())
        out.push_back(issue(IssueCode::DefaultNameNotSave, "defaultName", "save only"));
    if (p.kind == DialogKind::SaveFile && !p.defaultName.empty() &&
        (!validText(p.defaultName, 1, 128) ||
         p.defaultName.find_first_of("/\\") != std::string::npos ||
         !componentOk(p.defaultName, p.platform)))
        out.push_back(issue(IssueCode::BadDefaultName, "defaultName", "plain file name"));
    if (p.kind == DialogKind::PickFolder && !p.filters.empty())
        out.push_back(issue(IssueCode::FiltersOnFolder, "filters", "folder takes none"));
    if (p.filters.size() > 12)
        out.push_back(issue(IssueCode::TooManyFilters, "filters", "max 12"));
    for (const auto& f : p.filters) {
        if (!validText(f.label, 1, 48))
            out.push_back(issue(IssueCode::BadFilterLabel, "filters.label", "1..48 chars"));
        if (f.extensions.empty() || f.extensions.size() > 16)
            out.push_back(issue(IssueCode::FilterSize, "filters.extensions", "1..16"));
        std::set<std::string> seen;
        for (const auto& e : f.extensions) {
            if (!validExtension(e))
                out.push_back(issue(IssueCode::BadExtension, "filters.extensions", "lowercase or *"));
            if (!seen.insert(e).second)
                out.push_back(issue(IssueCode::DuplicateExtension, "filters.extensions", "unique"));
        }
    }
    if (p.filters.empty() ? p.selectedFilter != 0
                          : (p.selectedFilter < 0 ||
                             p.selectedFilter >= static_cast<int>(p.filters.size())))
        out.push_back(issue(IssueCode::BadSelectedFilter, "selectedFilter", "in range"));
    if (p.kind != DialogKind::SaveFile && p.overwritePrompt)
        out.push_back(issue(IssueCode::OverwriteNotSave, "overwritePrompt", "save only"));
    if (p.builtin && !p.isTemplate)
        out.push_back(issue(IssueCode::BuiltinNotTemplate, "builtin", "implies template"));
    if (p.updatedDay < 0 || p.updatedDay > 100000)
        out.push_back(issue(IssueCode::DayOutOfRange, "updatedDay", "[0,100000]"));
    if (p.usageCount < 0 || p.usageCount > 1000000)
        out.push_back(issue(IssueCode::UsageOutOfRange, "usageCount", "[0,1000000]"));
    return out;
}

std::vector<Issue> validateRecent(const RecentPlace& r) {
    std::vector<Issue> out;
    if (!validSlug(r.id)) out.push_back(issue(IssueCode::BadId, "id", "bad slug"));
    if (!validText(r.label, 1, 48))
        out.push_back(issue(IssueCode::BadRecentLabel, "label", "1..48 chars"));
    auto n = normalizePath(r.path, r.platform);
    if (!n || *n != r.path)
        out.push_back(issue(IssueCode::BadRecentPath, "path", "normalized absolute"));
    if (r.lastUsedDay < 0 || r.lastUsedDay > 100000)
        out.push_back(issue(IssueCode::DayOutOfRange, "lastUsedDay", "[0,100000]"));
    if (r.useCount < 0 || r.useCount > 1000000)
        out.push_back(issue(IssueCode::UsageOutOfRange, "useCount", "[0,1000000]"));
    return out;
}

std::vector<Issue> validateOutcome(const DialogPreset& p, const DialogOutcome& o) {
    std::vector<Issue> out;
    if (!o.accepted) {
        if (!o.paths.empty())
            out.push_back(issue(IssueCode::OutcomeCancelledWithPaths, "paths", "cancel = none"));
        return out;
    }
    if (o.paths.empty())
        out.push_back(issue(IssueCode::OutcomeNoPaths, "paths", "accepted needs paths"));
    if (p.kind != DialogKind::OpenMultiple && o.paths.size() > 1)
        out.push_back(issue(IssueCode::OutcomeTooManyPaths, "paths", "single selection"));
    if (o.paths.size() > 512)
        out.push_back(issue(IssueCode::OutcomeTooManyPaths, "paths", "max 512"));
    if (!p.filters.empty() && (o.filterIndex < 0 ||
                               o.filterIndex >= static_cast<int>(p.filters.size())))
        out.push_back(issue(IssueCode::OutcomeBadFilterIndex, "filterIndex", "in range"));
    for (const auto& path : o.paths) {
        auto n = normalizePath(path, p.platform);
        if (!n || *n != path) {
            out.push_back(issue(IssueCode::OutcomeBadPath, "paths", "normalized absolute"));
            continue;
        }
        if (p.kind != DialogKind::PickFolder && !p.filters.empty() &&
            o.filterIndex >= 0 && o.filterIndex < static_cast<int>(p.filters.size()) &&
            !matchesFilter(path, p.filters[static_cast<std::size_t>(o.filterIndex)]))
            out.push_back(issue(IssueCode::OutcomeExtensionMismatch, "paths", "filter mismatch"));
    }
    return out;
}

std::vector<Issue> validateSet(const std::vector<DialogPreset>& presets,
                               const std::vector<RecentPlace>& recents) {
    std::vector<Issue> out;
    std::set<std::string> ids;
    for (const auto& p : presets) {
        auto v = validatePreset(p);
        out.insert(out.end(), v.begin(), v.end());
        if (!ids.insert(p.id).second)
            out.push_back(issue(IssueCode::DuplicateId, "id", "unique"));
    }
    std::set<std::string> rids;
    std::set<std::string> rpaths;
    for (const auto& r : recents) {
        auto v = validateRecent(r);
        out.insert(out.end(), v.begin(), v.end());
        if (!rids.insert(r.id).second)
            out.push_back(issue(IssueCode::DuplicateId, "recent.id", "unique"));
        if (!rpaths.insert(std::string(toString(r.platform)) + "|" + lower(r.path)).second)
            out.push_back(issue(IssueCode::DuplicateRecentPath, "recent.path", "unique per platform"));
    }
    return out;
}

void Registry::pushUndo() {
    undoStack_.push_back(Snapshot{presets_, recents_});
    if (undoStack_.size() > 64) undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
}
bool Registry::undo() {
    if (undoStack_.empty()) return false;
    redoStack_.push_back(Snapshot{presets_, recents_});
    presets_ = undoStack_.back().presets;
    recents_ = undoStack_.back().recents;
    undoStack_.pop_back();
    return true;
}
bool Registry::redo() {
    if (redoStack_.empty()) return false;
    undoStack_.push_back(Snapshot{presets_, recents_});
    presets_ = redoStack_.back().presets;
    recents_ = redoStack_.back().recents;
    redoStack_.pop_back();
    return true;
}

const DialogPreset* Registry::find(const std::string& id) const {
    for (const auto& p : presets_) if (p.id == id) return &p;
    return nullptr;
}
const RecentPlace* Registry::findRecent(const std::string& id) const {
    for (const auto& r : recents_) if (r.id == id) return &r;
    return nullptr;
}
std::vector<std::string> Registry::ids() const {
    std::vector<std::string> out;
    for (const auto& p : presets_) out.push_back(p.id);
    return out;
}
std::vector<std::string> Registry::recentIds() const {
    std::vector<std::string> out;
    for (const auto& r : recents_) out.push_back(r.id);
    return out;
}
bool Registry::add(DialogPreset p) {
    if (!validatePreset(p).empty() || find(p.id)) return false;
    pushUndo();
    presets_.push_back(std::move(p));
    return true;
}
bool Registry::addRecent(RecentPlace r) {
    if (!validateRecent(r).empty() || findRecent(r.id)) return false;
    for (const auto& x : recents_)
        if (x.platform == r.platform && lower(x.path) == lower(r.path)) return false;
    pushUndo();
    recents_.push_back(std::move(r));
    return true;
}
bool Registry::remove(const std::string& id) {
    auto it = std::find_if(presets_.begin(), presets_.end(),
                           [&](const DialogPreset& p) { return p.id == id; });
    if (it == presets_.end() || it->locked) return false;
    pushUndo();
    presets_.erase(it);
    return true;
}
bool Registry::removeRecent(const std::string& id) {
    auto it = std::find_if(recents_.begin(), recents_.end(),
                           [&](const RecentPlace& r) { return r.id == id; });
    if (it == recents_.end() || it->pinned) return false;
    pushUndo();
    recents_.erase(it);
    return true;
}
bool Registry::recordUse(const std::string& id, int day) {
    for (auto& p : presets_)
        if (p.id == id) {
            if (day < 0 || day > 100000) return false;
            pushUndo();
            p.usageCount = std::min(1000000, p.usageCount + 1);
            p.updatedDay = std::max(p.updatedDay, day);
            return true;
        }
    return false;
}
bool Registry::touchRecent(const std::string& id, int day) {
    for (auto& r : recents_)
        if (r.id == id) {
            if (day < 0 || day > 100000) return false;
            pushUndo();
            r.useCount = std::min(1000000, r.useCount + 1);
            r.lastUsedDay = std::max(r.lastUsedDay, day);
            return true;
        }
    return false;
}
int Registry::pruneRecents(std::size_t maxTotal) {
    if (recents_.size() <= maxTotal) return 0;
    std::vector<RecentPlace> sorted = recents_;
    std::sort(sorted.begin(), sorted.end(), [](const RecentPlace& a, const RecentPlace& b) {
        if (a.pinned != b.pinned) return a.pinned > b.pinned;
        if (a.lastUsedDay != b.lastUsedDay) return a.lastUsedDay > b.lastUsedDay;
        return a.id < b.id;
    });
    std::set<std::string> keep;
    for (std::size_t i = 0; i < std::min(maxTotal, sorted.size()); ++i)
        keep.insert(sorted[i].id);
    // Pinned places are never pruned, even past the cap.
    for (const auto& r : recents_) if (r.pinned) keep.insert(r.id);
    int removed = static_cast<int>(recents_.size() - keep.size());
    if (removed <= 0) return 0;
    pushUndo();
    recents_.erase(std::remove_if(recents_.begin(), recents_.end(),
                                  [&](const RecentPlace& r) { return !keep.count(r.id); }),
                   recents_.end());
    return removed;
}
std::vector<RecentPlace> Registry::recentPlaces(Platform platform,
                                                std::size_t limit) const {
    std::vector<RecentPlace> out;
    for (const auto& r : recents_) if (r.platform == platform) out.push_back(r);
    std::sort(out.begin(), out.end(), [](const RecentPlace& a, const RecentPlace& b) {
        if (a.pinned != b.pinned) return a.pinned > b.pinned;
        if (a.lastUsedDay != b.lastUsedDay) return a.lastUsedDay > b.lastUsedDay;
        if (a.useCount != b.useCount) return a.useCount > b.useCount;
        return a.id < b.id;
    });
    if (out.size() > limit) out.resize(limit);
    return out;
}

DialogOutcome Registry::simulate(const std::string& presetId,
                                 const std::vector<std::string>& chosen,
                                 int filterIndex) const {
    DialogOutcome cancelled;
    const DialogPreset* p = find(presetId);
    if (!p || chosen.empty()) return cancelled;
    if (!p->filters.empty() && (filterIndex < 0 ||
                                filterIndex >= static_cast<int>(p->filters.size())))
        return cancelled;
    if (p->kind != DialogKind::OpenMultiple && chosen.size() > 1) return cancelled;
    DialogOutcome out;
    out.accepted = true;
    out.filterIndex = p->filters.empty() ? 0 : filterIndex;
    for (const auto& raw : chosen) {
        auto n = normalizePath(raw, p->platform);
        if (!n) return cancelled;
        std::string path = *n;
        if (p->kind == DialogKind::SaveFile && !p->filters.empty())
            path = ensureExtension(path, p->filters[static_cast<std::size_t>(filterIndex)]);
        if (std::find(out.paths.begin(), out.paths.end(), path) == out.paths.end())
            out.paths.push_back(path);
    }
    if (!validateOutcome(*p, out).empty()) return cancelled;
    return out;
}

void Registry::loadTemplates() {
    auto mk = [](const char* id, const char* name, DialogKind kind, Platform platform,
                 const char* title, const char* dir, const char* defName,
                 std::vector<FileFilter> filters) {
        DialogPreset p;
        p.id = id; p.name = name; p.kind = kind; p.platform = platform;
        p.title = title; p.initialDir = dir; p.defaultName = defName;
        p.filters = std::move(filters);
        p.overwritePrompt = kind == DialogKind::SaveFile;
        p.isTemplate = true; p.builtin = true;
        return p;
    };
    std::vector<DialogPreset> tpl = {
        mk("tpl-open-show", "Open Show", DialogKind::OpenFile, Platform::Windows,
           "Open show file", "C:/Users/Demo/Documents/LUMEN", "",
           {{"LUMEN show", {"lumen", "lshow"}}, {"All files", {"*"}}}),
        mk("tpl-save-show", "Save Show As", DialogKind::SaveFile, Platform::Windows,
           "Save show file", "C:/Users/Demo/Documents/LUMEN", "show.lumen",
           {{"LUMEN show", {"lumen"}}, {"JSON backup", {"json"}}}),
        mk("tpl-import-fixtures", "Import Fixture Profiles", DialogKind::OpenMultiple,
           Platform::Portable, "Import fixture profiles", "/home/demo/lumen/fixtures", "",
           {{"Fixture profile", {"lfix", "json"}}, {"All files", {"*"}}}),
        mk("tpl-export-report", "Export Patch Report", DialogKind::SaveFile,
           Platform::MacOs, "Export patch report", "/Users/demo/Documents/LUMEN",
           "patch-report.csv", {{"CSV report", {"csv"}}, {"Markdown", {"md"}}}),
        mk("tpl-open-media", "Open Media", DialogKind::OpenMultiple, Platform::EmbeddedPi,
           "Open media files", "/home/demo/media", "",
           {{"Video", {"mp4", "mov", "mkv"}}, {"Image", {"png", "jpg"}}}),
        mk("tpl-pick-backup-folder", "Pick Backup Folder", DialogKind::PickFolder,
           Platform::Portable, "Choose backup folder", "/home/demo/lumen", "", {}),
    };
    bool any = false;
    for (auto& p : tpl)
        if (!find(p.id) && validatePreset(p).empty()) {
            if (!any) { pushUndo(); any = true; }
            presets_.push_back(std::move(p));
        }
    std::vector<RecentPlace> rec = {
        {"recent-shows", "Shows", "C:/Users/Demo/Documents/LUMEN", Platform::Windows,
         true, 10, 4},
        {"recent-fixtures", "Fixtures", "/home/demo/lumen/fixtures", Platform::Portable,
         false, 9, 2},
        {"recent-media", "Media", "/home/demo/media", Platform::EmbeddedPi, false, 8, 1},
    };
    for (auto& r : rec) {
        bool dup = findRecent(r.id) != nullptr;
        for (const auto& x : recents_)
            if (x.platform == r.platform && lower(x.path) == lower(r.path)) dup = true;
        if (!dup && validateRecent(r).empty()) recents_.push_back(std::move(r));
    }
}

bool Registry::instantiateTemplate(const std::string& templateId,
                                   const std::string& newId,
                                   const std::string& newName, int day) {
    const DialogPreset* t = find(templateId);
    if (!t || !t->isTemplate || find(newId)) return false;
    DialogPreset p = *t;
    p.id = newId; p.name = newName;
    p.isTemplate = false; p.builtin = false; p.locked = false;
    p.updatedDay = day; p.usageCount = 0;
    if (!validatePreset(p).empty()) return false;
    pushUndo();
    presets_.push_back(std::move(p));
    return true;
}

std::vector<DialogPreset> Registry::search(const Filter& f) const {
    std::vector<DialogPreset> out;
    for (const auto& p : presets_) {
        if (f.kind && p.kind != *f.kind) continue;
        if (f.platform && p.platform != *f.platform) continue;
        if (f.favoritesOnly && !p.favorite) continue;
        if (f.templatesOnly && !p.isTemplate) continue;
        if (f.builtinOnly && !p.builtin) continue;
        if (f.overwriteOnly && !p.overwritePrompt) continue;
        if (!f.extension.empty()) {
            bool hit = false;
            for (const auto& fl : p.filters)
                for (const auto& e : fl.extensions)
                    if (lower(e) == lower(f.extension)) hit = true;
            if (!hit) continue;
        }
        if (!f.query.empty()) {
            bool hit = containsCI(p.id, f.query) || containsCI(p.name, f.query) ||
                       containsCI(p.title, f.query) || containsCI(p.initialDir, f.query) ||
                       containsCI(toString(p.kind), f.query) ||
                       containsCI(toString(p.platform), f.query);
            for (const auto& fl : p.filters) {
                hit = hit || containsCI(fl.label, f.query);
                for (const auto& e : fl.extensions) hit = hit || containsCI(e, f.query);
            }
            if (!hit) continue;
        }
        out.push_back(p);
    }
    if (f.sort != SortKey::Registry) {
        std::sort(out.begin(), out.end(), [&](const DialogPreset& a, const DialogPreset& b) {
            int cmp = 0;
            switch (f.sort) {
                case SortKey::Name: cmp = lower(a.name).compare(lower(b.name)); break;
                case SortKey::Kind:
                    cmp = static_cast<int>(a.kind) - static_cast<int>(b.kind); break;
                case SortKey::Platform:
                    cmp = static_cast<int>(a.platform) - static_cast<int>(b.platform); break;
                case SortKey::Updated: cmp = a.updatedDay - b.updatedDay; break;
                case SortKey::Usage: cmp = a.usageCount - b.usageCount; break;
                case SortKey::Registry: break;
            }
            if (cmp == 0) cmp = a.id.compare(b.id);
            return f.ascending ? cmp < 0 : cmp > 0;
        });
    } else if (!f.ascending) {
        std::reverse(out.begin(), out.end());
    }
    return out;
}

namespace {
template <typename Fn>
BatchResult batchImpl(std::vector<DialogPreset>& presets,
                      const std::vector<std::string>& ids, Fn&& fn, bool& mutated) {
    BatchResult r;
    mutated = false;
    for (const auto& id : ids) {
        auto it = std::find_if(presets.begin(), presets.end(),
                               [&](const DialogPreset& p) { return p.id == id; });
        if (it == presets.end()) { ++r.missing; continue; }
        if (it->locked) { ++r.skippedLocked; continue; }
        if (fn(*it)) { ++r.changed; mutated = true; }
    }
    return r;
}
}  // namespace

BatchResult Registry::batchSetFavorite(const std::vector<std::string>& ids, bool value) {
    Snapshot before{presets_, recents_};
    bool mutated = false;
    auto r = batchImpl(presets_, ids,
                       [&](DialogPreset& p) {
                           if (p.favorite == value) return false;
                           p.favorite = value; return true;
                       }, mutated);
    if (mutated) { undoStack_.push_back(std::move(before)); redoStack_.clear(); }
    return r;
}
BatchResult Registry::batchSetShowHidden(const std::vector<std::string>& ids, bool value) {
    Snapshot before{presets_, recents_};
    bool mutated = false;
    auto r = batchImpl(presets_, ids,
                       [&](DialogPreset& p) {
                           if (p.showHidden == value) return false;
                           p.showHidden = value; return true;
                       }, mutated);
    if (mutated) { undoStack_.push_back(std::move(before)); redoStack_.clear(); }
    return r;
}
BatchResult Registry::batchPrefixName(const std::vector<std::string>& ids,
                                      const std::string& prefix) {
    BatchResult r;
    if (!validText(prefix, 1, 24)) { r.missing = static_cast<int>(ids.size()); return r; }
    Snapshot before{presets_, recents_};
    bool mutated = false;
    r = batchImpl(presets_, ids,
                  [&](DialogPreset& p) {
                      if (p.name.rfind(prefix, 0) == 0) return false;
                      std::string renamed = prefix + p.name;
                      if (!validText(renamed, 1, 80)) return false;
                      p.name = renamed; return true;
                  }, mutated);
    if (mutated) { undoStack_.push_back(std::move(before)); redoStack_.clear(); }
    return r;
}
BatchResult Registry::batchDelete(const std::vector<std::string>& ids) {
    BatchResult r;
    Snapshot before{presets_, recents_};
    bool mutated = false;
    for (const auto& id : ids) {
        auto it = std::find_if(presets_.begin(), presets_.end(),
                               [&](const DialogPreset& p) { return p.id == id; });
        if (it == presets_.end()) { ++r.missing; continue; }
        if (it->locked) { ++r.skippedLocked; continue; }
        presets_.erase(it); ++r.changed; mutated = true;
    }
    if (mutated) { undoStack_.push_back(std::move(before)); redoStack_.clear(); }
    return r;
}

ImportResult Registry::importPresets(const std::vector<DialogPreset>& incoming,
                                     MergePolicy policy) {
    ImportResult r;
    for (const auto& p : incoming)
        if (!validatePreset(p).empty()) { r.invalid = 1; return r; }
    std::set<std::string> seen;
    for (const auto& p : incoming)
        if (!seen.insert(p.id).second) { r.invalid = 1; return r; }
    Snapshot before{presets_, recents_};
    bool mutated = false;
    for (DialogPreset p : incoming) {
        auto it = std::find_if(presets_.begin(), presets_.end(),
                               [&](const DialogPreset& x) { return x.id == p.id; });
        if (it == presets_.end()) {
            presets_.push_back(std::move(p)); ++r.added; mutated = true;
        } else if (policy == MergePolicy::SkipExisting) {
            ++r.skipped;
        } else if (policy == MergePolicy::ReplaceExisting) {
            if (it->locked) { ++r.skipped; continue; }
            *it = std::move(p); ++r.replaced; mutated = true;
        } else {
            std::string base = p.id;
            int n = 2;
            do { p.id = base + "-" + std::to_string(n++); } while (find(p.id));
            if (!validatePreset(p).empty()) { ++r.skipped; continue; }
            presets_.push_back(std::move(p)); ++r.renamed; mutated = true;
        }
    }
    if (mutated) { undoStack_.push_back(std::move(before)); redoStack_.clear(); }
    return r;
}
std::vector<DialogPreset> Registry::exportPresets(bool templatesOnly) const {
    std::vector<DialogPreset> out;
    for (const auto& p : presets_)
        if (!templatesOnly || p.isTemplate) out.push_back(p);
    return out;
}

std::string Registry::report(ReportFormat format) const {
    std::ostringstream os;
    if (format == ReportFormat::Csv) {
        os << "id,name,kind,platform,title,initial_dir,filters,favorite,template,usage\n";
        for (const auto& p : presets_)
            os << csvCell(p.id) << ',' << csvCell(p.name) << ',' << toString(p.kind)
               << ',' << toString(p.platform) << ',' << csvCell(p.title) << ','
               << csvCell(p.initialDir) << ',' << p.filters.size() << ','
               << (p.favorite ? 1 : 0) << ',' << (p.isTemplate ? 1 : 0) << ','
               << p.usageCount << '\n';
        return os.str();
    }
    if (format == ReportFormat::Markdown) {
        os << "| id | name | kind | platform | filters |\n|---|---|---|---|---|\n";
        for (const auto& p : presets_)
            os << "| " << p.id << " | " << p.name << " | " << toString(p.kind) << " | "
               << toString(p.platform) << " | " << p.filters.size() << " |\n";
        return os.str();
    }
    os << "File dialogs: " << presets_.size() << " presets, " << recents_.size()
       << " recent places (demo model, no filesystem access)\n";
    for (const auto& p : presets_)
        os << "- " << p.id << " [" << toString(p.kind) << '/' << toString(p.platform)
           << "] " << p.name << " dir=" << (p.initialDir.empty() ? "-" : p.initialDir)
           << " filters=" << p.filters.size() << '\n';
    for (const auto& r : recents_)
        os << "* recent " << r.id << " [" << toString(r.platform) << "] " << r.path
           << (r.pinned ? " (pinned)" : "") << '\n';
    return os.str();
}

Stats Registry::stats() const {
    Stats s;
    s.total = presets_.size();
    s.recents = recents_.size();
    std::set<int> platforms;
    int bestUsage = -1;
    for (const auto& p : presets_) {
        if (p.isTemplate) ++s.templates;
        if (p.favorite) ++s.favorites;
        if (p.kind == DialogKind::SaveFile) ++s.saveDialogs;
        else if (p.kind == DialogKind::PickFolder) ++s.folderDialogs;
        else ++s.openDialogs;
        platforms.insert(static_cast<int>(p.platform));
        if (p.usageCount > bestUsage) { bestUsage = p.usageCount; s.mostUsedId = p.id; }
    }
    s.platformsCovered = platforms.size();
    int bestDay = -1;
    for (const auto& r : recents_) {
        if (r.pinned) ++s.pinnedRecents;
        if (r.lastUsedDay > bestDay) { bestDay = r.lastUsedDay; s.mostRecentPlaceId = r.id; }
    }
    return s;
}

std::vector<A11yNode> Registry::a11yTree() const {
    std::vector<A11yNode> out{{"filedlg-root", "File dialog presets", "list"}};
    for (const auto& p : presets_)
        out.push_back({p.id, p.name + " (" + std::string(toString(p.kind)) + ", " +
                                 std::string(toString(p.platform)) + ")",
                       "listitem"});
    for (const auto& r : recents_)
        out.push_back({r.id, "Recent place " + r.label, "listitem"});
    return out;
}

std::optional<AiProposal> Registry::proposeDialog(DialogKind kind,
                                                  Platform platform) const {
    const DialogPreset* best = nullptr;
    double bestScore = -1.0;
    for (const auto& p : presets_) {
        if (p.kind != kind) continue;
        double score = 0.5 + (p.platform == platform ? 0.3 : 0.0) +
                       (p.favorite ? 0.1 : 0.0) +
                       std::min(0.1, p.usageCount * 0.01);
        if (score > bestScore) { bestScore = score; best = &p; }
    }
    if (!best) return std::nullopt;
    AiProposal proposal;
    proposal.presetId = best->id;
    proposal.rationale = "Best matching " + std::string(toString(kind)) +
                         " preset for " + std::string(toString(platform)) +
                         "; user confirms before any dialog opens.";
    proposal.confidence = std::min(1.0, bestScore);
    proposal.physicalOutputBlocked = true;
    proposal.requiresUserConfirm = true;
    return proposal;
}

std::string Registry::encode() const {
    std::ostringstream os;
    os << "LUMEN-FILEDLG/1\n";
    for (const auto& p : presets_) {
        os << "preset|" << esc(p.id) << '|' << esc(p.name) << '|' << toString(p.kind)
           << '|' << toString(p.platform) << '|' << esc(p.title) << '|'
           << esc(p.initialDir) << '|' << esc(p.defaultName) << '|' << p.selectedFilter
           << '|' << (p.overwritePrompt ? 1 : 0) << '|' << (p.showHidden ? 1 : 0)
           << '|' << (p.resolveLinks ? 1 : 0) << '|' << (p.favorite ? 1 : 0) << '|'
           << (p.locked ? 1 : 0) << '|' << (p.isTemplate ? 1 : 0) << '|'
           << (p.builtin ? 1 : 0) << '|' << p.updatedDay << '|' << p.usageCount << '|'
           << p.filters.size() << '\n';
        for (const auto& f : p.filters)
            os << "filter|" << esc(f.label) << '|' << joinVec(f.extensions, ",") << '\n';
    }
    for (const auto& r : recents_)
        os << "recent|" << esc(r.id) << '|' << esc(r.label) << '|' << esc(r.path)
           << '|' << toString(r.platform) << '|' << (r.pinned ? 1 : 0) << '|'
           << r.lastUsedDay << '|' << r.useCount << '\n';
    std::string body = os.str();
    return body + "checksum|" + hex32(fnv1a(body)) + "\n";
}

bool Registry::decode(std::string_view text) {
    std::vector<std::string> lines = splitChar(text, '\n');
    if (!lines.empty() && lines.back().empty()) lines.pop_back();
    if (lines.size() < 2 || lines[0] != "LUMEN-FILEDLG/1") return false;
    const std::string& last = lines.back();
    if (last.rfind("checksum|", 0) != 0) return false;
    std::string body;
    for (std::size_t i = 0; i + 1 < lines.size(); ++i) body += lines[i] + "\n";
    if (last.substr(9) != hex32(fnv1a(body))) return false;

    std::vector<DialogPreset> presets;
    std::vector<RecentPlace> recents;
    auto parseBool = [](std::string_view s, bool& out) {
        if (s == "0") { out = false; return true; }
        if (s == "1") { out = true; return true; }
        return false;
    };
    std::size_t i = 1;
    while (i + 1 < lines.size()) {
        auto f = splitChar(lines[i], '|');
        if (f.empty()) return false;
        if (f[0] == "preset") {
            if (f.size() != 19) return false;
            DialogPreset p;
            auto id = unesc(f[1]), name = unesc(f[2]), title = unesc(f[5]),
                 dir = unesc(f[6]), def = unesc(f[7]);
            auto kind = kindFromString(f[3]);
            auto platform = platformFromString(f[4]);
            int nFilters = 0;
            if (!id || !name || !title || !dir || !def || !kind || !platform ||
                !parseInt(f[8], p.selectedFilter) ||
                !parseBool(f[9], p.overwritePrompt) || !parseBool(f[10], p.showHidden) ||
                !parseBool(f[11], p.resolveLinks) || !parseBool(f[12], p.favorite) ||
                !parseBool(f[13], p.locked) || !parseBool(f[14], p.isTemplate) ||
                !parseBool(f[15], p.builtin) || !parseInt(f[16], p.updatedDay) ||
                !parseInt(f[17], p.usageCount) || !parseInt(f[18], nFilters) ||
                nFilters < 0 || nFilters > 12)
                return false;
            p.id = *id; p.name = *name; p.kind = *kind; p.platform = *platform;
            p.title = *title; p.initialDir = *dir; p.defaultName = *def;
            ++i;
            for (int k = 0; k < nFilters; ++k, ++i) {
                if (i + 1 >= lines.size()) return false;
                auto ff = splitChar(lines[i], '|');
                if (ff.size() != 3 || ff[0] != "filter") return false;
                auto label = unesc(ff[1]);
                if (!label) return false;
                FileFilter filter;
                filter.label = *label;
                filter.extensions = ff[2].empty()
                                        ? std::vector<std::string>{}
                                        : splitChar(ff[2], ',');
                p.filters.push_back(std::move(filter));
            }
            presets.push_back(std::move(p));
        } else if (f[0] == "recent") {
            if (f.size() != 8) return false;
            RecentPlace r;
            auto id = unesc(f[1]), label = unesc(f[2]), path = unesc(f[3]);
            auto platform = platformFromString(f[4]);
            if (!id || !label || !path || !platform || !parseBool(f[5], r.pinned) ||
                !parseInt(f[6], r.lastUsedDay) || !parseInt(f[7], r.useCount))
                return false;
            r.id = *id; r.label = *label; r.path = *path; r.platform = *platform;
            recents.push_back(std::move(r));
            ++i;
        } else {
            return false;
        }
    }
    if (i + 1 != lines.size()) return false;
    if (!validateSet(presets, recents).empty()) return false;
    pushUndo();
    presets_ = std::move(presets);
    recents_ = std::move(recents);
    return true;
}

}  // namespace lumen::filedlg
