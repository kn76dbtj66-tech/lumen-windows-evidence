#pragma once
// Smart Model Matching: resolve a requested fixture (from a show file, a
// rider, another console's patch) against the library, degrading honestly:
//
//   Exact           same manufacturer + model (+ requested mode if given)
//   Equivalent      different model, same footprint and attribute set
//   Similar         close model/layout, differences declared
//   Parametric      no close model: a definition synthesised from the
//                   requested parameters (category/attributes/pixels)
//   GenericFallback a bundled generic definition of the right family, or a
//                   minimal synthesised generic when nothing else exists
//
// Anything below Exact sets isApproximate and carries a human-readable
// `approximation` declaration plus the concrete `differences`. A match is
// never silently presented as the requested fixture.
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fixtures {

struct MatchRequest {
    std::string manufacturer;
    std::string model;
    std::optional<std::string> modeName;   // requested mode, if the source named one
    std::optional<int> footprint;          // requested DMX footprint, if known
    std::vector<std::string> attributes;   // attributes the show actually uses
    std::optional<std::string> category;   // OFL category / type word
    std::optional<int> pixelCount;
    bool allowParametric = true;
    bool allowGenericFallback = true;
};

enum class MatchKind { Exact, Equivalent, Similar, Parametric, GenericFallback, None };

const char* toString(MatchKind kind);

struct MatchResult {
    MatchKind kind = MatchKind::None;
    const FixtureDefinition* fixture = nullptr; // library fixture, when used
    std::string modeName;                       // chosen mode of `fixture`
    // Synthesised definition for Parametric / synthesised GenericFallback.
    std::optional<FixtureDefinition> generated;
    double score = 0.0; // 0..1 similarity of the chosen match to the request
    bool isApproximate = false;
    std::string approximation;           // declaration, empty only for Exact
    std::vector<std::string> differences;
    std::vector<std::string> explanations;

    // The definition to patch with, whichever form the match took.
    const FixtureDefinition* definition() const {
        return fixture ? fixture : (generated ? &*generated : nullptr);
    }
};

MatchResult matchModel(const std::vector<FixtureDefinition>& library, const MatchRequest& request);

// Build a parametric definition from requested attributes/category/pixels.
// Channel order follows a conventional layout (position, dimmer/shutter,
// colour, beam, control). The result is marked provenance.original with an
// explicit "parametric approximation" comment.
FixtureDefinition buildParametricFixture(const MatchRequest& request);

} // namespace lumen::fixtures
