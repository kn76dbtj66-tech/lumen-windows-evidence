#pragma once
// Dataset pipeline: ingestion with licence/consent/provenance gating,
// content-hash deduplication, group-aware deterministic splits (no leakage
// of one source track across train/val/test), content-addressed versioning.
// Mirrors DATASET_POLICY.md; the Python twin lives in ai/track/.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::track {

enum class License { SyntheticOwn, CC0, CCBY, ConsentedPrivate, Unknown, NoRights };
const char* toString(License l);
License licenseFromString(const std::string& s);

struct DatasetItem {
    std::string id;
    std::string sourceId;       // where it came from
    std::string groupId;        // original track/session: split unit (anti-leakage)
    License license = License::Unknown;
    bool consent = false;       // required for ConsentedPrivate
    std::string attribution;    // required for CCBY
    std::string provenance;     // required for everything
    std::string contentHash;    // caller-computed hex digest of content
    double durationSec = 0;
    std::vector<std::string> labels;
    std::string split;          // assigned: train|val|test
};

struct QuarantineEntry { std::string id; std::vector<std::string> reasons; };
struct IngestReport {
    std::size_t accepted = 0, quarantined = 0, duplicates = 0;
    std::vector<QuarantineEntry> quarantine;
};

struct SplitRatios { double train = 0.7, val = 0.15, test = 0.15; };

class DatasetPipeline {
public:
    // Validates each item; invalid items are quarantined with reasons,
    // exact contentHash duplicates are dropped (counted, not quarantined).
    IngestReport ingest(const std::vector<DatasetItem>& items);
    // Deterministic, group-aware: all items sharing groupId land in one
    // split. Stratification is approximate (hash order + deficit fill).
    void assignSplits(std::uint64_t seed = 42, SplitRatios ratios = {});
    const std::vector<DatasetItem>& items() const { return items_; }
    std::map<std::string, std::size_t> splitCounts() const;
    std::map<std::string, std::size_t> licenseCounts() const;
    bool hasLeakage() const;  // same groupId in >1 split
    // "1.0.0+<12 hex of content digest>": bumps are caller's semver choice,
    // digest makes any content change visible/reproducible.
    std::string version(const std::string& semver = "1.0.0") const;
    std::string manifestJson(const std::string& semver = "1.0.0") const;
    void clear() { items_.clear(); }
private:
    std::vector<DatasetItem> items_;
};

std::vector<std::string> validateItem(const DatasetItem& item);  // empty = ok

}  // namespace lumen::track
