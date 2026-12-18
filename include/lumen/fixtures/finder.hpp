#pragma once
// Fixture Finder: "I have an unknown fixture in front of me" -> ranked
// library candidates with an honest classification and explanations.
//
// Core rule: missing data is NOT a match. A field the user did not describe
// contributes no evidence for or against a candidate, is listed in
// missingData, and caps how confident the classification may be (an Exact
// verdict needs the footprint plus a function for every channel).
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fixtures {

struct UnknownFixture {
    std::optional<int> channelCount;              // observed DMX footprint
    // Observed channel functions/attributes in DMX order. Use canonical
    // attributes ("Dimmer", "Pan", "ColorAdd_R", ...) or OFL capability
    // types ("Intensity", "ColorIntensity") or plain words ("red", "gobo");
    // they are normalised. "" or "?" marks a channel whose function is
    // unknown -- it occupies a slot but matches nothing.
    std::vector<std::string> channelFunctions;
    // Resolution per attribute, e.g. {{"Pan",16},{"Tilt",16}}. Attributes
    // not listed are unknown, not assumed 8-bit.
    std::map<std::string, int> resolutionBits;
    std::optional<int> pixelCount;                // total pixels, if a matrix/bar
    std::optional<std::pair<int, int>> pixelGrid; // columns x rows, if known
    std::optional<std::string> category;          // OFL category or plain type word
    std::optional<std::string> manufacturerHint;  // partial/illegible label text
    std::optional<std::string> modelHint;
};

enum class FinderClass {
    Exact,      // footprint + every channel function + all described data agree
    Equivalent, // same capability set/footprint, different order or naming
    Similar,    // strong overlap, some described data disagrees
    Ambiguous,  // several candidates fit the described data equally well
    Partial,    // only part of the description fits
    NoMatch,    // nothing in the library fits
};

const char* toString(FinderClass cls);

struct FinderCandidate {
    const FixtureDefinition* fixture = nullptr;
    std::string modeName;
    FinderClass classification = FinderClass::NoMatch;
    double score = 0.0;      // 0..1 evidence score over described fields only
    double confidence = 0.0; // score discounted by how much was described
    std::vector<std::string> explanations; // what agrees, concretely
    std::vector<std::string> mismatches;   // what disagrees, concretely
    std::vector<std::string> missingData;  // fields not described (not matches)
};

struct FinderResult {
    std::vector<FinderCandidate> candidates; // ranked, best first
    FinderClass overall = FinderClass::NoMatch;
    std::vector<std::string> missingData;    // description-level gaps
    std::string summary;
};

// Normalise a user-typed function word to a canonical attribute.
// Returns "" for unknown markers ("", "?", "unknown").
std::string normaliseFunctionWord(const std::string& word);

FinderResult findFixture(const std::vector<FixtureDefinition>& library,
                         const UnknownFixture& unknown, int maxCandidates = 10);

} // namespace lumen::fixtures
