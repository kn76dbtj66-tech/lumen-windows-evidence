#pragma once
// Open Fixture Library (OFL) JSON importer.
//
// Implements the real OFL fixture schema as published at
// open-fixture-library.org: name/shortName/categories/meta/comment/links,
// physical (dimensions, weight, power, DMXconnector, bulb, lens),
// availableChannels + templateChannels with capability/capabilities,
// fineChannelAliases, defaultValue/highlightValue (number or "50%"),
// matrix (pixelCount, nested pixelKeys, pixelGroups) and modes whose
// channels may be strings, null (empty slot) or matrixChannels inserts
// (repeatFor eachPixelABC/eachPixelXYZ/eachPixelGroup, channelOrder
// perPixel/perChannel).
//
// In OFL the manufacturer is the directory name, not a file field, so it is
// passed in; a top-level "manufacturer" extension field (used by LUMEN's
// bundled originals) is honoured when no hint is given. Optional top-level
// "license"/"revision"/"provenance" extension fields are read into the
// model's provenance; plain OFL files simply leave them unknown.
#include <string>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fixtures {

// Parse one OFL fixture JSON document. Errors are fatal (no fixture);
// warnings describe recoverable oddities (undefined channel referenced by a
// mode, overlapping capability ranges, unknown category, ...).
ImportResult parseOflJson(const std::string& text, const std::string& manufacturerHint = "");

// True for the category names defined by the OFL schema.
bool isKnownOflCategory(const std::string& category);

} // namespace lumen::fixtures
