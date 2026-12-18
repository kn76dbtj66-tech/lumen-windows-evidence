#include "lumen/track/dataset.hpp"
#include <algorithm>
#include <set>
#include <sstream>

namespace lumen::track {
namespace {
std::uint64_t hashStr(const std::string& s, std::uint64_t seed = 1469598103934665603ull) {
    std::uint64_t h = seed;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}
std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (c == '\n') { o += "\\n"; continue; }
        o += c;
    }
    return o;
}
}  // namespace

const char* toString(License l) {
    switch (l) {
        case License::SyntheticOwn: return "synthetic-own";
        case License::CC0: return "cc0";
        case License::CCBY: return "cc-by";
        case License::ConsentedPrivate: return "consented-private";
        case License::NoRights: return "no-rights";
        default: return "unknown";
    }
}
License licenseFromString(const std::string& s) {
    if (s == "synthetic-own" || s == "synthetic") return License::SyntheticOwn;
    if (s == "cc0") return License::CC0;
    if (s == "cc-by" || s == "ccby") return License::CCBY;
    if (s == "consented-private" || s == "consented") return License::ConsentedPrivate;
    if (s == "no-rights") return License::NoRights;
    return License::Unknown;
}

std::vector<std::string> validateItem(const DatasetItem& item) {
    std::vector<std::string> reasons;
    if (item.id.empty()) reasons.push_back("missing id");
    if (item.sourceId.empty()) reasons.push_back("missing sourceId");
    if (item.groupId.empty()) reasons.push_back("missing groupId (leakage control)");
    if (item.provenance.empty()) reasons.push_back("missing provenance");
    if (item.contentHash.empty()) reasons.push_back("missing contentHash");
    if (item.durationSec <= 0) reasons.push_back("non-positive duration");
    switch (item.license) {
        case License::Unknown: reasons.push_back("unknown licence: not usable"); break;
        case License::NoRights: reasons.push_back("no rights: not usable"); break;
        case License::ConsentedPrivate:
            if (!item.consent) reasons.push_back("consented-private without consent flag");
            break;
        case License::CCBY:
            if (item.attribution.empty()) reasons.push_back("cc-by without attribution");
            break;
        default: break;
    }
    return reasons;
}

IngestReport DatasetPipeline::ingest(const std::vector<DatasetItem>& items) {
    IngestReport rep;
    std::set<std::string> seenHashes, seenIds;
    for (auto& it : items_) { seenHashes.insert(it.contentHash); seenIds.insert(it.id); }
    for (auto item : items) {
        auto reasons = validateItem(item);
        if (!reasons.empty()) {
            rep.quarantine.push_back({item.id.empty() ? "<no-id>" : item.id, reasons});
            ++rep.quarantined;
            continue;
        }
        if (seenHashes.count(item.contentHash) || seenIds.count(item.id)) {
            ++rep.duplicates;
            continue;
        }
        seenHashes.insert(item.contentHash);
        seenIds.insert(item.id);
        item.split.clear();
        items_.push_back(item);
        ++rep.accepted;
    }
    return rep;
}

void DatasetPipeline::assignSplits(std::uint64_t seed, SplitRatios ratios) {
    double sum = ratios.train + ratios.val + ratios.test;
    if (sum <= 0) { ratios = {}; sum = 1.0; }
    ratios.train /= sum; ratios.val /= sum; ratios.test /= sum;
    // Group = split unit. Order groups by seeded hash, fill by deficit so
    // ratios are approximated even with uneven group sizes.
    std::map<std::string, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < items_.size(); ++i) groups[items_[i].groupId].push_back(i);
    std::vector<std::string> order;
    for (auto& [g, _] : groups) order.push_back(g);
    std::sort(order.begin(), order.end(), [&](const std::string& x, const std::string& y) {
        return hashStr(x, seed) < hashStr(y, seed);
    });
    const double total = static_cast<double>(items_.size());
    std::map<std::string, double> target = {{"train", ratios.train * total},
                                            {"val", ratios.val * total},
                                            {"test", ratios.test * total}};
    std::map<std::string, double> filled = {{"train", 0}, {"val", 0}, {"test", 0}};
    for (auto& g : order) {
        std::string best = "train"; double bestDeficit = -1e18;
        for (auto& [split, tgt] : target) {
            double deficit = tgt - filled[split];
            if (deficit > bestDeficit) { bestDeficit = deficit; best = split; }
        }
        for (auto idx : groups[g]) items_[idx].split = best;
        filled[best] += groups[g].size();
    }
}

std::map<std::string, std::size_t> DatasetPipeline::splitCounts() const {
    std::map<std::string, std::size_t> out;
    for (auto& it : items_) out[it.split.empty() ? "unassigned" : it.split]++;
    return out;
}
std::map<std::string, std::size_t> DatasetPipeline::licenseCounts() const {
    std::map<std::string, std::size_t> out;
    for (auto& it : items_) out[toString(it.license)]++;
    return out;
}
bool DatasetPipeline::hasLeakage() const {
    std::map<std::string, std::string> groupSplit;
    for (auto& it : items_) {
        if (it.split.empty()) continue;
        auto [pos, inserted] = groupSplit.emplace(it.groupId, it.split);
        if (!inserted && pos->second != it.split) return true;
    }
    return false;
}
std::string DatasetPipeline::version(const std::string& semver) const {
    std::vector<std::string> parts;
    for (auto& it : items_)
        parts.push_back(it.id + "|" + it.contentHash + "|" + it.split + "|" +
                        toString(it.license));
    std::sort(parts.begin(), parts.end());
    std::string acc;
    for (auto& p : parts) acc += p + "\n";
    std::ostringstream o;
    o << semver << "+" << std::hex << (hashStr(acc) & 0xffffffffffffull);
    return o.str();
}
std::string DatasetPipeline::manifestJson(const std::string& semver) const {
    std::ostringstream o;
    o << "{\n  \"dataset\": \"lumen-track\",\n  \"version\": \"" << version(semver)
      << "\",\n  \"items\": " << items_.size() << ",\n  \"splits\": {";
    bool first = true;
    for (auto& [k, v] : splitCounts()) {
        o << (first ? "" : ", ") << "\"" << k << "\": " << v; first = false;
    }
    o << "},\n  \"licences\": {";
    first = true;
    for (auto& [k, v] : licenseCounts()) {
        o << (first ? "" : ", ") << "\"" << k << "\": " << v; first = false;
    }
    o << "},\n  \"leakage\": " << (hasLeakage() ? "true" : "false") << ",\n  \"entries\": [\n";
    for (std::size_t i = 0; i < items_.size(); ++i) {
        auto& it = items_[i];
        o << "    {\"id\": \"" << jsonEscape(it.id) << "\", \"group\": \""
          << jsonEscape(it.groupId) << "\", \"source\": \"" << jsonEscape(it.sourceId)
          << "\", \"licence\": \"" << toString(it.license) << "\", \"split\": \"" << it.split
          << "\", \"contentHash\": \"" << jsonEscape(it.contentHash)
          << "\", \"provenance\": \"" << jsonEscape(it.provenance) << "\"}"
          << (i + 1 < items_.size() ? "," : "") << "\n";
    }
    o << "  ]\n}\n";
    return o.str();
}

}  // namespace lumen::track
