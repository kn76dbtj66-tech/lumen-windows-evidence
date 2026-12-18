#include "lumen/fixtures/browser.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <set>
#include <string_view>

namespace lumen::fixtures {
namespace {

char lc(char c) { // ASCII fast path; identical to tolower in the C locale
    if (c >= 'A' && c <= 'Z') return static_cast<char>(c - 'A' + 'a');
    if (static_cast<unsigned char>(c) < 128) return c;
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}
std::string lower(std::string s) {
    for (char& c : s) c = lc(c);
    return s;
}
std::vector<std::string> tokenise(const std::string& text) {
    std::vector<std::string> tokens;
    std::string current;
    for (const char c : text) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            current += lc(c);
        } else if (!current.empty()) {
            tokens.push_back(current);
            current.clear();
        }
    }
    if (!current.empty()) tokens.push_back(current);
    return tokens;
}

// --- allocation-free case-insensitive fuzzy scoring (M16.03) ---------------
// Same scores as the original lowercasing implementation; edit distance is
// bounded to the largest distance that can still produce a non-zero score
// (and skipped entirely when it cannot beat the subsequence score).
template <bool Lower> bool equalCi(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if ((Lower ? a[i] : lc(a[i])) != (Lower ? b[i] : lc(b[i]))) return false;
    return true;
}
template <bool Lower> bool startsWithCi(std::string_view s, std::string_view prefix) {
    if (prefix.size() > s.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i)
        if ((Lower ? s[i] : lc(s[i])) != (Lower ? prefix[i] : lc(prefix[i]))) return false;
    return true;
}
template <bool Lower> bool containsCi(std::string_view hay, std::string_view needle) {
    if (needle.size() > hay.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i)
        if (startsWithCi<Lower>(hay.substr(i, needle.size()), needle)) return true;
    return false;
}
template <bool Lower> bool isSubsequenceCi(std::string_view needle, std::string_view hay) {
    std::size_t i = 0;
    for (const char c : hay)
        if (i < needle.size() && (Lower ? needle[i] : lc(needle[i])) == (Lower ? c : lc(c))) ++i;
    return i == needle.size();
}
// Levenshtein distance, but returns cutoff+1 as soon as it is provably
// above cutoff. Stack buffers for ordinary field lengths.
template <bool Lower>
int editDistanceBounded(std::string_view a, std::string_view b, int cutoff) {
    const int n = static_cast<int>(a.size()), m = static_cast<int>(b.size());
    if (std::abs(n - m) > cutoff) return cutoff + 1;
    std::array<int, 257> stackPrev{}, stackCur{};
    std::vector<int> heapPrev, heapCur;
    int* prev = stackPrev.data();
    int* cur = stackCur.data();
    if (m + 1 > static_cast<int>(stackPrev.size())) {
        heapPrev.assign(static_cast<std::size_t>(m) + 1, 0);
        heapCur.assign(static_cast<std::size_t>(m) + 1, 0);
        prev = heapPrev.data();
        cur = heapCur.data();
    }
    for (int j = 0; j <= m; ++j) prev[j] = j;
    for (int i = 1; i <= n; ++i) {
        cur[0] = i;
        int rowMin = cur[0];
        for (int j = 1; j <= m; ++j) {
            const char ca = a[static_cast<std::size_t>(i) - 1];
            const char cb = b[static_cast<std::size_t>(j) - 1];
            const int cost = (Lower ? ca : lc(ca)) == (Lower ? cb : lc(cb)) ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
            rowMin = std::min(rowMin, cur[j]);
        }
        if (rowMin > cutoff) return cutoff + 1;
        std::swap(prev, cur);
    }
    return prev[m];
}

template <bool Lower> double fuzzyView(std::string_view t, std::string_view c) {
    if (t.empty() || c.empty()) return 0.0;
    if (equalCi<Lower>(t, c)) return 1.0;
    if (startsWithCi<Lower>(c, t))
        return 0.9 - 0.1 * static_cast<double>(c.size() - t.size()) /
                         static_cast<double>(c.size());
    if (containsCi<Lower>(c, t)) return 0.75;
    double score = 0.0;
    if (isSubsequenceCi<Lower>(t, c))
        score = 0.5 * static_cast<double>(t.size()) / static_cast<double>(c.size()) + 0.1;
    // Typo tolerance, scaled by length; short tokens get almost none so
    // "par" does not match "pan". Only distances that can score are computed.
    if (t.size() >= 4 && score < 0.65) {
        const std::size_t longest = std::max(t.size(), c.size());
        const int cutoff = static_cast<int>(std::ceil(0.4 * static_cast<double>(longest)));
        const int dist = editDistanceBounded<Lower>(t, c, cutoff);
        if (dist <= cutoff) {
            const double similarity =
                1.0 - static_cast<double>(dist) / static_cast<double>(longest);
            if (similarity >= 0.6) score = std::max(score, 0.65 * similarity);
        }
    } else if (t.size() == 3 && score < 0.45) {
        if (editDistanceBounded<Lower>(t, c, 1) == 1) score = std::max(score, 0.45);
    }
    return score;
}

// --- lazily built search index ---------------------------------------------
// Per fixture: lowercased searchable fields (whole + individual words,
// sorted by weight desc so a token scan can stop once no remaining field
// can beat the best score), distinct attributes, lowercased
// manufacturer/categories, moving-head flag and footprint range. Built
// once per library; queries then allocate only their result page.
struct IndexEntry {
    struct Field {
        std::string text; // lowercased
        double weight = 0;
    };
    std::vector<Field> fields;
    std::vector<std::string> attributes;       // distinct, original case
    std::vector<std::string> categoriesLower;
    std::string manufacturerLower;
    bool movingHead = false;
    int minFootprint = 0, maxFootprint = 0;
};
struct Index {
    std::vector<IndexEntry> entries;
};

std::shared_ptr<const Index> buildIndex(const std::vector<FixtureDefinition>& lib) {
    auto index = std::make_shared<Index>();
    index->entries.reserve(lib.size());
    for (const auto& f : lib) {
        IndexEntry e;
        // distinctAttributes() without its std::set node allocations:
        // first-occurrence order over the channel map, as before.
        for (const auto& [key, ch] : f.channels) {
            (void)key;
            if (ch.isFine()) continue;
            if (std::find(e.attributes.begin(), e.attributes.end(), ch.attribute) ==
                e.attributes.end())
                e.attributes.push_back(ch.attribute);
        }
        e.manufacturerLower = lower(f.manufacturer);
        e.categoriesLower.reserve(f.categories.size());
        for (const auto& c : f.categories) e.categoriesLower.push_back(lower(c));
        const bool hasPan = std::find(e.attributes.begin(), e.attributes.end(), "Pan") !=
                            e.attributes.end();
        const bool hasTilt = std::find(e.attributes.begin(), e.attributes.end(), "Tilt") !=
                             e.attributes.end();
        e.movingHead =
            std::find(e.categoriesLower.begin(), e.categoriesLower.end(), "moving head") !=
                e.categoriesLower.end() ||
            (hasPan && hasTilt);
        e.minFootprint = f.minFootprint();
        e.maxFootprint = f.maxFootprint();

        std::vector<IndexEntry::Field> fields = {{lower(f.model), 3.0},
                                                 {lower(f.shortName), 2.5},
                                                 {e.manufacturerLower, 2.0}};
        for (const auto& c : e.categoriesLower) fields.push_back({c, 1.5});
        for (const auto& a : e.attributes) fields.push_back({lower(a), 1.0});
        // Also match against individual words of multi-word fields
        // (skipping a word identical to its whole field: same score).
        const std::size_t whole = fields.size();
        for (std::size_t i = 0; i < whole; ++i) {
            const std::string text = fields[i].text; // copy: push_back may reallocate
            std::size_t pos = 0;
            while (pos < text.size()) {
                if (!std::isalnum(static_cast<unsigned char>(text[pos]))) { ++pos; continue; }
                std::size_t end = pos;
                while (end < text.size() &&
                       std::isalnum(static_cast<unsigned char>(text[end])))
                    ++end;
                if (end - pos != text.size())
                    fields.push_back({text.substr(pos, end - pos), fields[i].weight});
                pos = end;
            }
        }
        // Identical texts keep only their highest weight (the max over
        // fields is unchanged), then weight-descending for scan pruning.
        std::stable_sort(fields.begin(), fields.end(),
                         [](const IndexEntry::Field& a, const IndexEntry::Field& b) {
                             return a.text != b.text ? a.text < b.text : a.weight > b.weight;
                         });
        fields.erase(std::unique(fields.begin(), fields.end(),
                                 [](const IndexEntry::Field& a, const IndexEntry::Field& b) {
                                     return a.text == b.text;
                                 }),
                     fields.end());
        std::stable_sort(fields.begin(), fields.end(),
                         [](const IndexEntry::Field& a, const IndexEntry::Field& b) {
                             return a.weight > b.weight;
                         });
        e.fields = std::move(fields);
        index->entries.push_back(std::move(e));

    }
    return index;
}

bool passesFilters(const FixtureDefinition& f, const IndexEntry& e, const BrowserQuery& q,
                   const std::vector<std::string>& categoriesLower,
                   const std::vector<std::string>& manufacturersLower) {
    for (const auto& cat : categoriesLower)
        if (std::find(e.categoriesLower.begin(), e.categoriesLower.end(), cat) ==
            e.categoriesLower.end())
            return false;
    if (!manufacturersLower.empty() &&
        std::find(manufacturersLower.begin(), manufacturersLower.end(), e.manufacturerLower) ==
            manufacturersLower.end())
        return false;
    for (const auto& want : q.attributes)
        if (std::find(e.attributes.begin(), e.attributes.end(), want) == e.attributes.end())
            return false;
    if (q.minChannels || q.maxChannels) {
        bool ok = false;
        for (const auto& m : f.modes) {
            if (q.minChannels && m.footprint() < *q.minChannels) continue;
            if (q.maxChannels && m.footprint() > *q.maxChannels) continue;
            ok = true;
            break;
        }
        if (!ok) return false;
    }
    // Unknown physical data never satisfies an explicit bound.
    if (q.minLumens && (!f.physical.lumens || *f.physical.lumens < *q.minLumens)) return false;
    if (q.maxPowerW && (!f.physical.powerW || *f.physical.powerW > *q.maxPowerW)) return false;
    if (q.maxWeightKg && (!f.physical.weightKg || *f.physical.weightKg > *q.maxWeightKg))
        return false;
    if (q.movingHeadsOnly && !e.movingHead) return false;
    if (q.pixelFixturesOnly && (!f.matrix || f.matrix->pixelTotal() <= 1)) return false;
    if (q.originalsOnly && !f.provenance.original) return false;
    return true;
}

// Weighted best-token score across the searchable fields. Every query token
// must match something (AND semantics); the score is the mean token score.
std::optional<double> textScore(const IndexEntry& e, const std::vector<std::string>& tokens) {
    if (tokens.empty()) return 0.0;
    double total = 0.0;
    for (const auto& token : tokens) {
        double best = 0.0;
        for (const auto& field : e.fields) {
            if (field.weight <= best) break; // sorted desc; fuzzy <= 1 cannot beat best
            best = std::max(best, fuzzyView<true>(token, field.text) * field.weight); // both lowercased
        }
        if (best <= 0.0) return std::nullopt; // unmatched token excludes the fixture
        total += best;
    }
    return total / static_cast<double>(tokens.size());
}

} // namespace

double fuzzyTokenScore(const std::string& token, const std::string& candidate) {
    return fuzzyView<false>(token, candidate);
}

namespace {
// Fetch (building if needed) the cached index for this browser's library.
std::shared_ptr<const Index> indexFor(const FixtureBrowser& self,
                                      const std::vector<FixtureDefinition>& lib,
                                      std::shared_ptr<std::mutex>& mutex,
                                      std::shared_ptr<const void>& cached, const void*& key,
                                      std::size_t& size) {
    (void)self;
    const void* libKey = lib.empty() ? nullptr : static_cast<const void*>(lib.data());
    std::lock_guard<std::mutex> lock(*mutex);
    if (cached && key == libKey && size == lib.size())
        return std::static_pointer_cast<const Index>(cached);
    auto built = buildIndex(lib);
    cached = built;
    key = libKey;
    size = lib.size();
    return built;
}
} // namespace

BrowserResult FixtureBrowser::search(const BrowserQuery& query) const {
    const auto& lib = library();
    const auto index = indexFor(*this, lib, indexMutex_, index_, indexKey_, indexSize_);
    const auto tokens = tokenise(query.text);
    std::vector<std::string> categoriesLower, manufacturersLower;
    for (const auto& c : query.categories) categoriesLower.push_back(lower(c));
    for (const auto& m : query.manufacturers) manufacturersLower.push_back(lower(m));

    struct Scored {
        const FixtureDefinition* fixture;
        const IndexEntry* entry;
        double score;
    };
    std::vector<Scored> all;
    all.reserve(lib.size());
    for (std::size_t i = 0; i < lib.size(); ++i) {
        const auto& f = lib[i];
        const auto& e = index->entries[i];
        if (!passesFilters(f, e, query, categoriesLower, manufacturersLower)) continue;
        const auto score = textScore(e, tokens);
        if (!score) continue;
        all.push_back(Scored{&f, &e, *score});
    }
    const auto byName = [](const Scored& a, const Scored& b) {
        if (a.fixture->manufacturer != b.fixture->manufacturer)
            return a.fixture->manufacturer < b.fixture->manufacturer;
        return a.fixture->model < b.fixture->model;
    };
    switch (query.sort) {
        case BrowserSort::Relevance:
            std::stable_sort(all.begin(), all.end(), [&](const Scored& a, const Scored& b) {
                if (a.score != b.score) return a.score > b.score;
                return byName(a, b);
            });
            break;
        case BrowserSort::NameAsc:
            std::stable_sort(all.begin(), all.end(), [](const Scored& a, const Scored& b) {
                return a.fixture->model < b.fixture->model;
            });
            break;
        case BrowserSort::ManufacturerAsc:
            std::stable_sort(all.begin(), all.end(), byName);
            break;
        case BrowserSort::FootprintAsc:
            std::stable_sort(all.begin(), all.end(), [&](const Scored& a, const Scored& b) {
                return a.entry->minFootprint != b.entry->minFootprint
                           ? a.entry->minFootprint < b.entry->minFootprint
                           : byName(a, b);
            });
            break;
        case BrowserSort::FootprintDesc:
            std::stable_sort(all.begin(), all.end(), [&](const Scored& a, const Scored& b) {
                return a.entry->maxFootprint != b.entry->maxFootprint
                           ? a.entry->maxFootprint > b.entry->maxFootprint
                           : byName(a, b);
            });
            break;
        case BrowserSort::LumensDesc:
            std::stable_sort(all.begin(), all.end(), [&](const Scored& a, const Scored& b) {
                const double la = a.fixture->physical.lumens.value_or(-1);
                const double lb = b.fixture->physical.lumens.value_or(-1);
                return la != lb ? la > lb : byName(a, b);
            });
            break;
        case BrowserSort::PowerAsc:
            std::stable_sort(all.begin(), all.end(), [&](const Scored& a, const Scored& b) {
                const double pa = a.fixture->physical.powerW.value_or(1e18);
                const double pb = b.fixture->physical.powerW.value_or(1e18);
                return pa != pb ? pa < pb : byName(a, b);
            });
            break;
    }

    BrowserResult result;
    result.total = static_cast<int>(all.size());
    result.pageSize = std::clamp(query.pageSize, 1, 500);
    result.pageCount = result.total == 0
                           ? 0
                           : (result.total + result.pageSize - 1) / result.pageSize;
    result.page = result.pageCount == 0 ? 0 : std::clamp(query.page, 0, result.pageCount - 1);
    const int begin = result.page * result.pageSize;
    const int end = std::min(result.total, begin + result.pageSize);
    result.hits.reserve(static_cast<std::size_t>(std::max(0, end - begin)));
    for (int i = begin; i < end; ++i) {
        const auto& s = all[static_cast<std::size_t>(i)];
        result.hits.push_back(BrowserHit{s.fixture, s.score});
    }
    return result;
}

namespace {
std::vector<std::string> sortedDistinct(const std::set<std::string_view>& seen) {
    return {seen.begin(), seen.end()};
}
} // namespace
std::vector<std::string> FixtureBrowser::manufacturers() const {
    std::set<std::string_view> seen;
    for (const auto& f : library()) seen.insert(f.manufacturer);
    return sortedDistinct(seen);
}
std::vector<std::string> FixtureBrowser::categories() const {
    std::set<std::string_view> seen;
    for (const auto& f : library())
        for (const auto& c : f.categories) seen.insert(c);
    return sortedDistinct(seen);
}
std::vector<std::string> FixtureBrowser::attributes() const {
    const auto& lib = library();
    const auto index = indexFor(*this, lib, indexMutex_, index_, indexKey_, indexSize_);
    std::set<std::string_view> seen;
    for (const auto& e : index->entries)
        for (const auto& a : e.attributes) seen.insert(a);
    return sortedDistinct(seen);
}

} // namespace lumen::fixtures
