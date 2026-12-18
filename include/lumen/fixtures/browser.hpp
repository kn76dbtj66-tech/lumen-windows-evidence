#pragma once
// Fixture Browser logic: fuzzy text search + combinable filters + scoring +
// pagination over an in-memory library. Pure logic, no UI dependencies.
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fixtures {

enum class BrowserSort {
    Relevance,      // score desc, then name
    NameAsc,
    ManufacturerAsc,
    FootprintAsc,   // smallest mode footprint
    FootprintDesc,  // largest mode footprint
    LumensDesc,     // unknown lumens last
    PowerAsc,       // unknown power last
};

struct BrowserQuery {
    std::string text;                        // fuzzy, tokenised; empty = match all
    std::vector<std::string> categories;     // fixture must have ALL of these
    std::vector<std::string> manufacturers;  // fixture manufacturer must be one of these
    std::vector<std::string> attributes;     // fixture must expose ALL (any mode)
    std::optional<int> minChannels;          // some mode footprint >= this
    std::optional<int> maxChannels;          // some mode footprint <= this
    std::optional<double> minLumens;         // unknown lumens never satisfy a bound
    std::optional<double> maxPowerW;
    std::optional<double> maxWeightKg;
    bool movingHeadsOnly = false;
    bool pixelFixturesOnly = false;          // has a pixel matrix with >1 pixel
    bool originalsOnly = false;              // provenance.original
    BrowserSort sort = BrowserSort::Relevance;
    int page = 0;                            // 0-based, clamped into range
    int pageSize = 24;                       // clamped to [1, 500]
};

struct BrowserHit {
    const FixtureDefinition* fixture = nullptr;
    double score = 0.0; // relevance score (higher is better); 0 for empty text
};

struct BrowserResult {
    std::vector<BrowserHit> hits; // the requested page only
    int total = 0;                // matches before pagination
    int page = 0;                 // page actually returned (after clamping)
    int pageCount = 0;
    int pageSize = 0;
};

// Fuzzy score of one query token against one candidate string, in [0,1]:
// exact 1, prefix ~0.9, substring ~0.75, subsequence/edit-distance scaled
// below that, 0 when unrelated. Case-insensitive.
double fuzzyTokenScore(const std::string& token, const std::string& candidate);

class FixtureBrowser {
public:
    explicit FixtureBrowser(std::vector<FixtureDefinition> library)
        : library_(std::move(library)) {}
    // Non-owning view over a library owned elsewhere. The caller must keep
    // it alive and unmodified while browsing (a search index is built
    // lazily on first use and cached; it is rebuilt if the library
    // storage/size changes, but in-place mutation is not detected).
    explicit FixtureBrowser(const std::vector<FixtureDefinition>* library) : view_(library) {}

    const std::vector<FixtureDefinition>& library() const {
        return view_ ? *view_ : library_;
    }
    std::size_t size() const { return library().size(); }

    BrowserResult search(const BrowserQuery& query) const;

    // Distinct filter facets present in the library (sorted), for UI chips.
    std::vector<std::string> manufacturers() const;
    std::vector<std::string> categories() const;
    std::vector<std::string> attributes() const;

private:
    std::vector<FixtureDefinition> library_;
    const std::vector<FixtureDefinition>* view_ = nullptr;
    // Lazily built search index (opaque, defined in browser.cpp).
    mutable std::shared_ptr<std::mutex> indexMutex_ = std::make_shared<std::mutex>();
    mutable std::shared_ptr<const void> index_;
    mutable const void* indexKey_ = nullptr;
    mutable std::size_t indexSize_ = 0;
};

} // namespace lumen::fixtures
