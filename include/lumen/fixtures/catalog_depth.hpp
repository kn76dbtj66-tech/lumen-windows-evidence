#pragma once
// Catalog workspace depth (S05.01): the user-facing layer over the
// bundled original/generic fixture catalog (700 fixtures / 4085 modes
// in data/fixtures/catalog) plus the real FixtureBrowser and Fixture
// Finder. The catalog definitions themselves are immutable originals
// (locked); everything the operator does lives in an overlay
// (favorite, tags, note, registry order, usage, Teach counters,
// saved searches) plus user-imported fixture definitions, which are
// unlocked and editable. AI hooks only ever shortlist a fixture
// (favorite + usage) as a validated, snapshot-undoable intent;
// physical output stays blocked, TX OFF. No copied fixture data:
// bundled entries are the existing LUMEN originals, imports are
// whatever the operator pastes in.
#include <optional>
#include <memory>
#include <string>
#include <vector>

#include "lumen/fixtures/browser.hpp"
#include "lumen/fixtures/finder.hpp"
#include "lumen/fixtures/fixture.hpp"

namespace lumen::fixtures {

enum class CatalogSort {
    Relevance, NameAsc, ManufacturerAsc, FootprintAsc, FootprintDesc,
    LumensDesc, PowerAsc, RegistryOrder, FavoriteFirst,
};

struct CatalogQuery {
    BrowserQuery browser;              // fuzzy text + facets (real browser)
    CatalogSort sort = CatalogSort::Relevance;
    bool favoritesOnly = false;
    bool lockedOnly = false;
    bool userOnly = false;
    std::string tag;                   // exact overlay tag, "" = any
};

struct CatalogEntry {
    std::string id;                    // displayName, unique in workspace
    std::string manufacturer;
    std::string model;
    std::vector<std::string> categories;
    int modeCount = 0;
    int minFootprint = 0;
    int maxFootprint = 0;
    std::optional<double> lumens;
    std::optional<double> powerW;
    std::optional<double> weightKg;
    std::vector<std::string> attributes; // distinct canonical, sorted
    bool favorite = false;
    bool locked = false;               // definition immutable (original)
    bool userFixture = false;
    std::vector<std::string> tags;
    std::string note;
    int usage = 0;
    int teachAccepted = 0;
    int teachRejected = 0;
    int teachEdited = 0;
    double score = 0.0;                // browser relevance for this query
};

struct CatalogPage {
    std::vector<CatalogEntry> entries; // requested page only
    int total = 0;
    int page = 0;
    int pageCount = 0;
};

struct SavedSearch {
    std::string name;
    std::string text;
    std::string category;
    std::string manufacturer;
    std::string attribute;
    int maxChannels = 0;               // 0 = any
    double minLumens = 0.0;            // 0 = any
    int sort = 0;                      // CatalogSort index
    bool factory = false;              // built-in template, not removable
};

struct BatchResult {
    bool valid = false;
    std::string op;
    int changed = 0;
    int missing = 0;
    int skippedLocked = 0;
    int invalid = 0;
};

enum class ImportPolicy { Reject, Skip, ReplaceUnlocked, RenameIncoming };

struct CatalogImportResult {
    bool valid = false;
    int added = 0;
    int replaced = 0;
    int renamed = 0;
    int skipped = 0;
    std::vector<std::string> errors;
};

struct CatalogNeed {
    std::string text;
    std::string category;
    std::string attribute;
    int maxChannels = 0;               // 0 = any
    double minLumens = 0.0;
    double maxPowerW = 0.0;
    bool movingHeadsOnly = false;
    bool pixelOnly = false;
};

struct CatalogIntent {
    bool valid = false;
    std::string fixtureId;
    double confidence = 0.0;           // 0..1, deterministic scoring
    std::string explanation;
    std::string explain;               // inputs + verdict + envelope
    bool physicalOutputBlocked = true; // always, demo mode
};

struct CatalogStats {
    int fixtures = 0;
    int modes = 0;
    int manufacturers = 0;
    int categories = 0;
    int favorites = 0;
    int locked = 0;
    int userFixtures = 0;
    int tags = 0;
    int savedSearches = 0;
    int usageTotal = 0;
    int teachAccepted = 0;
    int teachRejected = 0;
    int teachEdited = 0;
    std::vector<std::string> issues;   // validation diagnostics, named
};

class CatalogWorkspace {
public:
    explicit CatalogWorkspace(std::vector<FixtureDefinition> library);
    // Copies never share the cached browser index (its view points
    // at the source library vector).
    CatalogWorkspace(const CatalogWorkspace& other);
    CatalogWorkspace& operator=(const CatalogWorkspace& other);
    CatalogWorkspace(CatalogWorkspace&& other) noexcept;
    CatalogWorkspace& operator=(CatalogWorkspace&& other) noexcept;

    const std::vector<FixtureDefinition>& library() const { return library_; }
    std::size_t size() const { return library_.size(); }
    bool contains(const std::string& id) const;
    std::optional<CatalogEntry> entry(const std::string& id) const;
    std::vector<std::string> registryOrder() const { return order_; }
    std::vector<std::string> manufacturers() const;
    std::vector<std::string> categories() const;
    CatalogStats stats() const;

    // Real FixtureBrowser fuzzy search + overlay filters/sorts.
    CatalogPage search(const CatalogQuery& query) const;
    // Real Fixture Finder over the whole library (ids resolved).
    FinderResult find(const UnknownFixture& unknown, int maxCandidates = 10) const;

    // Overlay mutations. All validated; on failure return false and
    // set *error (named), state untouched. Locked = definition
    // immutable: remove/rename/unlock of an original is refused,
    // overlay ops (favorite/tag/note/order/teach) stay allowed.
    bool setFavorite(const std::string& id, bool value, std::string* error);
    bool setLocked(const std::string& id, bool value, std::string* error);
    bool addTag(const std::string& id, const std::string& tag, std::string* error);
    bool removeTag(const std::string& id, const std::string& tag, std::string* error);
    bool setNote(const std::string& id, const std::string& note, std::string* error);
    bool move(const std::string& id, int newIndex, std::string* error);
    bool duplicate(const std::string& id, const std::string& newModel,
                   std::string* error); // user copy, unlocked
    bool remove(const std::string& id, std::string* error); // user+unlocked only
    bool renameUser(const std::string& id, const std::string& newModel,
                    std::string* error); // user+unlocked only

    // Batch over ids: favorite|unfavorite|add-tag|remove-tag|delete|
    // lock|unlock. Locked definitions are skipped+counted where the
    // op would mutate the definition (delete/unlock of originals).
    BatchResult batch(const std::string& op, const std::vector<std::string>& ids,
                      const std::string& value, std::string* error);

    // Saved searches / factory templates.
    std::vector<SavedSearch> savedSearches() const;
    bool saveSearch(const SavedSearch& search, std::string* error);
    bool removeSearch(const std::string& name, std::string* error);
    std::optional<CatalogQuery> queryForSearch(const std::string& name) const;

    // Import/export. Fixture JSON: universal lumen-fixture/1 or OFL.
    // Overlay text: LUMEN-CATALOG-OVERLAY/1 (also the codec payload).
    std::string exportFixtureJson(const std::string& id, std::string* error) const;
    CatalogImportResult importFixtureJson(const std::string& text,
                                          ImportPolicy policy);
    std::string exportOverlay() const;
    CatalogImportResult importOverlay(const std::string& text,
                                      ImportPolicy policy);
    // Report over ids (empty = whole registry order).
    // format: 0 text, 1 CSV, 2 Markdown.
    std::string report(int format, const std::vector<std::string>& ids = {}) const;

    // AI hooks (read/suggest/preview/apply/teach/explain). Suggest
    // excludes fixtures the operator teach-rejected more than
    // accepted; apply shortlists only (favorite + usage), validated
    // and snapshot-undoable, output blocked.
    CatalogIntent propose(const CatalogNeed& need) const;
    CatalogIntent previewIntent(const std::string& id) const;
    bool applyIntent(const std::string& id, int day, std::string* error);
    bool teach(const std::string& id, int mode, std::string* error); // 0/1/2
    std::string explainIntent(const std::string& id,
                              const CatalogNeed& need) const;

    // Snapshot codec (overlay + order + saved searches + user
    // fixtures). Decode is atomic on a candidate and refuses
    // credential/output/blackout assignments by name.
    std::string encode() const;
    bool decode(const std::string& text, std::string* error);

private:
    struct Overlay {
        bool favorite = false;
        bool locked = false;
        bool userFixture = false;
        std::vector<std::string> tags;
        std::string note;
        int usage = 0;
        int lastUsedDay = 0;
        int teachAccepted = 0;
        int teachRejected = 0;
        int teachEdited = 0;
    };
    CatalogEntry makeEntry(std::size_t index, double score) const;
    std::size_t indexOf(const std::string& id) const; // size() if absent

    std::vector<FixtureDefinition> library_;
    std::vector<std::string> order_;                 // ids, registry order
    std::vector<Overlay> overlays_;                  // parallel to library_
    std::vector<SavedSearch> searches_;              // user saved searches
    // Cached FixtureBrowser (search index built once); reset when a
    // definition changes in place (rename) or the library shape
    // changes, since the browser only detects storage/size changes.
    mutable std::optional<FixtureBrowser> browserCache_;
    const FixtureBrowser& browser() const;
};

} // namespace lumen::fixtures
