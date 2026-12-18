// Catalog workspace depth (S05.01). See catalog_depth.hpp.
#include "lumen/fixtures/catalog_depth.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

#include "lumen/fixtures/ofl.hpp"

namespace lumen::fixtures {
namespace {

bool fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool validTag(const std::string& tag) {
    if (tag.empty() || tag.size() > 32) return false;
    for (char c : tag)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_'))
            return false;
    return true;
}
bool hasControl(const std::string& s) {
    for (char c : s)
        if (static_cast<unsigned char>(c) < 0x20) return true;
    return false;
}
std::string esc(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\t') out += "\\t";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out += c;
    }
    return out;
}
std::string unesc(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const char n = s[++i];
            out += n == 't' ? '\t' : n == 'n' ? '\n' : n == 'r' ? '\r' : n;
        } else out += s[i];
    }
    return out;
}
std::vector<std::string> splitTab(const std::string& line) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t at = line.find('\t', start);
        parts.push_back(unesc(line.substr(start, at == std::string::npos
                                                      ? std::string::npos
                                                      : at - start)));
        if (at == std::string::npos) break;
        start = at + 1;
    }
    return parts;
}
std::vector<std::string> splitCsv(const std::string& s) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= s.size()) {
        const std::size_t at = s.find(',', start);
        const std::string part = trim(s.substr(
            start, at == std::string::npos ? std::string::npos : at - start));
        if (!part.empty()) out.push_back(part);
        if (at == std::string::npos) break;
        start = at + 1;
    }
    return out;
}
std::string join(const std::vector<std::string>& v, const std::string& sep) {
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) out += sep;
        out += v[i];
    }
    return out;
}
std::string csvCell(const std::string& s) {
    if (s.find_first_of(",\"\n") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) out += c == '"' ? "\"\"" : std::string(1, c);
    return out + "\"";
}
bool credentialLike(const std::string& text) {
    const std::string low = lower(text);
    for (const char* key : {"password=", "secret=", "token=", "api-key=",
                            "apikey=", "credential=", "blackout=",
                            "output-enabled=", "output_enabled="})
        if (low.find(key) != std::string::npos) return true;
    return false;
}
const std::vector<SavedSearch>& factorySearches() {
    static const std::vector<SavedSearch> kFactory = {
        {"Template: moving heads", "", "Moving Head", "", "", 0, 0.0, 0, true},
        {"Template: pixel fixtures", "", "", "", "ColorAdd_R", 0, 0.0, 0, true},
        {"Template: compact <=16ch", "", "", "", "", 16, 0.0, 3, true},
        {"Template: bright >=10000lm", "", "", "", "", 0, 10000.0, 5, true},
    };
    return kFactory;
}

} // namespace

CatalogWorkspace::CatalogWorkspace(std::vector<FixtureDefinition> library)
    : library_(std::move(library)) {
    overlays_.resize(library_.size());
    for (std::size_t i = 0; i < library_.size(); ++i) {
        order_.push_back(library_[i].displayName());
        overlays_[i].locked = library_[i].provenance.original;
        overlays_[i].userFixture = !library_[i].provenance.original;
    }
}

CatalogWorkspace::CatalogWorkspace(const CatalogWorkspace& other)
    : library_(other.library_), order_(other.order_),
      overlays_(other.overlays_), searches_(other.searches_) {}
CatalogWorkspace& CatalogWorkspace::operator=(const CatalogWorkspace& other) {
    if (this != &other) {
        library_ = other.library_;
        order_ = other.order_;
        overlays_ = other.overlays_;
        searches_ = other.searches_;
        browserCache_.reset();
    }
    return *this;
}
CatalogWorkspace::CatalogWorkspace(CatalogWorkspace&& other) noexcept
    : library_(std::move(other.library_)), order_(std::move(other.order_)),
      overlays_(std::move(other.overlays_)),
      searches_(std::move(other.searches_)) {}
CatalogWorkspace& CatalogWorkspace::operator=(
    CatalogWorkspace&& other) noexcept {
    if (this != &other) {
        library_ = std::move(other.library_);
        order_ = std::move(other.order_);
        overlays_ = std::move(other.overlays_);
        searches_ = std::move(other.searches_);
        browserCache_.reset();
    }
    return *this;
}
const FixtureBrowser& CatalogWorkspace::browser() const {
    if (!browserCache_) browserCache_.emplace(&library_);
    return *browserCache_;
}

std::size_t CatalogWorkspace::indexOf(const std::string& id) const {
    // Allocation-free displayName comparison: batch/report over the
    // full 700-fixture catalog must not allocate per lookup.
    for (std::size_t i = 0; i < library_.size(); ++i) {
        const FixtureDefinition& f = library_[i];
        if (f.manufacturer.empty()) {
            if (f.model == id) return i;
        } else if (f.model.empty()) {
            if (f.manufacturer == id) return i;
        } else if (f.manufacturer.size() + 1 + f.model.size() == id.size() &&
                   id.compare(0, f.manufacturer.size(), f.manufacturer) == 0 &&
                   id[f.manufacturer.size()] == ' ' &&
                   id.compare(f.manufacturer.size() + 1, f.model.size(),
                              f.model) == 0) {
            return i;
        }
    }
    return library_.size();
}
bool CatalogWorkspace::contains(const std::string& id) const {
    return indexOf(id) < library_.size();
}
std::vector<std::string> CatalogWorkspace::manufacturers() const {
    return browser().manufacturers();
}
std::vector<std::string> CatalogWorkspace::categories() const {
    return browser().categories();
}

CatalogEntry CatalogWorkspace::makeEntry(std::size_t index, double score) const {
    const FixtureDefinition& f = library_[index];
    const Overlay& o = overlays_[index];
    CatalogEntry e;
    e.id = f.displayName();
    e.manufacturer = f.manufacturer;
    e.model = f.model;
    e.categories = f.categories;
    e.modeCount = static_cast<int>(f.modes.size());
    e.minFootprint = f.minFootprint();
    e.maxFootprint = f.maxFootprint();
    e.lumens = f.physical.lumens;
    e.powerW = f.physical.powerW;
    e.weightKg = f.physical.weightKg;
    e.attributes = f.distinctAttributes();
    e.favorite = o.favorite;
    e.locked = o.locked;
    e.userFixture = o.userFixture;
    e.tags = o.tags;
    e.note = o.note;
    e.usage = o.usage;
    e.teachAccepted = o.teachAccepted;
    e.teachRejected = o.teachRejected;
    e.teachEdited = o.teachEdited;
    e.score = score;
    return e;
}
std::optional<CatalogEntry> CatalogWorkspace::entry(const std::string& id) const {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return std::nullopt;
    return makeEntry(i, 0.0);
}

CatalogStats CatalogWorkspace::stats() const {
    CatalogStats s;
    s.fixtures = static_cast<int>(library_.size());
    std::set<std::string> mans, cats, tags, seen;
    for (std::size_t i = 0; i < library_.size(); ++i) {
        const FixtureDefinition& f = library_[i];
        const Overlay& o = overlays_[i];
        s.modes += static_cast<int>(f.modes.size());
        mans.insert(f.manufacturer);
        for (const auto& c : f.categories) {
            cats.insert(c);
            if (!isKnownOflCategory(c))
                s.issues.push_back("unknown category '" + c + "': " + f.displayName());
        }
        for (const auto& t : o.tags) tags.insert(t);
        if (o.favorite) ++s.favorites;
        if (o.locked) ++s.locked;
        if (o.userFixture) ++s.userFixtures;
        s.usageTotal += o.usage;
        s.teachAccepted += o.teachAccepted;
        s.teachRejected += o.teachRejected;
        s.teachEdited += o.teachEdited;
        if (!seen.insert(f.displayName()).second)
            s.issues.push_back("duplicate fixture id: " + f.displayName());
        if (f.modes.empty())
            s.issues.push_back("no modes: " + f.displayName());
        for (const auto& m : f.modes) {
            if (m.footprint() < 1 || m.footprint() > 512)
                s.issues.push_back("mode footprint out of 1..512: " +
                                   f.displayName() + " / " + m.name);
            for (const auto& key : m.channels)
                if (key && !f.channel(*key))
                    s.issues.push_back("mode references missing channel '" + *key +
                                       "': " + f.displayName() + " / " + m.name);
        }
        if (!f.physical.powerW || !f.physical.weightKg)
            s.issues.push_back("missing physical power/weight: " + f.displayName());
    }
    s.manufacturers = static_cast<int>(mans.size());
    s.categories = static_cast<int>(cats.size());
    s.tags = static_cast<int>(tags.size());
    s.savedSearches = static_cast<int>(searches_.size());
    return s;
}

CatalogPage CatalogWorkspace::search(const CatalogQuery& query) const {
    // Delegate fuzzy text/facets to the real browser, paging through
    // all matches (pageSize cap 500) so overlay filters/sorts and
    // pagination here see the complete result set.
    BrowserQuery bq = query.browser;
    bq.pageSize = 500;
    bq.page = 0;
    switch (query.sort) {
        case CatalogSort::NameAsc: bq.sort = BrowserSort::NameAsc; break;
        case CatalogSort::ManufacturerAsc: bq.sort = BrowserSort::ManufacturerAsc; break;
        case CatalogSort::FootprintAsc: bq.sort = BrowserSort::FootprintAsc; break;
        case CatalogSort::FootprintDesc: bq.sort = BrowserSort::FootprintDesc; break;
        case CatalogSort::LumensDesc: bq.sort = BrowserSort::LumensDesc; break;
        case CatalogSort::PowerAsc: bq.sort = BrowserSort::PowerAsc; break;
        default: bq.sort = BrowserSort::Relevance; break;
    }
    const FixtureBrowser& browser = this->browser();
    std::vector<CatalogEntry> all;
    while (true) {
        const BrowserResult r = browser.search(bq);
        for (const auto& hit : r.hits) {
            const std::size_t i = static_cast<std::size_t>(
                hit.fixture - library_.data());
            CatalogEntry e = makeEntry(i, hit.score);
            if (query.favoritesOnly && !e.favorite) continue;
            if (query.lockedOnly && !e.locked) continue;
            if (query.userOnly && !e.userFixture) continue;
            if (!query.tag.empty() &&
                std::find(e.tags.begin(), e.tags.end(), query.tag) == e.tags.end())
                continue;
            all.push_back(std::move(e));
        }
        if (r.page + 1 >= r.pageCount || r.pageCount == 0) break;
        bq.page = r.page + 1;
    }
    if (query.sort == CatalogSort::RegistryOrder) {
        std::map<std::string, std::size_t> pos;
        for (std::size_t i = 0; i < order_.size(); ++i) pos[order_[i]] = i;
        std::stable_sort(all.begin(), all.end(), [&](const CatalogEntry& a,
                                                     const CatalogEntry& b) {
            return pos[a.id] < pos[b.id];
        });
    } else if (query.sort == CatalogSort::FavoriteFirst) {
        std::stable_sort(all.begin(), all.end(),
                         [](const CatalogEntry& a, const CatalogEntry& b) {
                             if (a.favorite != b.favorite) return a.favorite;
                             return a.score > b.score;
                         });
    }
    CatalogPage page;
    page.total = static_cast<int>(all.size());
    const int pageSize = std::clamp(query.browser.pageSize, 1, 500);
    page.pageCount = page.total == 0 ? 0 : (page.total + pageSize - 1) / pageSize;
    page.page = page.pageCount == 0
                    ? 0
                    : std::clamp(query.browser.page, 0, page.pageCount - 1);
    const int begin = page.page * pageSize;
    const int end = std::min(page.total, begin + pageSize);
    for (int i = begin; i < end; ++i) page.entries.push_back(all[i]);
    return page;
}

FinderResult CatalogWorkspace::find(const UnknownFixture& unknown,
                                    int maxCandidates) const {
    return findFixture(library_, unknown, maxCandidates);
}

// ------------------------------------------------------------ mutations
bool CatalogWorkspace::setFavorite(const std::string& id, bool value,
                                   std::string* error) {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return fail(error, "fixture not found: " + id);
    overlays_[i].favorite = value;
    return true;
}
bool CatalogWorkspace::setLocked(const std::string& id, bool value,
                                 std::string* error) {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return fail(error, "fixture not found: " + id);
    if (!value && library_[i].provenance.original)
        return fail(error, "catalog original stays locked: " + id);
    overlays_[i].locked = value;
    return true;
}
bool CatalogWorkspace::addTag(const std::string& id, const std::string& tag,
                              std::string* error) {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return fail(error, "fixture not found: " + id);
    const std::string t = lower(trim(tag));
    if (!validTag(t))
        return fail(error, "invalid tag (a-z0-9-_ , max 32): " + tag);
    auto& tags = overlays_[i].tags;
    if (std::find(tags.begin(), tags.end(), t) == tags.end()) {
        tags.push_back(t);
        std::sort(tags.begin(), tags.end());
    }
    return true;
}
bool CatalogWorkspace::removeTag(const std::string& id, const std::string& tag,
                                 std::string* error) {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return fail(error, "fixture not found: " + id);
    auto& tags = overlays_[i].tags;
    tags.erase(std::remove(tags.begin(), tags.end(), lower(trim(tag))), tags.end());
    return true;
}
bool CatalogWorkspace::setNote(const std::string& id, const std::string& note,
                               std::string* error) {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return fail(error, "fixture not found: " + id);
    if (note.size() > 240 || hasControl(note))
        return fail(error, "note too long or control characters (max 240)");
    if (credentialLike(note))
        return fail(error, "note refused: credential/output assignment");
    overlays_[i].note = note;
    return true;
}
bool CatalogWorkspace::move(const std::string& id, int newIndex,
                            std::string* error) {
    const auto it = std::find(order_.begin(), order_.end(), id);
    if (it == order_.end()) return fail(error, "fixture not found: " + id);
    const int from = static_cast<int>(it - order_.begin());
    const int to = std::clamp(newIndex, 0, static_cast<int>(order_.size()) - 1);
    if (from == to) return true;
    order_.erase(it);
    order_.insert(order_.begin() + to, id);
    return true;
}
bool CatalogWorkspace::duplicate(const std::string& id,
                                 const std::string& newModel,
                                 std::string* error) {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return fail(error, "fixture not found: " + id);
    const std::string model = trim(newModel);
    if (model.empty() || model.size() > 80 || hasControl(model))
        return fail(error, "invalid new model name");
    FixtureDefinition copy = library_[i];
    copy.model = model;
    copy.provenance.original = false;
    copy.provenance.source = "user duplicate of " + id;
    copy.provenance.license = "";
    if (contains(copy.displayName()))
        return fail(error, "duplicate fixture id: " + copy.displayName());
    library_.push_back(std::move(copy));
    Overlay o;
    o.userFixture = true;
    o.locked = false;
    o.tags = overlays_[i].tags;
    overlays_.push_back(std::move(o));
    order_.push_back(library_.back().displayName());
    browserCache_.reset();
    return true;
}
bool CatalogWorkspace::remove(const std::string& id, std::string* error) {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return fail(error, "fixture not found: " + id);
    if (!overlays_[i].userFixture || library_[i].provenance.original)
        return fail(error, "catalog original cannot be removed: " + id);
    if (overlays_[i].locked)
        return fail(error, "fixture is locked: " + id);
    library_.erase(library_.begin() + static_cast<long>(i));
    overlays_.erase(overlays_.begin() + static_cast<long>(i));
    order_.erase(std::remove(order_.begin(), order_.end(), id), order_.end());
    browserCache_.reset();
    return true;
}
bool CatalogWorkspace::renameUser(const std::string& id,
                                  const std::string& newModel,
                                  std::string* error) {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return fail(error, "fixture not found: " + id);
    if (!overlays_[i].userFixture || library_[i].provenance.original)
        return fail(error, "catalog original cannot be renamed: " + id);
    if (overlays_[i].locked)
        return fail(error, "fixture is locked: " + id);
    const std::string model = trim(newModel);
    if (model.empty() || model.size() > 80 || hasControl(model))
        return fail(error, "invalid new model name");
    const std::string oldId = library_[i].displayName();
    const std::string newId = library_[i].manufacturer.empty()
                                  ? model
                                  : library_[i].manufacturer + " " + model;
    if (newId != oldId && contains(newId))
        return fail(error, "duplicate fixture id: " + newId);
    library_[i].model = model;
    for (auto& o : order_)
        if (o == oldId) o = newId;
    browserCache_.reset(); // in-place rename: index text is stale
    return true;
}

BatchResult CatalogWorkspace::batch(const std::string& op,
                                    const std::vector<std::string>& ids,
                                    const std::string& value,
                                    std::string* error) {
    BatchResult r;
    r.op = op;
    const std::set<std::string> known = {"favorite", "unfavorite", "add-tag",
                                         "remove-tag", "delete", "lock", "unlock"};
    if (!known.count(op)) {
        fail(error, "unknown batch op: " + op);
        return r;
    }
    if ((op == "add-tag" || op == "remove-tag") && !validTag(lower(trim(value)))) {
        fail(error, "invalid tag (a-z0-9-_ , max 32): " + value);
        return r;
    }
    r.valid = true;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue; // dedupe, counted once
        const std::size_t i = indexOf(id);
        if (i >= library_.size()) { ++r.missing; continue; }
        std::string err;
        bool ok = false;
        if (op == "favorite") ok = setFavorite(id, true, &err);
        else if (op == "unfavorite") ok = setFavorite(id, false, &err);
        else if (op == "add-tag") ok = addTag(id, value, &err);
        else if (op == "remove-tag") ok = removeTag(id, value, &err);
        else if (op == "lock") ok = setLocked(id, true, &err);
        else if (op == "unlock") {
            if (library_[i].provenance.original) { ++r.skippedLocked; continue; }
            ok = setLocked(id, false, &err);
        } else if (op == "delete") {
            if (!overlays_[i].userFixture || overlays_[i].locked) {
                ++r.skippedLocked;
                continue;
            }
            ok = remove(id, &err);
        }
        if (ok) ++r.changed;
        else ++r.invalid;
    }
    return r;
}

// -------------------------------------------------------- saved searches
std::vector<SavedSearch> CatalogWorkspace::savedSearches() const {
    std::vector<SavedSearch> out = factorySearches();
    out.insert(out.end(), searches_.begin(), searches_.end());
    return out;
}
bool CatalogWorkspace::saveSearch(const SavedSearch& search, std::string* error) {
    const std::string name = trim(search.name);
    if (name.empty() || name.size() > 60 || hasControl(name))
        return fail(error, "invalid saved-search name");
    if (search.maxChannels < 0 || search.maxChannels > 512 ||
        search.minLumens < 0 || search.sort < 0 || search.sort > 8)
        return fail(error, "saved-search values out of range");
    for (const auto& f : factorySearches())
        if (f.name == name)
            return fail(error, "factory template name is reserved: " + name);
    SavedSearch s = search;
    s.name = name;
    s.factory = false;
    for (auto& existing : searches_)
        if (existing.name == name) { existing = s; return true; }
    searches_.push_back(std::move(s));
    return true;
}
bool CatalogWorkspace::removeSearch(const std::string& name, std::string* error) {
    for (const auto& f : factorySearches())
        if (f.name == name)
            return fail(error, "factory template cannot be removed: " + name);
    const auto it = std::find_if(searches_.begin(), searches_.end(),
                                 [&](const SavedSearch& s) { return s.name == name; });
    if (it == searches_.end())
        return fail(error, "saved search not found: " + name);
    searches_.erase(it);
    return true;
}
std::optional<CatalogQuery> CatalogWorkspace::queryForSearch(
    const std::string& name) const {
    for (const auto& s : savedSearches()) {
        if (s.name != name) continue;
        CatalogQuery q;
        q.browser.text = s.text;
        if (!s.category.empty()) q.browser.categories = {s.category};
        if (!s.manufacturer.empty()) q.browser.manufacturers = {s.manufacturer};
        if (!s.attribute.empty()) q.browser.attributes = {s.attribute};
        if (s.maxChannels > 0) q.browser.maxChannels = s.maxChannels;
        if (s.minLumens > 0) q.browser.minLumens = s.minLumens;
        q.sort = static_cast<CatalogSort>(std::clamp(s.sort, 0, 8));
        return q;
    }
    return std::nullopt;
}

// --------------------------------------------------------- import/export
std::string CatalogWorkspace::exportFixtureJson(const std::string& id,
                                                std::string* error) const {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) {
        fail(error, "fixture not found: " + id);
        return "";
    }
    return exportUniversalJson(library_[i]);
}

CatalogImportResult CatalogWorkspace::importFixtureJson(const std::string& text,
                                                        ImportPolicy policy) {
    CatalogImportResult r;
    if (credentialLike(text)) {
        r.errors.push_back("import refused: credential/output assignment");
        return r;
    }
    ImportResult parsed = importUniversalJson(text);
    if (!parsed.ok()) parsed = parseOflJson(text);
    if (!parsed.ok()) {
        r.errors = parsed.errors.empty()
                       ? std::vector<std::string>{"unrecognised fixture JSON"}
                       : parsed.errors;
        return r;
    }
    FixtureDefinition fixture = *parsed.fixture;
    // Imported definitions are user data, never catalog originals.
    fixture.provenance.original = false;
    if (fixture.provenance.source.empty())
        fixture.provenance.source = "user import";
    if (fixture.manufacturer.empty() || fixture.model.empty() ||
        fixture.modes.empty()) {
        r.errors.push_back("imported fixture needs manufacturer, model, modes");
        return r;
    }
    const std::string id = fixture.displayName();
    const std::size_t existing = indexOf(id);
    if (existing < library_.size()) {
        if (policy == ImportPolicy::Reject) {
            r.errors.push_back("duplicate fixture id: " + id);
            return r;
        }
        if (policy == ImportPolicy::Skip) {
            r.valid = true;
            r.skipped = 1;
            return r;
        }
        if (policy == ImportPolicy::ReplaceUnlocked) {
            if (!overlays_[existing].userFixture || overlays_[existing].locked) {
                r.errors.push_back("cannot replace locked/original fixture: " + id);
                return r;
            }
            library_[existing] = std::move(fixture);
            browserCache_.reset();
            r.valid = true;
            r.replaced = 1;
            return r;
        }
        // RenameIncoming: suffix the model until unique.
        for (int n = 2;; ++n) {
            FixtureDefinition renamed = fixture;
            renamed.model += " (" + std::to_string(n) + ")";
            if (!contains(renamed.displayName())) {
                fixture = std::move(renamed);
                r.renamed = 1;
                break;
            }
        }
    }
    library_.push_back(std::move(fixture));
    Overlay o;
    o.userFixture = true;
    overlays_.push_back(o);
    order_.push_back(library_.back().displayName());
    browserCache_.reset();
    r.valid = true;
    r.added = 1;
    return r;
}

std::string CatalogWorkspace::exportOverlay() const { return encode(); }

CatalogImportResult CatalogWorkspace::importOverlay(const std::string& text,
                                                    ImportPolicy policy) {
    CatalogImportResult r;
    if (credentialLike(text)) {
        r.errors.push_back("import refused: credential/output assignment");
        return r;
    }
    // Merge on a candidate: decode into a copy, then apply policy
    // per overlay entry so a bad payload changes nothing.
    CatalogWorkspace candidate = *this;
    std::string err;
    if (!candidate.decode(text, &err)) {
        r.errors.push_back(err);
        return r;
    }
    CatalogWorkspace merged = *this;
    for (std::size_t i = 0; i < candidate.library_.size(); ++i) {
        const std::string id = candidate.library_[i].displayName();
        const std::size_t at = merged.indexOf(id);
        if (at >= merged.library_.size()) {
            merged.library_.push_back(candidate.library_[i]);
            merged.overlays_.push_back(candidate.overlays_[i]);
            merged.order_.push_back(id);
            ++r.added;
            continue;
        }
        const bool differs =
            merged.overlays_[at].favorite != candidate.overlays_[i].favorite ||
            merged.overlays_[at].tags != candidate.overlays_[i].tags ||
            merged.overlays_[at].note != candidate.overlays_[i].note;
        if (!differs) { ++r.skipped; continue; }
        if (policy == ImportPolicy::Reject) {
            r.errors.push_back("overlay conflict: " + id);
            r.added = 0;
            return r; // merged discarded: atomic
        }
        if (policy == ImportPolicy::Skip) { ++r.skipped; continue; }
        // ReplaceUnlocked / RenameIncoming: overlay is operator data,
        // replacing it never mutates a locked definition.
        merged.overlays_[at].favorite = candidate.overlays_[i].favorite;
        merged.overlays_[at].tags = candidate.overlays_[i].tags;
        merged.overlays_[at].note = candidate.overlays_[i].note;
        ++r.replaced;
    }
    for (const auto& s : candidate.searches_) {
        bool exists = false;
        for (const auto& own : merged.searches_)
            if (own.name == s.name) exists = true;
        if (!exists) merged.searches_.push_back(s);
    }
    *this = std::move(merged);
    r.valid = true;
    return r;
}

std::string CatalogWorkspace::report(int format,
                                     const std::vector<std::string>& ids) const {
    std::vector<CatalogEntry> rows;
    const std::vector<std::string>& use = ids.empty() ? order_ : ids;
    std::map<std::string, std::size_t> byId;
    for (std::size_t i = 0; i < library_.size(); ++i)
        byId[library_[i].displayName()] = i;
    for (const auto& id : use) {
        const auto it = byId.find(id);
        if (it != byId.end()) rows.push_back(makeEntry(it->second, 0.0));
    }
    std::ostringstream out;
    if (format == 1) {
        out << "id,manufacturer,model,categories,modes,min_ch,max_ch,lumens,"
               "power_w,weight_kg,favorite,locked,user,tags,usage\n";
        for (const auto& e : rows)
            out << csvCell(e.id) << ',' << csvCell(e.manufacturer) << ','
                << csvCell(e.model) << ',' << csvCell(join(e.categories, ";"))
                << ',' << e.modeCount << ',' << e.minFootprint << ','
                << e.maxFootprint << ','
                << (e.lumens ? std::to_string(static_cast<long long>(*e.lumens)) : "")
                << ',' << (e.powerW ? std::to_string(*e.powerW) : "") << ','
                << (e.weightKg ? std::to_string(*e.weightKg) : "") << ','
                << (e.favorite ? 1 : 0) << ',' << (e.locked ? 1 : 0) << ','
                << (e.userFixture ? 1 : 0) << ',' << csvCell(join(e.tags, ";"))
                << ',' << e.usage << '\n';
    } else if (format == 2) {
        out << "| Fixture | Modes | Ch | Lumens | W | Fav | Tags |\n"
               "|---|---|---|---|---|---|---|\n";
        for (const auto& e : rows)
            out << "| " << e.id << " | " << e.modeCount << " | "
                << e.minFootprint << "-" << e.maxFootprint << " | "
                << (e.lumens ? std::to_string(static_cast<long long>(*e.lumens)) : "?")
                << " | " << (e.powerW ? std::to_string(static_cast<long long>(*e.powerW)) : "?")
                << " | " << (e.favorite ? "yes" : "") << " | "
                << join(e.tags, ",") << " |\n";
    } else {
        const CatalogStats s = stats();
        out << "LUMEN catalog report: " << rows.size() << " of " << s.fixtures
            << " fixtures, " << s.modes << " modes, " << s.manufacturers
            << " manufacturers, favorites " << s.favorites << ", user "
            << s.userFixtures << ", issues " << s.issues.size() << "\n";
        for (const auto& e : rows)
            out << (e.favorite ? "* " : "  ") << e.id << " · "
                << join(e.categories, "/") << " · " << e.modeCount
                << " modes " << e.minFootprint << "-" << e.maxFootprint
                << "ch · " << (e.locked ? "locked" : "user")
                << (e.tags.empty() ? "" : " · tags " + join(e.tags, ","))
                << "\n";
    }
    return out.str();
}

// ---------------------------------------------------------------- AI hooks
CatalogIntent CatalogWorkspace::propose(const CatalogNeed& need) const {
    CatalogQuery q;
    q.browser.text = need.text;
    if (!need.category.empty()) q.browser.categories = {need.category};
    if (!need.attribute.empty()) q.browser.attributes = {need.attribute};
    if (need.maxChannels > 0) q.browser.maxChannels = need.maxChannels;
    if (need.minLumens > 0) q.browser.minLumens = need.minLumens;
    if (need.maxPowerW > 0) q.browser.maxPowerW = need.maxPowerW;
    q.browser.movingHeadsOnly = need.movingHeadsOnly;
    q.browser.pixelFixturesOnly = need.pixelOnly;
    q.browser.pageSize = 500;
    const CatalogPage page = search(q);
    CatalogIntent best;
    double bestScore = -1e9;
    for (const auto& e : page.entries) {
        if (e.teachRejected > e.teachAccepted) continue; // teach veto
        double score = e.score;
        if (need.text.empty()) score = 0.5;
        if (e.favorite) score += 0.05;
        score += 0.03 * std::min(e.teachAccepted, 5);
        score -= 0.05 * std::min(e.teachRejected, 5);
        score += 0.01 * std::min(e.usage, 10);
        if (e.lumens && need.minLumens > 0)
            score += 0.05 * std::min(1.0, *e.lumens / (need.minLumens * 2.0));
        if (score > bestScore) {
            bestScore = score;
            best.valid = true;
            best.fixtureId = e.id;
            best.confidence = std::clamp(score, 0.05, 0.98);
            std::ostringstream why;
            why << e.id << ": " << join(e.categories, "/") << ", "
                << e.modeCount << " modes " << e.minFootprint << "-"
                << e.maxFootprint << "ch";
            if (e.lumens) why << ", " << static_cast<long long>(*e.lumens) << " lm";
            if (e.powerW) why << ", " << static_cast<long long>(*e.powerW) << " W";
            why << "; teach +" << e.teachAccepted << "/-" << e.teachRejected
                << ", usage " << e.usage
                << ". Apply shortlists only; output blocked, TX OFF.";
            best.explanation = why.str();
        }
    }
    if (!best.valid) {
        best.explanation = "no fixture matches the need (or all matches are "
                           "teach-rejected); nothing proposed";
        best.explain = explainIntent("", need);
        return best;
    }
    best.explain = explainIntent(best.fixtureId, need);
    return best;
}
CatalogIntent CatalogWorkspace::previewIntent(const std::string& id) const {
    CatalogIntent intent;
    const auto e = entry(id);
    if (!e) {
        intent.explanation = "fixture not found: " + id;
        intent.explain = explainIntent(id, CatalogNeed{});
        return intent;
    }
    intent.valid = true;
    intent.fixtureId = id;
    intent.confidence = std::clamp(0.6 + 0.03 * std::min(e->teachAccepted, 5) -
                                       0.05 * std::min(e->teachRejected, 5),
                                   0.05, 0.98);
    intent.explanation = "shortlist " + id + " (favorite + usage); "
                         "definition untouched, output blocked, TX OFF";
    intent.explain = explainIntent(id, CatalogNeed{});
    return intent;
}
bool CatalogWorkspace::applyIntent(const std::string& id, int day,
                                   std::string* error) {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return fail(error, "fixture not found: " + id);
    if (day < 1 || day > 366) return fail(error, "day out of range 1..366");
    if (overlays_[i].teachRejected > overlays_[i].teachAccepted &&
        overlays_[i].teachRejected >= 2)
        return fail(error, "teach-rejected fixture, intent refused: " + id);
    overlays_[i].favorite = true;
    overlays_[i].usage += 1;
    overlays_[i].lastUsedDay = day;
    return true; // shortlist only; physical output stays blocked
}
bool CatalogWorkspace::teach(const std::string& id, int mode, std::string* error) {
    const std::size_t i = indexOf(id);
    if (i >= library_.size()) return fail(error, "fixture not found: " + id);
    if (mode == 0) overlays_[i].teachAccepted += 1;
    else if (mode == 1) overlays_[i].teachRejected += 1;
    else if (mode == 2) overlays_[i].teachEdited += 1;
    else return fail(error, "teach mode must be 0 accept, 1 reject, 2 edited");
    return true;
}
std::string CatalogWorkspace::explainIntent(const std::string& id,
                                            const CatalogNeed& need) const {
    std::ostringstream out;
    out << "need[text=" << need.text << " category=" << need.category
        << " attribute=" << need.attribute
        << " maxChannels=" << need.maxChannels
        << " minLumens=" << need.minLumens << " maxPowerW=" << need.maxPowerW
        << "] fixture=" << (id.empty() ? std::string("(none)") : id);
    if (const auto e = entry(id))
        out << " locked=" << (e->locked ? 1 : 0)
            << " favorite=" << (e->favorite ? 1 : 0)
            << " usage=" << e->usage << " teach=+" << e->teachAccepted
            << "/-" << e->teachRejected << "/" << e->teachEdited;
    out << " envelope[shortlist-only, definition immutable if locked, "
           "physicalOutputBlocked=true, TX OFF]";
    return out.str();
}

// ------------------------------------------------------------------- codec
std::string CatalogWorkspace::encode() const {
    std::ostringstream out;
    out << "LUMEN-CATALOG-OVERLAY/1\n";
    for (const auto& id : order_) out << "order\t" << esc(id) << "\n";
    for (std::size_t i = 0; i < library_.size(); ++i) {
        const Overlay& o = overlays_[i];
        if (o.userFixture)
            out << "user\t" << esc(exportUniversalJson(library_[i], -1)) << "\n";
        if (o.favorite || !o.tags.empty() || !o.note.empty() || o.usage ||
            o.teachAccepted || o.teachRejected || o.teachEdited ||
            (o.userFixture && o.locked))
            out << "overlay\t" << esc(library_[i].displayName()) << '\t'
                << (o.favorite ? 1 : 0) << '\t' << (o.locked ? 1 : 0) << '\t'
                << esc(join(o.tags, ",")) << '\t' << esc(o.note) << '\t'
                << o.usage << '\t' << o.lastUsedDay << '\t' << o.teachAccepted
                << '\t' << o.teachRejected << '\t' << o.teachEdited << "\n";
    }
    for (const auto& s : searches_)
        out << "search\t" << esc(s.name) << '\t' << esc(s.text) << '\t'
            << esc(s.category) << '\t' << esc(s.manufacturer) << '\t'
            << esc(s.attribute) << '\t' << s.maxChannels << '\t' << s.minLumens
            << '\t' << s.sort << "\n";
    return out.str();
}

bool CatalogWorkspace::decode(const std::string& text, std::string* error) {
    if (credentialLike(text))
        return fail(error, "codec refused: credential/output assignment");
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || trim(line) != "LUMEN-CATALOG-OVERLAY/1")
        return fail(error, "bad catalog overlay header");
    CatalogWorkspace candidate = *this;
    // Reset overlay/searches/user fixtures, keep catalog originals.
    std::vector<FixtureDefinition> kept;
    std::vector<Overlay> keptOverlays;
    for (std::size_t i = 0; i < candidate.library_.size(); ++i)
        if (candidate.library_[i].provenance.original) {
            kept.push_back(candidate.library_[i]);
            Overlay o;
            o.locked = true;
            keptOverlays.push_back(o);
        }
    candidate.library_ = std::move(kept);
    candidate.overlays_ = std::move(keptOverlays);
    candidate.searches_.clear();
    std::vector<std::string> newOrder;
    struct PendingOverlay { std::vector<std::string> parts; };
    std::vector<PendingOverlay> pending;
    while (std::getline(in, line)) {
        if (trim(line).empty()) continue;
        const auto parts = splitTab(line);
        if (parts.empty()) continue;
        if (parts[0] == "order" && parts.size() == 2) {
            newOrder.push_back(parts[1]);
        } else if (parts[0] == "user" && parts.size() == 2) {
            const auto r = candidate.importFixtureJson(parts[1],
                                                       ImportPolicy::Reject);
            if (!r.valid)
                return fail(error, "user fixture in codec refused: " +
                                       (r.errors.empty() ? std::string("?")
                                                         : r.errors.front()));
        } else if (parts[0] == "overlay" && parts.size() == 11) {
            pending.push_back({parts});
        } else if (parts[0] == "search" && parts.size() == 9) {
            SavedSearch s;
            s.name = parts[1]; s.text = parts[2]; s.category = parts[3];
            s.manufacturer = parts[4]; s.attribute = parts[5];
            s.maxChannels = std::atoi(parts[6].c_str());
            s.minLumens = std::atof(parts[7].c_str());
            s.sort = std::atoi(parts[8].c_str());
            std::string err;
            if (!candidate.saveSearch(s, &err))
                return fail(error, "saved search in codec refused: " + err);
        } else {
            return fail(error, "bad catalog overlay line: " + parts[0]);
        }
    }
    for (const auto& p : pending) {
        const std::size_t i = candidate.indexOf(p.parts[1]);
        if (i >= candidate.library_.size())
            return fail(error, "overlay for unknown fixture: " + p.parts[1]);
        Overlay& o = candidate.overlays_[i];
        o.favorite = p.parts[2] == "1";
        if (candidate.library_[i].provenance.original) o.locked = true;
        else o.locked = p.parts[3] == "1";
        o.tags.clear();
        for (const auto& t : splitCsv(p.parts[4])) {
            if (!validTag(t)) return fail(error, "invalid tag in codec: " + t);
            o.tags.push_back(t);
        }
        if (p.parts[5].size() > 240 || hasControl(p.parts[5]))
            return fail(error, "invalid note in codec for: " + p.parts[1]);
        o.note = p.parts[5];
        o.usage = std::max(0, std::atoi(p.parts[6].c_str()));
        o.lastUsedDay = std::clamp(std::atoi(p.parts[7].c_str()), 0, 366);
        o.teachAccepted = std::max(0, std::atoi(p.parts[8].c_str()));
        o.teachRejected = std::max(0, std::atoi(p.parts[9].c_str()));
        o.teachEdited = std::max(0, std::atoi(p.parts[10].c_str()));
    }
    if (!newOrder.empty()) {
        std::set<std::string> seen;
        std::vector<std::string> order;
        for (const auto& id : newOrder)
            if (candidate.contains(id) && seen.insert(id).second)
                order.push_back(id);
        for (const auto& f : candidate.library_)
            if (seen.insert(f.displayName()).second)
                order.push_back(f.displayName());
        candidate.order_ = std::move(order);
    } else {
        candidate.order_.clear();
        for (const auto& f : candidate.library_)
            candidate.order_.push_back(f.displayName());
    }
    *this = std::move(candidate);
    return true;
}

} // namespace lumen::fixtures
