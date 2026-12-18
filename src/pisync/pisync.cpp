#include "lumen/pisync/pisync.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <set>

namespace lumen::pisync {
namespace {
std::string lower(std::string_view t) {
    std::string r; r.reserve(t.size());
    for (char c : t) r += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}
bool noControl(std::string_view t) {
    for (char c : t) if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) return false;
    return true;
}
bool validSlug(std::string_view t, std::size_t maxLen = 64) {
    if (t.empty() || t.size() > maxLen) return false;
    auto alnum = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    if (!alnum(t[0])) return false;
    for (char c : t) if (!alnum(c) && c != '-' && c != '_') return false;
    return true;
}
std::string esc(std::string_view t) {
    std::string r; const char* hex = "0123456789ABCDEF";
    for (char c : t) {
        auto u = static_cast<unsigned char>(c);
        if (c == '%' || c == '|' || c == ';' || u < 0x20 || u == 0x7f) {
            r += '%'; r += hex[u >> 4]; r += hex[u & 15];
        } else r += c;
    }
    return r;
}
std::optional<std::string> unesc(std::string_view t) {
    std::string r;
    auto hv = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (t[i] == '%') {
            if (i + 2 >= t.size()) return std::nullopt;
            int a = hv(t[i + 1]), b = hv(t[i + 2]);
            if (a < 0 || b < 0) return std::nullopt;
            r += static_cast<char>(a * 16 + b); i += 2;
        } else r += t[i];
    }
    return r;
}
std::vector<std::string> split(std::string_view t, char sep) {
    std::vector<std::string> r; std::size_t start = 0;
    while (true) {
        auto p = t.find(sep, start);
        if (p == std::string_view::npos) { r.emplace_back(t.substr(start)); break; }
        r.emplace_back(t.substr(start, p - start)); start = p + 1;
    }
    return r;
}
std::optional<long long> parseInt(std::string_view t) {
    if (t.empty() || t.size() > 12) return std::nullopt;
    long long v = 0; bool neg = false; std::size_t i = 0;
    if (t[0] == '-') { neg = true; i = 1; if (t.size() == 1) return std::nullopt; }
    for (; i < t.size(); ++i) {
        if (t[i] < '0' || t[i] > '9') return std::nullopt;
        v = v * 10 + (t[i] - '0');
    }
    return neg ? -v : v;
}
std::uint32_t fnv(std::string_view t) {
    std::uint32_t h = 2166136261u;
    for (char c : t) { h ^= static_cast<unsigned char>(c); h *= 16777619u; }
    return h;
}
std::string hex32(std::uint32_t v) {
    const char* hex = "0123456789abcdef"; std::string r(8, '0');
    for (int i = 7; i >= 0; --i) { r[static_cast<std::size_t>(i)] = hex[v & 15]; v >>= 4; }
    return r;
}
std::string csvCell(const std::string& t) {
    if (t.find_first_of(",\"\n") == std::string::npos) return t;
    std::string r = "\"";
    for (char c : t) { if (c == '"') r += "\"\""; else r += c; }
    return r + "\"";
}
} // namespace

std::string originName(Origin v) {
    switch (v) { case Origin::Pi: return "pi"; case Origin::Desktop: return "desktop";
                 case Origin::Imported: return "imported"; } return "pi";
}
std::optional<Origin> parseOrigin(std::string_view t) {
    auto s = lower(t);
    if (s == "pi") return Origin::Pi;
    if (s == "desktop") return Origin::Desktop;
    if (s == "imported") return Origin::Imported;
    return std::nullopt;
}
std::string kindName(Kind v) {
    switch (v) { case Kind::Full: return "full"; case Kind::Incremental: return "incremental";
                 case Kind::Checkpoint: return "checkpoint"; case Kind::Template: return "template"; }
    return "full";
}
std::optional<Kind> parseKind(std::string_view t) {
    auto s = lower(t);
    if (s == "full") return Kind::Full;
    if (s == "incremental") return Kind::Incremental;
    if (s == "checkpoint") return Kind::Checkpoint;
    if (s == "template") return Kind::Template;
    return std::nullopt;
}
std::string syncStateName(SyncState v) {
    switch (v) { case SyncState::LocalOnly: return "local-only"; case SyncState::Pending: return "pending";
                 case SyncState::Synced: return "synced"; case SyncState::Conflict: return "conflict";
                 case SyncState::Outdated: return "outdated"; } return "local-only";
}
std::optional<SyncState> parseSyncState(std::string_view t) {
    auto s = lower(t);
    if (s == "local-only") return SyncState::LocalOnly;
    if (s == "pending") return SyncState::Pending;
    if (s == "synced") return SyncState::Synced;
    if (s == "conflict") return SyncState::Conflict;
    if (s == "outdated") return SyncState::Outdated;
    return std::nullopt;
}
std::string planActionName(PlanAction v) {
    switch (v) { case PlanAction::Push: return "push"; case PlanAction::Pull: return "pull";
                 case PlanAction::Skip: return "skip"; case PlanAction::Conflict: return "conflict";
                 case PlanAction::Verify: return "verify"; } return "skip";
}
std::string issueCodeName(IssueCode c) {
    switch (c) {
        case IssueCode::BadId: return "bad-id"; case IssueCode::BadName: return "bad-name";
        case IssueCode::BadShowId: return "bad-show-id"; case IssueCode::BadChecksum: return "bad-checksum";
        case IssueCode::BadTag: return "bad-tag"; case IssueCode::DuplicateTag: return "duplicate-tag";
        case IssueCode::TooManyTags: return "too-many-tags"; case IssueCode::BadNotes: return "bad-notes";
        case IssueCode::DayOutOfRange: return "day-out-of-range";
        case IssueCode::RevisionOutOfRange: return "revision-out-of-range";
        case IssueCode::BaseRevisionOutOfRange: return "base-revision-out-of-range";
        case IssueCode::SizeOutOfRange: return "size-out-of-range";
        case IssueCode::ItemCountOutOfRange: return "item-count-out-of-range";
        case IssueCode::BuiltinNotTemplate: return "builtin-not-template";
        case IssueCode::TemplateKindMismatch: return "template-kind-mismatch";
        case IssueCode::SyncDayOutOfRange: return "sync-day-out-of-range";
        case IssueCode::DuplicateId: return "duplicate-id";
    } return "bad-id";
}
bool validChecksum(std::string_view t) {
    if (t.size() < 8 || t.size() > 32) return false;
    for (char c : t) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}
std::vector<Issue> validateSnapshot(const Snapshot& s) {
    std::vector<Issue> r;
    auto add = [&](IssueCode c, const char* f, const char* m) { r.push_back({c, f, m}); };
    if (!validSlug(s.id)) add(IssueCode::BadId, "id", "id must be a slug");
    if (s.name.empty() || s.name.size() > 80 || !noControl(s.name))
        add(IssueCode::BadName, "name", "name 1..80 chars, no control chars");
    if (!validSlug(s.showId)) add(IssueCode::BadShowId, "showId", "showId must be a slug");
    if (!validChecksum(s.checksum)) add(IssueCode::BadChecksum, "checksum", "8..32 lowercase hex");
    if (s.tags.size() > 16) add(IssueCode::TooManyTags, "tags", "at most 16 tags");
    std::set<std::string> seen;
    for (const auto& t : s.tags) {
        if (!validSlug(t, 32)) add(IssueCode::BadTag, "tags", "tag must be a slug");
        if (!seen.insert(t).second) add(IssueCode::DuplicateTag, "tags", "duplicate tag");
    }
    if (s.notes.size() > 240 || !noControl(s.notes)) add(IssueCode::BadNotes, "notes", "notes <=240");
    if (s.createdDay < 0 || s.createdDay > 100000) add(IssueCode::DayOutOfRange, "createdDay", "[0,100000]");
    if (s.revision < 1 || s.revision > 1000000) add(IssueCode::RevisionOutOfRange, "revision", "[1,1000000]");
    if (s.baseRevision < 0 || s.baseRevision > s.revision)
        add(IssueCode::BaseRevisionOutOfRange, "baseRevision", "[0,revision]");
    if (s.kind == Kind::Incremental && s.baseRevision >= s.revision && s.revision >= 1)
        add(IssueCode::BaseRevisionOutOfRange, "baseRevision", "incremental base < revision");
    if (s.sizeKb < 0 || s.sizeKb > 100000000) add(IssueCode::SizeOutOfRange, "sizeKb", "[0,100000000]");
    if (s.itemCount < 0 || s.itemCount > 1000000) add(IssueCode::ItemCountOutOfRange, "itemCount", "[0,1000000]");
    if (s.builtin && !s.isTemplate) add(IssueCode::BuiltinNotTemplate, "builtin", "builtin implies template");
    if (s.isTemplate != (s.kind == Kind::Template))
        add(IssueCode::TemplateKindMismatch, "kind", "template flag must match template kind");
    if (s.lastSyncDay < -1 || s.lastSyncDay > 100000)
        add(IssueCode::SyncDayOutOfRange, "lastSyncDay", "-1 or [0,100000]");
    if (s.syncState == SyncState::Synced && s.lastSyncDay < 0)
        add(IssueCode::SyncDayOutOfRange, "lastSyncDay", "synced needs a sync day");
    return r;
}
bool validSnapshot(const Snapshot& s) { return validateSnapshot(s).empty(); }
std::vector<std::pair<std::string, std::vector<Issue>>>
validateSet(const std::vector<Snapshot>& v) {
    std::vector<std::pair<std::string, std::vector<Issue>>> r;
    std::set<std::string> seen;
    for (const auto& s : v) {
        auto issues = validateSnapshot(s);
        if (!seen.insert(s.id).second)
            issues.push_back({IssueCode::DuplicateId, "id", "duplicate id in set"});
        if (!issues.empty()) r.emplace_back(s.id, std::move(issues));
    }
    return r;
}
std::vector<Snapshot> builtinTemplates() {
    auto mk = [](const char* id, const char* name, const char* sum,
                 std::vector<std::string> tags, const char* notes) {
        Snapshot s; s.id = id; s.name = name; s.showId = "template-show";
        s.origin = Origin::Pi; s.kind = Kind::Template; s.checksum = sum;
        s.tags = std::move(tags); s.notes = notes;
        s.isTemplate = true; s.builtin = true; s.verified = true;
        return s;
    };
    return {
        mk("tpl-nightly-full", "Nightly full backup", "a1b2c3d4", {"nightly", "full"}, "Full show snapshot, pinned by default"),
        mk("tpl-pre-show", "Pre-show checkpoint", "b2c3d4e5", {"pre-show", "checkpoint"}, "Checkpoint before doors"),
        mk("tpl-desktop-mirror", "Desktop mirror", "c3d4e5f6", {"mirror", "desktop"}, "Mirror the desktop copy to the Pi"),
        mk("tpl-minimal", "Minimal cues only", "d4e5f6a7", {"minimal"}, "Cues and patch only, small transfer"),
    };
}
std::vector<SyncPreset> builtinSyncPresets() {
    return {
        {"preset-bidirectional", "Bidirectional", SyncDirection::Bidirectional, false, true, 10},
        {"preset-pi-master", "Pi is master (push)", SyncDirection::PushOnly, false, true, 20},
        {"preset-desktop-master", "Desktop is master (pull)", SyncDirection::PullOnly, false, true, 20},
        {"preset-archive", "Archive incl. templates", SyncDirection::Bidirectional, true, true, 50},
    };
}

// ---- Registry core ----
std::optional<std::size_t> Registry::indexOf(std::string_view id) const {
    for (std::size_t i = 0; i < snapshots_.size(); ++i)
        if (snapshots_[i].id == id) return i;
    return std::nullopt;
}
const Snapshot* Registry::find(std::string_view id) const {
    auto i = indexOf(id); return i ? &snapshots_[*i] : nullptr;
}
Snapshot* Registry::findMut(std::string_view id) {
    auto i = indexOf(id); return i ? &snapshots_[*i] : nullptr;
}
std::vector<std::string> Registry::ids() const {
    std::vector<std::string> r; for (const auto& s : snapshots_) r.push_back(s.id); return r;
}
void Registry::pushSnapshot(std::vector<Snapshot> snap) {
    undo_.push_back(std::move(snap));
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
}
void Registry::pushHistory() { pushSnapshot(snapshots_); }
bool Registry::commitEdit(std::size_t index, Snapshot copy) {
    if (index >= snapshots_.size() || !validSnapshot(copy)) return false;
    if (copy == snapshots_[index]) return true; // no-op, no history
    pushHistory(); snapshots_[index] = std::move(copy); return true;
}
bool Registry::add(Snapshot s) {
    if (!validSnapshot(s) || find(s.id)) return false;
    pushHistory(); snapshots_.push_back(std::move(s)); return true;
}
bool Registry::remove(std::string_view id) {
    auto i = indexOf(id);
    if (!i || snapshots_[*i].locked) return false;
    pushHistory(); snapshots_.erase(snapshots_.begin() + static_cast<long>(*i)); return true;
}
bool Registry::rename(std::string_view id, std::string name) {
    auto i = indexOf(id); if (!i || snapshots_[*i].locked) return false;
    auto c = snapshots_[*i]; c.name = std::move(name); return commitEdit(*i, std::move(c));
}
bool Registry::duplicate(std::string_view id, std::string newId) {
    const Snapshot* s = find(id);
    if (!s || find(newId)) return false;
    Snapshot c = *s; c.id = std::move(newId); c.builtin = false; c.locked = false;
    if (c.isTemplate) { c.isTemplate = false; c.kind = Kind::Checkpoint; }
    return add(std::move(c));
}
bool Registry::setFavorite(std::string_view id, bool v) {
    auto i = indexOf(id); if (!i || snapshots_[*i].locked) return false;
    auto c = snapshots_[*i]; c.favorite = v; return commitEdit(*i, std::move(c));
}
bool Registry::setPinned(std::string_view id, bool v) {
    auto i = indexOf(id); if (!i || snapshots_[*i].locked) return false;
    auto c = snapshots_[*i]; c.pinned = v; return commitEdit(*i, std::move(c));
}
bool Registry::setLocked(std::string_view id, bool v) {
    auto i = indexOf(id); if (!i) return false;
    if (v && snapshots_[*i].locked) return true;
    auto c = snapshots_[*i]; c.locked = v;
    if (!validSnapshot(c)) return false;
    pushHistory(); snapshots_[*i] = std::move(c); return true;
}
bool Registry::setVerified(std::string_view id, bool v) {
    auto i = indexOf(id); if (!i || snapshots_[*i].locked) return false;
    auto c = snapshots_[*i]; c.verified = v; return commitEdit(*i, std::move(c));
}
bool Registry::setNotes(std::string_view id, std::string notes) {
    auto i = indexOf(id); if (!i || snapshots_[*i].locked) return false;
    auto c = snapshots_[*i]; c.notes = std::move(notes); return commitEdit(*i, std::move(c));
}
bool Registry::setTags(std::string_view id, std::vector<std::string> tags) {
    auto i = indexOf(id); if (!i || snapshots_[*i].locked) return false;
    auto c = snapshots_[*i]; c.tags = std::move(tags); return commitEdit(*i, std::move(c));
}
bool Registry::addTag(std::string_view id, std::string tag) {
    const Snapshot* s = find(id); if (!s) return false;
    auto tags = s->tags; tags.push_back(std::move(tag)); return setTags(id, std::move(tags));
}
bool Registry::removeTag(std::string_view id, std::string_view tag) {
    const Snapshot* s = find(id); if (!s) return false;
    std::vector<std::string> tags;
    for (const auto& t : s->tags) if (t != tag) tags.push_back(t);
    if (tags.size() == s->tags.size()) return false;
    return setTags(id, std::move(tags));
}
bool Registry::setSyncState(std::string_view id, SyncState state, int day) {
    auto i = indexOf(id); if (!i || snapshots_[*i].locked) return false;
    auto c = snapshots_[*i]; c.syncState = state;
    if (day >= 0) c.lastSyncDay = day;
    return commitEdit(*i, std::move(c));
}
bool Registry::markSynced(std::string_view id, int day) {
    if (day < 0) return false;
    return setSyncState(id, SyncState::Synced, day);
}
bool Registry::bumpRevision(std::string_view id, std::string checksum, int day) {
    auto i = indexOf(id); if (!i || snapshots_[*i].locked) return false;
    auto c = snapshots_[*i];
    c.baseRevision = c.revision; c.revision += 1;
    c.checksum = std::move(checksum); c.createdDay = day;
    c.verified = false; c.syncState = SyncState::Pending;
    if (c.kind == Kind::Template) return false;
    return commitEdit(*i, std::move(c));
}
bool Registry::move(std::string_view id, std::size_t newIndex) {
    auto i = indexOf(id);
    if (!i || newIndex >= snapshots_.size()) return false;
    if (*i == newIndex) return true;
    pushHistory();
    Snapshot s = snapshots_[*i];
    snapshots_.erase(snapshots_.begin() + static_cast<long>(*i));
    snapshots_.insert(snapshots_.begin() + static_cast<long>(newIndex), std::move(s));
    return true;
}
int Registry::loadTemplates() {
    int added = 0;
    for (auto& t : builtinTemplates()) if (!find(t.id)) {
        if (added == 0) pushHistory();
        snapshots_.push_back(std::move(t)); ++added;
    }
    return added;
}
bool Registry::instantiateTemplate(std::string_view templateId, std::string newId,
                                   std::string showId, int day, int revision) {
    const Snapshot* t = find(templateId);
    if (!t || !t->isTemplate || find(newId)) return false;
    Snapshot c = *t;
    c.id = std::move(newId); c.showId = std::move(showId);
    c.createdDay = day; c.revision = revision; c.baseRevision = 0;
    c.isTemplate = false; c.builtin = false; c.locked = false;
    c.kind = Kind::Full; c.syncState = SyncState::Pending; c.lastSyncDay = -1;
    return add(std::move(c));
}

// ---- Search / stats / batch ----
std::vector<std::string> Registry::search(const Filter& f) const {
    std::vector<const Snapshot*> hits;
    std::string q = lower(f.query), tag = lower(f.tag), show = lower(f.showId);
    for (const auto& s : snapshots_) {
        if (!q.empty()) {
            std::string hay = lower(s.id + " " + s.name + " " + s.showId + " " + s.notes + " " +
                                    originName(s.origin) + " " + kindName(s.kind) + " " +
                                    syncStateName(s.syncState));
            for (const auto& t : s.tags) hay += " " + t;
            if (hay.find(q) == std::string::npos) continue;
        }
        if (!tag.empty() && std::find(s.tags.begin(), s.tags.end(), tag) == s.tags.end()) continue;
        if (!show.empty() && lower(s.showId) != show) continue;
        if (f.origin && s.origin != *f.origin) continue;
        if (f.kind && s.kind != *f.kind) continue;
        if (f.syncState && s.syncState != *f.syncState) continue;
        if (f.favoritesOnly && !s.favorite) continue;
        if (f.templatesOnly && !s.isTemplate) continue;
        if (f.pinnedOnly && !s.pinned) continue;
        if (f.verifiedOnly && !s.verified) continue;
        if (s.revision < f.minRevision) continue;
        hits.push_back(&s);
    }
    if (f.sort != SortKey::Registry) {
        std::stable_sort(hits.begin(), hits.end(), [&](const Snapshot* a, const Snapshot* b) {
            int cmp = 0;
            switch (f.sort) {
                case SortKey::Name: cmp = lower(a->name).compare(lower(b->name)); break;
                case SortKey::Created: cmp = (a->createdDay > b->createdDay) - (a->createdDay < b->createdDay); break;
                case SortKey::Revision: cmp = (a->revision > b->revision) - (a->revision < b->revision); break;
                case SortKey::Size: cmp = (a->sizeKb > b->sizeKb) - (a->sizeKb < b->sizeKb); break;
                case SortKey::Show: cmp = a->showId.compare(b->showId); break;
                case SortKey::Registry: break;
            }
            if (cmp == 0) cmp = a->id.compare(b->id);
            return f.ascending ? cmp < 0 : cmp > 0;
        });
    } else if (!f.ascending) std::reverse(hits.begin(), hits.end());
    std::vector<std::string> r; for (auto* s : hits) r.push_back(s->id); return r;
}
std::vector<std::pair<std::string, int>> Registry::shows() const {
    std::map<std::string, int> m; for (const auto& s : snapshots_) m[s.showId]++;
    return {m.begin(), m.end()};
}
std::vector<std::pair<std::string, int>> Registry::tags() const {
    std::map<std::string, int> m;
    for (const auto& s : snapshots_) for (const auto& t : s.tags) m[t]++;
    return {m.begin(), m.end()};
}
Stats Registry::stats() const {
    Stats st; st.total = snapshots_.size();
    std::set<std::string> shows;
    const Snapshot* newest = nullptr; const Snapshot* largest = nullptr;
    for (const auto& s : snapshots_) {
        shows.insert(s.showId);
        st.templates += s.isTemplate; st.favorites += s.favorite; st.pinned += s.pinned;
        st.verified += s.verified; st.conflicts += s.syncState == SyncState::Conflict;
        st.pending += s.syncState == SyncState::Pending;
        st.synced += s.syncState == SyncState::Synced;
        st.totalSizeKb += s.sizeKb;
        st.highestRevision = std::max(st.highestRevision, s.revision);
        if (!newest || s.createdDay > newest->createdDay ||
            (s.createdDay == newest->createdDay && s.id < newest->id)) newest = &s;
        if (!largest || s.sizeKb > largest->sizeKb ||
            (s.sizeKb == largest->sizeKb && s.id < largest->id)) largest = &s;
    }
    st.shows = shows.size();
    if (newest) st.newestId = newest->id;
    if (largest) st.largestId = largest->id;
    return st;
}
std::vector<std::pair<std::string, std::vector<Issue>>> Registry::validateAll() const {
    return validateSet(snapshots_);
}
namespace {
template <typename Fn>
BatchResult batchImpl(Registry& reg, const std::vector<std::string>& ids, Fn fn) {
    BatchResult r; std::set<std::string> done;
    for (const auto& id : ids) {
        if (!done.insert(id).second) continue;
        const Snapshot* s = reg.find(id);
        if (!s) { ++r.missing; continue; }
        if (s->locked) { ++r.skippedLocked; continue; }
        Snapshot before = *s;
        if (fn(id) && reg.find(id) && !(*reg.find(id) == before)) ++r.changed;
        else if (!reg.find(id)) ++r.changed; // deleted
    }
    return r;
}
} // namespace
BatchResult Registry::batchSetFavorite(const std::vector<std::string>& ids, bool v) {
    return batchImpl(*this, ids, [&](const std::string& id) { return setFavorite(id, v); });
}
BatchResult Registry::batchSetPinned(const std::vector<std::string>& ids, bool v) {
    return batchImpl(*this, ids, [&](const std::string& id) { return setPinned(id, v); });
}
BatchResult Registry::batchAddTag(const std::vector<std::string>& ids, std::string tag) {
    return batchImpl(*this, ids, [&](const std::string& id) { return addTag(id, tag); });
}
BatchResult Registry::batchMarkSynced(const std::vector<std::string>& ids, int day) {
    return batchImpl(*this, ids, [&](const std::string& id) { return markSynced(id, day); });
}
BatchResult Registry::batchDelete(const std::vector<std::string>& ids) {
    return batchImpl(*this, ids, [&](const std::string& id) { return remove(id); });
}

// ---- Sync plan / conflicts ----
SyncPlan Registry::planSync(const std::vector<RemoteEntry>& remote,
                            SyncDirection direction, bool includeTemplates) const {
    SyncPlan plan;
    std::map<std::string, RemoteEntry> rem;
    for (const auto& e : remote) if (validSlug(e.id)) rem[e.id] = e;
    std::set<std::string> localIds;
    auto pushEntry = [&](PlanEntry e) {
        switch (e.action) {
            case PlanAction::Push: ++plan.push; break;
            case PlanAction::Pull: ++plan.pull; break;
            case PlanAction::Skip: ++plan.skip; break;
            case PlanAction::Conflict: ++plan.conflicts; break;
            case PlanAction::Verify: ++plan.verify; break;
        }
        plan.transferKb += e.transferKb;
        plan.entries.push_back(std::move(e));
    };
    for (const auto& s : snapshots_) {
        if (s.isTemplate && !includeTemplates) continue;
        localIds.insert(s.id);
        auto it = rem.find(s.id);
        if (it == rem.end()) {
            if (direction == SyncDirection::PullOnly)
                pushEntry({s.id, PlanAction::Skip, "local only, pull-only direction", 0});
            else pushEntry({s.id, PlanAction::Push, "not on desktop", s.sizeKb});
            continue;
        }
        const RemoteEntry& e = it->second;
        if (e.showId != s.showId)
            pushEntry({s.id, PlanAction::Conflict, "show mismatch with desktop", 0});
        else if (e.revision == s.revision && e.checksum == s.checksum) {
            if (!s.verified) pushEntry({s.id, PlanAction::Verify, "identical, integrity unverified", 0});
            else pushEntry({s.id, PlanAction::Skip, "identical revision and checksum", 0});
        } else if (e.revision == s.revision)
            pushEntry({s.id, PlanAction::Conflict, "same revision, different checksum", 0});
        else if (s.revision > e.revision) {
            if (direction == SyncDirection::PullOnly)
                pushEntry({s.id, PlanAction::Skip, "local newer, pull-only direction", 0});
            else pushEntry({s.id, PlanAction::Push, "local revision newer", s.sizeKb});
        } else {
            if (direction == SyncDirection::PushOnly)
                pushEntry({s.id, PlanAction::Skip, "desktop newer, push-only direction", 0});
            else pushEntry({s.id, PlanAction::Pull, "desktop revision newer", e.sizeKb});
        }
    }
    for (const auto& [id, e] : rem) {
        if (localIds.count(id)) continue;
        if (!validChecksum(e.checksum) || e.revision < 1)
            pushEntry({id, PlanAction::Conflict, "desktop entry invalid", 0});
        else if (direction == SyncDirection::PushOnly)
            pushEntry({id, PlanAction::Skip, "desktop only, push-only direction", 0});
        else pushEntry({id, PlanAction::Pull, "not on Pi", e.sizeKb});
    }
    std::sort(plan.entries.begin(), plan.entries.end(),
              [](const PlanEntry& a, const PlanEntry& b) { return a.id < b.id; });
    plan.feasible = plan.conflicts == 0;
    return plan;
}
bool Registry::resolveConflict(std::string_view id, const Snapshot& remote,
                               ConflictStrategy strategy, std::string newId) {
    auto i = indexOf(id);
    if (!i || snapshots_[*i].locked || remote.id != id || !validSnapshot(remote)) return false;
    switch (strategy) {
        case ConflictStrategy::KeepLocal: {
            auto c = snapshots_[*i];
            c.baseRevision = c.revision; c.revision = std::max(c.revision, remote.revision) + 1;
            if (c.kind == Kind::Template) return false;
            c.syncState = SyncState::Pending;
            return commitEdit(*i, std::move(c));
        }
        case ConflictStrategy::KeepRemote: {
            Snapshot c = remote; c.locked = snapshots_[*i].locked;
            c.syncState = SyncState::Synced;
            if (c.lastSyncDay < 0) c.lastSyncDay = c.createdDay;
            return commitEdit(*i, std::move(c));
        }
        case ConflictStrategy::KeepBoth: {
            if (newId.empty() || find(newId)) return false;
            Snapshot c = remote; c.id = std::move(newId); c.builtin = false; c.locked = false;
            c.origin = Origin::Desktop; c.syncState = SyncState::Conflict;
            auto local = snapshots_[*i]; local.syncState = SyncState::Conflict;
            if (!validSnapshot(c)) return false;
            pushHistory(); snapshots_[*i] = std::move(local);
            snapshots_.push_back(std::move(c)); return true;
        }
        case ConflictStrategy::Manual: {
            auto c = snapshots_[*i]; c.syncState = SyncState::Conflict;
            return commitEdit(*i, std::move(c));
        }
    }
    return false;
}

// ---- Restore / retention ----
RestoreCheck Registry::checkRestore(std::string_view id, std::string_view expectedShow,
                                    int currentRevision, int freeKb, int today,
                                    bool allowRollback) const {
    RestoreCheck r;
    const Snapshot* s = find(id);
    if (!s) { r.errors.push_back("snapshot not found"); return r; }
    if (s->isTemplate) r.errors.push_back("template cannot be restored directly");
    if (!expectedShow.empty() && s->showId != expectedShow)
        r.errors.push_back("show mismatch");
    if (!s->verified) r.errors.push_back("integrity not verified");
    if (!validChecksum(s->checksum)) r.errors.push_back("checksum invalid");
    if (freeKb >= 0 && s->sizeKb > freeKb) r.errors.push_back("insufficient free space");
    if (s->kind == Kind::Incremental && s->baseRevision < currentRevision)
        r.warnings.push_back("incremental base is behind current revision");
    if (s->revision < currentRevision) {
        if (allowRollback) r.warnings.push_back("rollback to older revision");
        else r.errors.push_back("rollback not allowed");
    }
    if (s->syncState == SyncState::Conflict) r.warnings.push_back("snapshot has a sync conflict");
    if (s->syncState == SyncState::Outdated) r.warnings.push_back("snapshot marked outdated");
    if (today - s->createdDay > 365) r.warnings.push_back("snapshot older than a year");
    r.ok = r.errors.empty();
    return r;
}
std::vector<std::string> Registry::restoreSteps(std::string_view id) const {
    const Snapshot* s = find(id);
    if (!s) return {};
    return {"verify checksum " + s->checksum,
            "snapshot current show as safety checkpoint",
            "restore " + s->id + " (revision " + std::to_string(s->revision) + ")",
            "validate patch and cue counts (" + std::to_string(s->itemCount) + " items)",
            "mark restored revision pending sync"};
}
std::vector<std::string> Registry::pruneSuggestions(int keepCount, int maxAgeDays, int today) const {
    std::vector<const Snapshot*> cand;
    for (const auto& s : snapshots_)
        if (!s.pinned && !s.locked && !s.isTemplate) cand.push_back(&s);
    std::sort(cand.begin(), cand.end(), [](const Snapshot* a, const Snapshot* b) {
        if (a->createdDay != b->createdDay) return a->createdDay < b->createdDay;
        return a->id < b->id;
    });
    std::set<std::string> out;
    long excess = static_cast<long>(cand.size()) - std::max(0, keepCount);
    for (long i = 0; i < excess; ++i) out.insert(cand[static_cast<std::size_t>(i)]->id);
    if (maxAgeDays >= 0)
        for (auto* s : cand) if (today - s->createdDay > maxAgeDays) out.insert(s->id);
    std::vector<std::string> r;
    for (auto* s : cand) if (out.count(s->id)) r.push_back(s->id);
    return r;
}

// ---- Report / codec / import-export ----
std::string Registry::report(ReportFormat format, const Filter& f) const {
    auto hitIds = search(f);
    std::string r;
    if (format == ReportFormat::Csv) r = "id,name,show,origin,kind,revision,size_kb,state,verified\n";
    else if (format == ReportFormat::Markdown)
        r = "| id | name | show | origin | kind | rev | size_kb | state |\n|---|---|---|---|---|---|---|---|\n";
    for (const auto& id : hitIds) {
        const Snapshot& s = *find(id);
        if (format == ReportFormat::Csv)
            r += csvCell(s.id) + "," + csvCell(s.name) + "," + csvCell(s.showId) + "," +
                 originName(s.origin) + "," + kindName(s.kind) + "," +
                 std::to_string(s.revision) + "," + std::to_string(s.sizeKb) + "," +
                 syncStateName(s.syncState) + "," + (s.verified ? "1" : "0") + "\n";
        else if (format == ReportFormat::Markdown)
            r += "| " + s.id + " | " + s.name + " | " + s.showId + " | " + originName(s.origin) +
                 " | " + kindName(s.kind) + " | " + std::to_string(s.revision) + " | " +
                 std::to_string(s.sizeKb) + " | " + syncStateName(s.syncState) + " |\n";
        else
            r += s.id + " | " + s.name + " | show " + s.showId + " | " + originName(s.origin) +
                 "/" + kindName(s.kind) + " | rev " + std::to_string(s.revision) + " | " +
                 std::to_string(s.sizeKb) + " KB | " + syncStateName(s.syncState) + "\n";
    }
    return r;
}
std::string Registry::encodeSnapshots(const std::vector<Snapshot>& v) {
    std::string body = "LUMEN-PISYNC/1\n" + std::to_string(v.size()) + "\n";
    for (const auto& s : v) {
        std::string tags;
        for (std::size_t i = 0; i < s.tags.size(); ++i) { if (i) tags += ";"; tags += esc(s.tags[i]); }
        auto b = [](bool x) { return x ? "1" : "0"; };
        body += esc(s.id) + "|" + esc(s.name) + "|" + esc(s.showId) + "|" + originName(s.origin) +
                "|" + kindName(s.kind) + "|" + std::to_string(s.createdDay) + "|" +
                std::to_string(s.revision) + "|" + std::to_string(s.baseRevision) + "|" +
                std::to_string(s.sizeKb) + "|" + std::to_string(s.itemCount) + "|" + s.checksum +
                "|" + tags + "|" + esc(s.notes) + "|" + b(s.verified) + "|" + b(s.pinned) + "|" +
                b(s.locked) + "|" + b(s.isTemplate) + "|" + b(s.builtin) + "|" + b(s.favorite) +
                "|" + syncStateName(s.syncState) + "|" + std::to_string(s.lastSyncDay) + "\n";
    }
    return body + "checksum|" + hex32(fnv(body)) + "\n";
}
std::optional<std::vector<Snapshot>> Registry::parseProfile(std::string_view text) {
    auto lines = split(text, '\n');
    while (!lines.empty() && lines.back().empty()) lines.pop_back();
    if (lines.size() < 3 || lines[0] != "LUMEN-PISYNC/1") return std::nullopt;
    auto count = parseInt(lines[1]);
    if (!count || *count < 0 || lines.size() != static_cast<std::size_t>(*count) + 3)
        return std::nullopt;
    std::string body;
    for (std::size_t i = 0; i + 1 < lines.size(); ++i) body += lines[i] + "\n";
    if (lines.back() != "checksum|" + hex32(fnv(body))) return std::nullopt;
    std::vector<Snapshot> out;
    for (long long n = 0; n < *count; ++n) {
        auto f = split(lines[static_cast<std::size_t>(n) + 2], '|');
        if (f.size() != 21) return std::nullopt;
        Snapshot s;
        auto id = unesc(f[0]), name = unesc(f[1]), show = unesc(f[2]), notes = unesc(f[12]);
        auto origin = parseOrigin(f[3]); auto kind = parseKind(f[4]);
        auto state = parseSyncState(f[19]);
        auto day = parseInt(f[5]), rev = parseInt(f[6]), base = parseInt(f[7]);
        auto size = parseInt(f[8]), items = parseInt(f[9]), syncDay = parseInt(f[20]);
        if (!id || !name || !show || !notes || !origin || !kind || !state || !day || !rev ||
            !base || !size || !items || !syncDay) return std::nullopt;
        s.id = *id; s.name = *name; s.showId = *show; s.notes = *notes;
        s.origin = *origin; s.kind = *kind; s.syncState = *state;
        s.createdDay = static_cast<int>(*day); s.revision = static_cast<int>(*rev);
        s.baseRevision = static_cast<int>(*base); s.sizeKb = static_cast<int>(*size);
        s.itemCount = static_cast<int>(*items); s.lastSyncDay = static_cast<int>(*syncDay);
        s.checksum = f[10];
        if (!f[11].empty()) for (const auto& t : split(f[11], ';')) {
            auto tag = unesc(t); if (!tag) return std::nullopt; s.tags.push_back(*tag);
        }
        auto bit = [&](std::size_t i, bool& dst) {
            if (f[i] == "0") dst = false; else if (f[i] == "1") dst = true; else return false;
            return true;
        };
        if (!bit(13, s.verified) || !bit(14, s.pinned) || !bit(15, s.locked) ||
            !bit(16, s.isTemplate) || !bit(17, s.builtin) || !bit(18, s.favorite))
            return std::nullopt;
        out.push_back(std::move(s));
    }
    if (!validateSet(out).empty()) return std::nullopt;
    return out;
}
std::string Registry::encode() const { return encodeSnapshots(snapshots_); }
bool Registry::decode(std::string_view text) {
    auto parsed = parseProfile(text);
    if (!parsed) return false;
    snapshots_ = std::move(*parsed); undo_.clear(); redo_.clear(); return true;
}
std::string Registry::exportText(const std::vector<std::string>& ids) const {
    if (ids.empty()) return encode();
    std::vector<Snapshot> v;
    for (const auto& id : ids) if (const Snapshot* s = find(id)) v.push_back(*s);
    return encodeSnapshots(v);
}
ImportResult Registry::importText(std::string_view text, MergePolicy policy) {
    ImportResult r;
    auto parsed = parseProfile(text);
    if (!parsed) { r.invalid = 1; return r; }
    auto before = snapshots_;
    for (auto s : *parsed) {
        auto i = indexOf(s.id);
        if (!i) { snapshots_.push_back(std::move(s)); ++r.added; continue; }
        if (policy == MergePolicy::SkipExisting) { ++r.skipped; continue; }
        if (policy == MergePolicy::ReplaceExisting) {
            if (snapshots_[*i].locked) { ++r.skipped; continue; }
            snapshots_[*i] = std::move(s); ++r.replaced; continue;
        }
        std::string base = s.id; int n = 2;
        while (find(s.id)) s.id = base + "-" + std::to_string(n++);
        if (!validSnapshot(s)) { ++r.skipped; continue; }
        snapshots_.push_back(std::move(s)); ++r.renamed;
    }
    if (r.added || r.replaced || r.renamed) pushSnapshot(std::move(before));
    return r;
}

// ---- A11y / undo / AI ----
std::vector<A11yNode> Registry::a11yNodes() const {
    std::vector<A11yNode> r;
    for (const auto& s : snapshots_)
        r.push_back({s.id, s.name, "listitem",
                     "show " + s.showId + ", revision " + std::to_string(s.revision) +
                         ", " + syncStateName(s.syncState),
                     true, s.favorite});
    return r;
}
std::string Registry::announce(std::string_view id) const {
    const Snapshot* s = find(id);
    if (!s) return "Snapshot not found";
    return s->name + ", show " + s->showId + ", revision " + std::to_string(s->revision) +
           ", " + std::to_string(s->sizeKb) + " kilobytes, " + syncStateName(s->syncState) +
           (s->verified ? ", verified" : ", not verified");
}
bool Registry::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snapshots_); snapshots_ = undo_.back(); undo_.pop_back(); return true;
}
bool Registry::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snapshots_); snapshots_ = redo_.back(); redo_.pop_back(); return true;
}
Intent Registry::proposeSync(std::string_view id) const {
    Intent in; in.snapshotId = std::string(id);
    const Snapshot* s = find(id);
    if (!s || s->isTemplate) { in.explanation = "snapshot missing or template"; return in; }
    if (s->syncState == SyncState::Conflict) { in.explanation = "resolve the conflict first"; return in; }
    in.valid = true;
    in.confidence = s->verified ? 0.95 : 0.6;
    in.explanation = "preview sync of revision " + std::to_string(s->revision) +
                     " with desktop; confirmation required, no transport in demo";
    return in;
}
Intent Registry::proposeRestore(std::string_view id, int currentRevision) const {
    Intent in; in.snapshotId = std::string(id);
    const Snapshot* s = find(id);
    if (!s) { in.explanation = "snapshot not found"; return in; }
    auto check = checkRestore(id, s->showId, currentRevision, -1, s->createdDay, true);
    in.valid = check.ok;
    in.confidence = check.ok ? (check.warnings.empty() ? 0.95 : 0.7) : 0.0;
    in.explanation = check.ok ? "restore preview ready; safety checkpoint first"
                              : "restore blocked: " + check.errors.front();
    return in;
}

} // namespace lumen::pisync
