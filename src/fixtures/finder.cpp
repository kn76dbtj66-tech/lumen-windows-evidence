#include "lumen/fixtures/finder.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cmath>
#include <map>
#include <string_view>

#include "lumen/fixtures/browser.hpp" // fuzzyTokenScore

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
std::string squash(const std::string& s) { // lower, drop separators
    std::string out;
    for (const char c : s)
        if (std::isalnum(static_cast<unsigned char>(c))) out += lc(c);
    return out;
}
bool equalCi(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lc(a[i]) != lc(b[i])) return false;
    return true;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    if (needle.size() > hay.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i)
        if (equalCi(hay.substr(i, needle.size()), needle)) return true;
    return false;
}
bool hasCategoryCi(const FixtureDefinition& f, std::string_view category) {
    for (const auto& c : f.categories)
        if (equalCi(c, category)) return true;
    return false;
}
// FixtureDefinition::isMovingHead() without building distinctAttributes().
bool isMovingHeadCheap(const FixtureDefinition& f) {
    if (hasCategoryCi(f, "Moving Head")) return true;
    bool pan = false, tilt = false;
    for (const auto& [key, ch] : f.channels) {
        (void)key;
        if (ch.isFine()) continue;
        if (ch.attribute == "Pan") pan = true;
        else if (ch.attribute == "Tilt") tilt = true;
        if (pan && tilt) return true;
    }
    return pan && tilt;
}

// d is the already-lowercased described category. Same rules as before,
// allocation-free except the model+categories haystack (once per fixture).
bool categoryMatches(const FixtureDefinition& f, const std::string& d) {
    for (const auto& c : f.categories)
        if (equalCi(c, d) || containsCi(c, d) || containsCi(d, c)) return true;
    // Plain type words matched against model/category text: the virtual
    // haystack lower(model) + " " + lower(cat) + ... searched without
    // materialising it (segment walk per position).
    const auto hayContains = [&](std::string_view needle) {
        // A substring without a space cannot cross a segment boundary;
        // one with spaces can only span where its spaces align with
        // boundary spaces, so only those start positions need checking
        // against the virtual haystack lower(model)+" "+lower(cat)+...
        if (containsCi(f.model, needle)) return true;
        for (const auto& c : f.categories)
            if (containsCi(c, needle)) return true;
        if (needle.find(' ') == std::string_view::npos) return false;
        std::size_t total = f.model.size();
        for (const auto& c : f.categories) total += 1 + c.size();
        if (needle.size() > total) return false;
        const auto hayAt = [&](std::size_t i) -> char {
            if (i < f.model.size()) return lc(f.model[i]);
            i -= f.model.size();
            for (const auto& c : f.categories) {
                if (i == 0) return ' ';
                if (i - 1 < c.size()) return lc(c[i - 1]);
                i -= 1 + c.size();
            }
            return '\0';
        };
        std::size_t boundary = f.model.size(); // index of first separator
        for (std::size_t seg = 0; seg < f.categories.size(); ++seg) {
            for (std::size_t k = 0; k < needle.size(); ++k) {
                if (needle[k] != ' ' || boundary < k) continue;
                const std::size_t start = boundary - k;
                if (start + needle.size() > total) continue;
                bool match = true;
                for (std::size_t j = 0; j < needle.size(); ++j)
                    if (hayAt(start + j) != needle[j]) { match = false; break; }
                if (match) return true;
            }
            boundary += 1 + f.categories[seg].size();
        }
        return false;
    };
    if (hayContains(d)) return true;
    if ((d == "par" || d == "led par") && hayContains("par")) return true;
    if (d == "moving head" && isMovingHeadCheap(f)) return true;
    if (d == "wash" && isMovingHeadCheap(f) && f.optics.beamAngleMaxDeg &&
        *f.optics.beamAngleMaxDeg >= 25)
        return true;
    if ((d == "bar" || d == "pixel bar") && hasCategoryCi(f, "Pixel Bar")) return true;
    if ((d == "matrix" || d == "pixel matrix") && hasCategoryCi(f, "Matrix")) return true;
    return false;
}

// One raw per-slot attribute of a mode, fine channels as "<Attr>Fine" so
// positions line up with the observed DMX footprint. View only: no strings
// are built while scoring every mode in the library.
struct RawAttr {
    const std::string* attr = nullptr; // channel attribute, or nullptr
    const char* literal = nullptr;     // "NoFunction" / "Unknown"
    bool fine = false;
    int resolutionBits = 0;
    bool equals(const std::string& described) const {
        if (literal) return described == literal;
        if (!fine) return described == *attr;
        return described.size() == attr->size() + 4 &&
               described.compare(0, attr->size(), *attr) == 0 &&
               described.compare(attr->size(), 4, "Fine") == 0;
    }
};

// Lightweight scored mode; explanation/mismatch strings are materialised
// only for candidates that survive ranking (<= maxCandidates), from the
// component outcomes recorded here. Scores/classification are identical.
struct Scored {
    const FixtureDefinition* fixture = nullptr;
    const Mode* mode = nullptr;
    std::size_t fixtureIndex = 0;
    FinderClass classification = FinderClass::NoMatch;
    double score = 0.0, confidence = 0.0;
    bool footprintMatch = false;
    bool functionsComplete = false;
    bool functionsAllMatch = false;
    bool multisetEqual = false;
    bool anyMismatch = false;
    bool ambiguous = false;
    int matched = 0;
    // Component outcomes for deferred explanation building.
    bool categoryOk = false;
    bool pixelOk = false, pixelTransposed = false;
    double hintManufacturerBest = -1.0, hintModelBest = -1.0; // -1: not described
    struct ResolutionDetail {
        std::string attr;
        int bits = 0;
        bool found = false;
        int foundBits = 0;
        bool ok = false;
    };
    int resolutionOffset = -1; // into flat side storage, only when described
    int resolutionCount = 0;
};

// displayName() comparison without building either string: chunk-wise
// memcmp over the (manufacturer, " ", model) segments.
int compareDisplayName(const FixtureDefinition& a, const FixtureDefinition& b) {
    struct Segments {
        const char* ptr[3];
        std::size_t len[3];
        int count;
    };
    const auto segments = [](const FixtureDefinition& f) {
        if (f.manufacturer.empty())
            return Segments{{f.model.data(), nullptr, nullptr}, {f.model.size(), 0, 0}, 1};
        if (f.model.empty())
            return Segments{{f.manufacturer.data(), nullptr, nullptr},
                            {f.manufacturer.size(), 0, 0}, 1};
        return Segments{{f.manufacturer.data(), " ", f.model.data()},
                        {f.manufacturer.size(), 1, f.model.size()}, 3};
    };
    Segments sa = segments(a), sb = segments(b);
    int ia = 0, ib = 0;
    std::size_t oa = 0, ob = 0;
    while (ia < sa.count && ib < sb.count) {
        const std::size_t chunk = std::min(sa.len[ia] - oa, sb.len[ib] - ob);
        const int cmp = std::memcmp(sa.ptr[ia] + oa, sb.ptr[ib] + ob, chunk);
        if (cmp != 0) return cmp < 0 ? -1 : 1;
        oa += chunk;
        ob += chunk;
        if (oa == sa.len[ia]) { ++ia; oa = 0; }
        if (ob == sb.len[ib]) { ++ib; ob = 0; }
    }
    const bool aDone = ia >= sa.count, bDone = ib >= sb.count;
    return aDone == bDone ? 0 : (aDone ? -1 : 1);
}

} // namespace

const char* toString(FinderClass cls) {
    switch (cls) {
        case FinderClass::Exact: return "Exact";
        case FinderClass::Equivalent: return "Equivalent";
        case FinderClass::Similar: return "Similar";
        case FinderClass::Ambiguous: return "Ambiguous";
        case FinderClass::Partial: return "Partial";
        case FinderClass::NoMatch: return "NoMatch";
    }
    return "NoMatch";
}

std::string normaliseFunctionWord(const std::string& word) {
    const std::string w = squash(word);
    if (w.empty() || w == "unknown" || w == "none" || word == "?") return "";
    static const std::map<std::string, std::string> table = {
        {"dimmer", "Dimmer"}, {"intensity", "Dimmer"}, {"masterdimmer", "Dimmer"},
        {"pan", "Pan"}, {"panfine", "PanFine"}, {"finepan", "PanFine"},
        {"tilt", "Tilt"}, {"tiltfine", "TiltFine"}, {"finetilt", "TiltFine"},
        {"red", "ColorAdd_R"}, {"r", "ColorAdd_R"}, {"coloraddr", "ColorAdd_R"},
        {"green", "ColorAdd_G"}, {"g", "ColorAdd_G"}, {"coloraddg", "ColorAdd_G"},
        {"blue", "ColorAdd_B"}, {"b", "ColorAdd_B"}, {"coloraddb", "ColorAdd_B"},
        {"white", "ColorAdd_W"}, {"w", "ColorAdd_W"}, {"coloraddw", "ColorAdd_W"},
        {"amber", "ColorAdd_A"}, {"a", "ColorAdd_A"}, {"coloradda", "ColorAdd_A"},
        {"uv", "ColorAdd_UV"}, {"ultraviolet", "ColorAdd_UV"}, {"coloradduv", "ColorAdd_UV"},
        {"lime", "ColorAdd_Lime"}, {"cyan", "ColorAdd_C"}, {"magenta", "ColorAdd_M"},
        {"yellow", "ColorAdd_Y"}, {"warmwhite", "ColorAdd_WW"}, {"coldwhite", "ColorAdd_CW"},
        {"cto", "CTO"}, {"ctb", "CTB"}, {"ctc", "CTC"},
        {"colortemperature", "ColorTemp"}, {"colortemp", "ColorTemp"}, {"cct", "ColorTemp"},
        {"colorpreset", "ColorPreset"}, {"colormacro", "ColorPreset"}, {"macro", "ColorPreset"},
        {"colorwheel", "ColorWheel"}, {"colourwheel", "ColorWheel"},
        {"gobo", "Gobo"}, {"gobowheel", "Gobo"}, {"goborotation", "GoboRot"},
        {"goborot", "GoboRot"}, {"goboindex", "GoboRot"},
        {"shutter", "Shutter"}, {"shutterstrobe", "Shutter"}, {"strobe", "Shutter"},
        {"strobereate", "StrobeRate"}, {"stroberate", "StrobeRate"}, {"strobespeed", "StrobeRate"},
        {"zoom", "Zoom"}, {"focus", "Focus"}, {"iris", "Iris"}, {"frost", "Frost"},
        {"prism", "Prism"}, {"prismrotation", "PrismRot"}, {"prismrot", "PrismRot"},
        {"beamangle", "BeamAngle"}, {"pantiltspeed", "PanTiltSpeed"},
        {"speed", "Speed"}, {"effect", "Effect"}, {"effectspeed", "EffectSpeed"},
        {"fog", "Fog"}, {"fogoutput", "FogOutput"}, {"haze", "FogOutput"},
        {"fan", "Generic_Fan"}, {"reset", "Maintenance"}, {"maintenance", "Maintenance"},
        {"nofunction", "NoFunction"}, {"empty", "NoFunction"}, {"unused", "NoFunction"},
        {"sound", "SoundSensitivity"}, {"soundsensitivity", "SoundSensitivity"},
        {"rotation", "Rotation"}, {"blade", "Blade"},
    };
    const auto it = table.find(w);
    if (it != table.end()) return it->second;
    // Already-canonical attributes pass through (case-insensitive match on a
    // known set is handled by the table for the common ones); anything else
    // is kept verbatim so Generic_* attributes can still match exactly.
    return word;
}

FinderResult findFixture(const std::vector<FixtureDefinition>& library,
                         const UnknownFixture& unknown, int maxCandidates) {
    FinderResult result;
    // Description-level gaps: listed, never treated as matches.
    if (!unknown.channelCount) result.missingData.push_back("channel count");
    std::vector<std::string> described;
    described.reserve(unknown.channelFunctions.size());
    for (const auto& fn : unknown.channelFunctions) described.push_back(normaliseFunctionWord(fn));
    const int knownFunctions = static_cast<int>(
        std::count_if(described.begin(), described.end(), [](const std::string& s) { return !s.empty(); }));
    if (knownFunctions == 0)
        result.missingData.push_back("channel functions");
    else if (unknown.channelCount && knownFunctions < *unknown.channelCount)
        result.missingData.push_back("functions for " +
                                     std::to_string(*unknown.channelCount - knownFunctions) +
                                     " of " + std::to_string(*unknown.channelCount) + " channels");
    if (unknown.resolutionBits.empty()) result.missingData.push_back("channel resolution");
    if (!unknown.pixelCount && !unknown.pixelGrid) result.missingData.push_back("pixel count/layout");
    if (!unknown.category) result.missingData.push_back("fixture type/category");
    if (!unknown.manufacturerHint && !unknown.modelHint)
        result.missingData.push_back("manufacturer/model markings");

    // How much of the picture was described, 0..1 (confidence discount).
    double describedFraction = 0.0;
    if (unknown.channelCount) describedFraction += 0.25;
    if (knownFunctions > 0) {
        const double coverage = unknown.channelCount && *unknown.channelCount > 0
                                    ? std::min(1.0, static_cast<double>(knownFunctions) /
                                                        *unknown.channelCount)
                                    : 0.5;
        describedFraction += 0.40 * coverage;
    }
    if (!unknown.resolutionBits.empty()) describedFraction += 0.10;
    if (unknown.pixelCount || unknown.pixelGrid) describedFraction += 0.10;
    if (unknown.category) describedFraction += 0.075;
    if (unknown.manufacturerHint || unknown.modelHint) describedFraction += 0.075;
    describedFraction = std::min(1.0, describedFraction);

    // Description-side values normalised once, not per fixture/mode.
    const std::string categoryLower = unknown.category ? lower(*unknown.category) : std::string{};
    std::vector<std::pair<std::string, int>> resolutionWanted;
    for (const auto& [attrRaw, bits] : unknown.resolutionBits)
        resolutionWanted.push_back({normaliseFunctionWord(attrRaw), bits});

    std::size_t totalModes = 0;
    for (const auto& f : library) totalModes += f.modes.size();
    std::vector<Scored> scored;
    scored.reserve(totalModes);
    std::vector<Scored::ResolutionDetail> resolutionDetails;
    if (!resolutionWanted.empty())
        resolutionDetails.reserve(totalModes * resolutionWanted.size());
    std::vector<RawAttr> raw;      // scratch, reused across modes
    // Per-fixture channel-key hash (open addressing, scratch reused across
    // fixtures) instead of a std::map tree walk per mode slot.
    std::vector<std::pair<std::string_view, const Channel*>> channelHash;
    const auto hashKey = [](std::string_view key) {
        std::size_t h = 1469598103934665603ull;
        for (const char c : key) { h ^= static_cast<unsigned char>(c); h *= 1099511628211ull; }
        return h;
    };
    std::vector<char> rawUsed;     // scratch for multiset matching
    std::vector<std::pair<const std::string*, int>> modeResolution; // scratch

    for (std::size_t fi = 0; fi < library.size(); ++fi) {
        const auto& fixture = library[fi];
        // Fixture-level components (identical for every mode) computed once.
        const bool categoryOk = unknown.category && categoryMatches(fixture, categoryLower);
        const int pixelHave = fixture.matrix ? fixture.matrix->pixelTotal() : 0;
        bool pixelOk = false, pixelTransposed = false;
        if (unknown.pixelCount || unknown.pixelGrid) {
            if (unknown.pixelCount) pixelOk = pixelHave == *unknown.pixelCount;
            if (unknown.pixelGrid && fixture.matrix) {
                const auto [cols, rows] = *unknown.pixelGrid;
                pixelOk = fixture.matrix->pixelCount[0] == cols &&
                          std::max(1, fixture.matrix->pixelCount[1]) == rows;
                if (!pixelOk && fixture.matrix->pixelCount[0] == rows &&
                    std::max(1, fixture.matrix->pixelCount[1]) == cols)
                    pixelTransposed = true;
            }
        }
        const auto hintBest = [](const std::optional<std::string>& text,
                                 const std::string& field) {
            if (!text) return -1.0;
            double best = fuzzyTokenScore(*text, field);
            // Also try each word of the field.
            std::size_t i = 0;
            while (i < field.size()) {
                if (!std::isalnum(static_cast<unsigned char>(field[i]))) { ++i; continue; }
                std::size_t j = i;
                while (j < field.size() &&
                       std::isalnum(static_cast<unsigned char>(field[j])))
                    ++j;
                best = std::max(best, fuzzyTokenScore(*text, field.substr(i, j - i)));
                i = j;
            }
            return best;
        };
        const bool needChannels = knownFunctions > 0 || !resolutionWanted.empty();
        std::size_t hashSize = 16;
        while (hashSize < fixture.channels.size() * 4) hashSize *= 2;
        if (needChannels) {
            channelHash.assign(hashSize, {std::string_view{}, nullptr});
            for (const auto& [key, ch] : fixture.channels) {
            std::size_t slot = hashKey(key) & (hashSize - 1);
                while (channelHash[slot].second) slot = (slot + 1) & (hashSize - 1);
                channelHash[slot] = {key, &ch};
            }
        }
        const auto channelByKey = [&](const std::string& key) -> const Channel* {
            std::size_t slot = hashKey(key) & (hashSize - 1);
            while (const Channel* ch = channelHash[slot].second) {
                if (channelHash[slot].first == std::string_view(key)) return ch;
                slot = (slot + 1) & (hashSize - 1);
            }
            return nullptr;
        };
        const double hintManufacturerBest = hintBest(unknown.manufacturerHint, fixture.manufacturer);
        const double hintModelBest = hintBest(unknown.modelHint, fixture.model);

        for (const auto& mode : fixture.modes) {
            Scored s;
            s.fixture = &fixture;
            s.mode = &mode;
            s.fixtureIndex = fi;
            s.categoryOk = categoryOk;
            s.pixelOk = pixelOk;
            s.pixelTransposed = pixelTransposed;
            s.hintManufacturerBest = hintManufacturerBest;
            s.hintModelBest = hintModelBest;

            double earned = 0.0, possible = 0.0;
            const auto component = [&](double weight, double fraction) {
                possible += weight;
                earned += weight * std::clamp(fraction, 0.0, 1.0);
            };

            // Footprint.
            if (unknown.channelCount) {
                s.footprintMatch = mode.footprint() == *unknown.channelCount;
                if (s.footprintMatch) {
                    component(3.0, 1.0);
                } else {
                    const double closeness =
                        1.0 - std::min(1.0, std::abs(mode.footprint() - *unknown.channelCount) /
                                                static_cast<double>(std::max(1, *unknown.channelCount)));
                    component(3.0, 0.35 * closeness);
                    s.anyMismatch = true;
                }
            }

            // Channel functions, positionally and as a multiset.
            if (knownFunctions > 0) {
            raw.clear();
            raw.reserve(mode.channels.size());
            for (const auto& key : mode.channels) {
                if (!key) { raw.push_back(RawAttr{nullptr, "NoFunction", false}); continue; }
                const Channel* ch = channelByKey(*key);
                if (!ch) { raw.push_back(RawAttr{nullptr, "Unknown", false}); continue; }
                raw.push_back(RawAttr{&ch->attribute, nullptr, ch->isFine(), ch->resolutionBits});
            }
            if (knownFunctions > 0) {
                int matched = 0;
                for (std::size_t i = 0; i < described.size(); ++i) {
                    if (described[i].empty()) continue;
                    if (i < raw.size() && raw[i].equals(described[i])) ++matched;
                }
                s.matched = matched;
                const double positional = static_cast<double>(matched) / knownFunctions;
                component(5.0, positional);
                s.functionsComplete = unknown.channelCount &&
                                      knownFunctions >= *unknown.channelCount &&
                                      static_cast<int>(described.size()) >= mode.footprint();
                s.functionsAllMatch = matched == knownFunctions &&
                                      static_cast<int>(described.size()) <= mode.footprint();
                if (matched < knownFunctions) s.anyMismatch = true;
                // Multiset equality without building string multisets.
                s.multisetEqual = static_cast<int>(raw.size()) == knownFunctions;
                if (s.multisetEqual) {
                    rawUsed.assign(raw.size(), 0);
                    for (const auto& d : described) {
                        if (d.empty()) continue;
                        bool found = false;
                        for (std::size_t i = 0; i < raw.size(); ++i) {
                            if (!rawUsed[i] && raw[i].equals(d)) {
                                rawUsed[i] = 1;
                                found = true;
                                break;
                            }
                        }
                        if (!found) { s.multisetEqual = false; break; }
                    }
                }
            }

            }
            // Resolution.
            if (!resolutionWanted.empty()) {
                // First coarse channel per attribute, in mode order
                // (reusing the raw slot scan; built here if functions
                // were not described).
                if (knownFunctions == 0) {
                    raw.clear();
                    raw.reserve(mode.channels.size());
                    for (const auto& key : mode.channels) {
                        if (!key) { raw.push_back(RawAttr{nullptr, "NoFunction", false, 0}); continue; }
                        const Channel* ch = channelByKey(*key);
                        if (!ch) { raw.push_back(RawAttr{nullptr, "Unknown", false, 0}); continue; }
                        raw.push_back(RawAttr{&ch->attribute, nullptr, ch->isFine(),
                                              ch->resolutionBits});
                    }
                }
                modeResolution.clear();
                for (const auto& slot : raw) {
                    if (!slot.attr || slot.fine) continue;
                    bool seen = false;
                    for (const auto& [attr, bits] : modeResolution) {
                        (void)bits;
                        if (*attr == *slot.attr) { seen = true; break; }
                    }
                    if (!seen) modeResolution.push_back({slot.attr, slot.resolutionBits});
                }
                int ok = 0;
                s.resolutionOffset = static_cast<int>(resolutionDetails.size());
                s.resolutionCount = static_cast<int>(resolutionWanted.size());
                for (const auto& [attr, bits] : resolutionWanted) {
                    Scored::ResolutionDetail detail;
                    detail.attr = attr;
                    detail.bits = bits;
                    for (const auto& [modeAttr, modeBits] : modeResolution) {
                        if (*modeAttr == attr) {
                            detail.found = true;
                            detail.foundBits = modeBits;
                            break;
                        }
                    }
                    detail.ok = detail.found && detail.foundBits == bits;
                    if (detail.ok) ++ok;
                    else s.anyMismatch = true;
                    resolutionDetails.push_back(std::move(detail));
                }
                component(1.5, static_cast<double>(ok) /
                                   static_cast<double>(resolutionWanted.size()));
            }

            // Pixels.
            if (unknown.pixelCount || unknown.pixelGrid) {
                component(1.5, pixelOk ? 1.0 : 0.0);
                if (!pixelOk) s.anyMismatch = true;
            }

            // Category / type.
            if (unknown.category) {
                component(1.0, categoryOk ? 1.0 : 0.0);
                if (!categoryOk) s.anyMismatch = true;
            }

            // Label hints.
            if (unknown.manufacturerHint) {
                component(1.0, hintManufacturerBest);
                if (hintManufacturerBest < 0.45) s.anyMismatch = true;
            }
            if (unknown.modelHint) {
                component(1.0, hintModelBest);
                if (hintModelBest < 0.45) s.anyMismatch = true;
            }

            s.score = possible > 0 ? earned / possible : 0.0;
            s.confidence = s.score * describedFraction;

            // Classification. Exact demands complete channel evidence and no
            // disagreement anywhere described; missing fields neither help
            // nor (by themselves) block it, but they cap confidence above.
            if (s.footprintMatch && s.functionsComplete && s.functionsAllMatch && !s.anyMismatch)
                s.classification = FinderClass::Exact;
            else if (s.multisetEqual && (s.footprintMatch || !unknown.channelCount))
                // Same functions, different order: positional score is low by
                // construction, so equivalence must not require a high score.
                s.classification = FinderClass::Equivalent;
            else if (s.footprintMatch && s.functionsAllMatch && knownFunctions > 0 &&
                     s.score >= 0.8)
                s.classification = FinderClass::Equivalent; // fits, but not fully described
            else if (s.score >= 0.65)
                s.classification = FinderClass::Similar;
            else if (s.score >= 0.35)
                s.classification = FinderClass::Partial;
            else
                s.classification = FinderClass::NoMatch;

            scored.push_back(std::move(s));
        }
    }

    // Rank fixtures by display name once (equal names share a rank, so the
    // stable sort below preserves library order on full ties, as before),
    // then sort indices instead of moving Scored objects.
    std::vector<int> fixtureRank(library.size(), 0);
    {
        std::vector<std::size_t> byDisplay(library.size());
        for (std::size_t i = 0; i < library.size(); ++i) byDisplay[i] = i;
        std::stable_sort(byDisplay.begin(), byDisplay.end(), [&](std::size_t a, std::size_t b) {
            return compareDisplayName(library[a], library[b]) < 0;
        });
        int rank = 0;
        for (std::size_t i = 0; i < byDisplay.size(); ++i) {
            if (i > 0 && compareDisplayName(library[byDisplay[i - 1]], library[byDisplay[i]]) != 0)
                ++rank;
            fixtureRank[byDisplay[i]] = rank;
        }
    }
    std::vector<std::size_t> order(scored.size());
    for (std::size_t i = 0; i < scored.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t ia, std::size_t ib) {
        const Scored& a = scored[ia];
        const Scored& b = scored[ib];
        if (a.score != b.score) return a.score > b.score;
        if (a.confidence != b.confidence) return a.confidence > b.confidence;
        return fixtureRank[a.fixtureIndex] < fixtureRank[b.fixtureIndex];
    });
    // One candidate per fixture: its best mode.
    std::vector<Scored*> ranked;
    ranked.reserve(std::min(scored.size(), library.size()));
    std::vector<char> seen(library.size(), 0);
    for (const std::size_t idx : order) {
        Scored& s = scored[idx];
        if (seen[s.fixtureIndex]) continue;
        seen[s.fixtureIndex] = 1;
        ranked.push_back(&s);
    }

    // Materialise a kept candidate, rebuilding the exact explanation /
    // mismatch strings (same wording and order) from recorded outcomes.
    const auto buildCandidate = [&](const Scored& s) {
        FinderCandidate cand;
        cand.fixture = s.fixture;
        cand.modeName = s.mode->name;
        cand.classification = s.ambiguous ? FinderClass::Ambiguous : s.classification;
        cand.score = s.score;
        cand.confidence = s.confidence;
        cand.missingData = result.missingData;
        if (unknown.channelCount) {
            if (s.footprintMatch)
                cand.explanations.push_back("footprint " +
                                            std::to_string(s.mode->footprint()) +
                                            "ch matches described channel count");
            else
                cand.mismatches.push_back("footprint " +
                                          std::to_string(s.mode->footprint()) +
                                          "ch != described " +
                                          std::to_string(*unknown.channelCount) + "ch");
        }
        if (knownFunctions > 0) {
            if (s.matched > 0)
                cand.explanations.push_back(std::to_string(s.matched) + "/" +
                                            std::to_string(knownFunctions) +
                                            " described channel functions match in position");
            if (s.matched < knownFunctions)
                cand.mismatches.push_back(std::to_string(knownFunctions - s.matched) +
                                          " described channel function(s) differ in position");
            if (s.multisetEqual && !s.functionsAllMatch)
                cand.explanations.push_back(
                    "same set of channel functions, different DMX order");
        }
        for (int ri = 0; ri < s.resolutionCount; ++ri) {
            const auto& detail =
                resolutionDetails[static_cast<std::size_t>(s.resolutionOffset + ri)];
            if (detail.ok)
                cand.explanations.push_back(detail.attr + " resolution " +
                                            std::to_string(detail.bits) + "-bit matches");
            else
                cand.mismatches.push_back(
                    detail.attr + " resolution described " + std::to_string(detail.bits) +
                    "-bit, mode has " +
                    (detail.found ? std::to_string(detail.foundBits) + "-bit"
                                  : std::string("no such channel")));
        }
        if (unknown.pixelCount || unknown.pixelGrid) {
            const int have = s.fixture->matrix ? s.fixture->matrix->pixelTotal() : 0;
            if (s.pixelTransposed && unknown.pixelGrid && s.fixture->matrix) {
                const auto [cols, rows] = *unknown.pixelGrid;
                cand.mismatches.push_back("pixel grid is transposed (" +
                                          std::to_string(s.fixture->matrix->pixelCount[0]) +
                                          "x" +
                                          std::to_string(std::max(1, s.fixture->matrix->pixelCount[1])) +
                                          " vs described " + std::to_string(cols) + "x" +
                                          std::to_string(rows) + ")");
            }
            if (s.pixelOk)
                cand.explanations.push_back("pixel layout matches (" + std::to_string(have) +
                                            " pixels)");
            else
                cand.mismatches.push_back("pixel count " + std::to_string(have) +
                                          " does not match description");
        }
        if (unknown.category) {
            if (s.categoryOk)
                cand.explanations.push_back("type/category '" + *unknown.category + "' matches");
            else
                cand.mismatches.push_back("type/category '" + *unknown.category +
                                          "' does not match this fixture");
        }
        const auto hintText = [&](const std::optional<std::string>& text,
                                  const std::string& field, const char* what, double best) {
            if (!text) return;
            if (best >= 0.45)
                cand.explanations.push_back(std::string(what) + " marking '" + *text +
                                            "' resembles '" + field + "'");
            else
                cand.mismatches.push_back(std::string(what) + " marking '" + *text +
                                          "' does not resemble '" + field + "'");
        };
        hintText(unknown.manufacturerHint, s.fixture->manufacturer, "manufacturer",
                 s.hintManufacturerBest);
        hintText(unknown.modelHint, s.fixture->model, "model", s.hintModelBest);
        if (s.ambiguous)
            cand.explanations.push_back(
                "indistinguishable from other candidate(s) on the described data");
        return cand;
    };

    const bool anyFit = !ranked.empty() && ranked.front()->classification != FinderClass::NoMatch;
    if (!anyFit) {
        result.overall = FinderClass::NoMatch;
        result.summary = "No library fixture fits the described data.";
        const int keep = std::min<int>(3, static_cast<int>(ranked.size()));
        for (int i = 0; i < keep; ++i) result.candidates.push_back(buildCandidate(*ranked[i]));
        return result;
    }
    // Drop NoMatch tail when something fits.
    ranked.erase(std::remove_if(ranked.begin(), ranked.end(),
                                [](const Scored* c) {
                                    return c->classification == FinderClass::NoMatch;
                                }),
                 ranked.end());

    // Ambiguity: top candidates tied on described evidence cannot be told
    // apart without more data, however good the fit is.
    if (ranked.size() >= 2 && ranked[0]->score - ranked[1]->score <= 0.03 &&
        ranked[0]->classification == ranked[1]->classification &&
        ranked[0]->classification != FinderClass::Partial) {
        // Preserve previous observable behaviour exactly: the old loop
        // reclassified ranked[0] first, after which later ties no longer
        // matched its (now Ambiguous) class, so only the top candidate
        // carries the Ambiguous class/explanation. Widening that to all
        // tied candidates is a separate semantic change, not perf work.
        ranked[0]->ambiguous = true;
        result.overall = FinderClass::Ambiguous;
        result.summary = "Several fixtures fit the described data equally well; "
                         "describe more (markings, resolution, pixels) to disambiguate.";
    } else {
        result.overall = ranked.front()->classification;
        result.summary = std::string(toString(result.overall)) + " match: " +
                         ranked.front()->fixture->displayName() + " (" +
                         ranked.front()->mode->name + " mode).";
    }
    const int keep = std::max(0, std::min(maxCandidates, static_cast<int>(ranked.size())));
    result.candidates.reserve(static_cast<std::size_t>(keep));
    for (int i = 0; i < keep; ++i) result.candidates.push_back(buildCandidate(*ranked[i]));
    return result;
}

} // namespace lumen::fixtures
