#pragma once
// Contextual preference adapters: one global adapter plus a specialist
// per show section (intro/verse/chorus/drop/...). A specialist only
// earns influence as its own feedback accumulates — hierarchical
// shrinkage alpha = n / (n + k) blends it with the global adapter, so
// a section with three examples cannot hijack the ranking, and an
// unseen section falls back to global taste exactly.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/teach2/online.hpp"

namespace lumen::teach2 {

struct ContextualConfig {
    double shrinkageK = 25.0;      // examples for alpha = 0.5
    std::size_t maxSections = 32;  // new sections beyond this: global only
    OnlineConfig online;           // per-learner SGD settings
    bool valid(std::string* error = nullptr) const;
};

class ContextualAdapters {
public:
    explicit ContextualAdapters(AdapterWeights prior,
                                ContextualConfig config = {});

    // Updates the global learner always, plus the example's section
    // specialist when the section name is usable (see normalizeSection).
    struct Report {
        bool applied = false;
        std::string error;
        std::string section;       // normalized section actually trained
        bool sectionTrained = false;
        bool driftAlarm = false;   // global or section drift
    };
    Report update(const PreferenceExample& ex);

    // Blended weights for a section (global when unknown/empty).
    AdapterWeights weightsFor(const std::string& section) const;
    double probability(const SceneFeatures& s, const ShowContext& c) const {
        return weightsFor(c.section).probability(s, c);
    }
    double preferenceProbability(const SceneFeatures& a,
                                 const SceneFeatures& b,
                                 const ShowContext& c) const {
        return weightsFor(c.section).preferenceProbability(a, b, c);
    }

    double alphaFor(const std::string& section) const;  // 0 = pure global
    std::uint64_t sectionUpdates(const std::string& section) const;
    std::vector<std::string> sections() const;  // sorted
    OnlineStats globalStats() const { return global_.stats(); }
    std::optional<OnlineStats> sectionStats(const std::string& section) const;
    bool resetSection(const std::string& section);
    std::size_t pruneSections(std::uint64_t minUpdates);  // returns removed
    void setFrozen(bool frozen);
    bool frozen() const { return global_.frozen(); }

    // Lowercase [a-z0-9_-], max 32 chars; empty result = unusable name.
    static std::string normalizeSection(const std::string& raw);

    // Line-based persistence (documented in src/teach2/README.md).
    std::string serialize() const;
    bool deserialize(const std::string& text, std::string* error = nullptr);
    std::string summaryJson() const;

private:
    ContextualConfig cfg_;
    OnlineLearner global_;
    std::map<std::string, OnlineLearner> sections_;
};

}  // namespace lumen::teach2
