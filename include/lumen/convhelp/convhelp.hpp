#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::convhelp {

// A stable in-app destination. The anchor may be empty.
struct DeepLinkTarget {
    std::string workspace;
    std::string panel;
    std::string anchor;

    bool operator==(const DeepLinkTarget&) const = default;
};

// Original demo help content, indexed by its text and keywords.
struct FeatureEntry {
    std::string id;
    std::string title;
    std::string summary;
    std::string workspace;
    std::vector<std::string> keywords;
    DeepLinkTarget target;

    bool operator==(const FeatureEntry&) const = default;
};

// A demo troubleshooting path from one symptom to ordered checks.
struct TroubleshootingFlow {
    std::string id;
    std::string symptom;
    std::vector<std::string> checks;
    DeepLinkTarget target;

    bool operator==(const TroubleshootingFlow&) const = default;
};

struct KnowledgeIndex {
    std::vector<FeatureEntry> features;
    std::vector<TroubleshootingFlow> troubleshooting;

    bool operator==(const KnowledgeIndex&) const = default;
};

struct SearchResult {
    FeatureEntry feature;
    double score{0.0};
};

// Weighted term overlap with inverse-document-frequency-like weighting.
// This is deterministic text search, not language-model inference.
std::vector<SearchResult> ranked_lookup(
    const KnowledgeIndex& index,
    const std::vector<std::string>& tags);

KnowledgeIndex make_demo_index();

// Encoding throws std::invalid_argument when the index is invalid.
// Decoding returns nullopt for malformed or invalid data and may fill error.
std::string encode_index(const KnowledgeIndex& index);
std::optional<KnowledgeIndex> decode_index(
    std::string_view encoded,
    std::string* error = nullptr);

}  // namespace lumen::convhelp
