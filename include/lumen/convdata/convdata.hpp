// convdata.hpp — S31.13 conversational/situation training data (Vega).
// Deterministic SYNTHETIC generator of dialogue + situation-QA examples
// derived from synthetic shows. Situation tags reuse the S31.09 taxonomy
// vocabulary ids (event/venue/genre/section/energy/look) so examples can be
// annotated/queried by that module; this module is standalone (no link dep).
// 100% synthetic template text: NO real conversations, NO scraped or
// consented dataset (real dataset BLOCKED, 0 items), no model training, and
// no output path (no DMX/TX/RDM/laser). Labels are circular by construction
// (generator writes both situation and text) — useful as a local bootstrap /
// format fixture, NOT evidence of Director quality. C++20 stdlib-only.
#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::convdata {

inline constexpr const char* kSchema = "convdata/1";
inline constexpr double kMaxStrobeHz = 3.0;  // safety cap, sensitive = 0

enum class Kind { Dialogue, SituationQa };
enum class Lang { It, En };
enum class Split { Train, Val };
enum class Role { Operator, Director };

struct Term { std::string axis, id, labelEn, labelIt; };
// Non-deprecated S31.09 vocabulary (60 terms, 6 axes), ids verbatim.
const std::vector<Term>& vocabulary();
bool isKnownTag(const std::string& axis, const std::string& id);
std::string label(const std::string& axis, const std::string& id, Lang);

// One synthetic show situation an example is grounded in.
struct Situation {
  std::string event, venue, genre, section, energy, look;  // taxonomy ids
  int energyOrdinal = 0;       // 0..4 (ambient..peak)
  int bpm = 0;                 // synthetic tempo, genre/energy derived
  std::string paletteHex;      // key colour, e.g. "#ff9a3c"
  std::string paletteName;     // e.g. "amber"
  std::string fixtureRole;     // generic role, e.g. "wash_movers"
  int fixtureCount = 0;
  int intensityPct = 0;        // 0..100
  double fadeSec = 0.0;
  double strobeHz = 0.0;       // <= kMaxStrobeHz; 0 for sensitive situations
  double haze = 0.0;           // 0..1; 0 for sensitive situations
  bool sensitive = false;      // wedding/worship/speech/classical-style
};

struct Turn { Role role; std::string text; };

struct Example {
  std::string id;              // "syn-000123" (seed-local, not a real id)
  Kind kind = Kind::Dialogue;
  Lang lang = Lang::It;
  Split split = Split::Train;
  std::string intent;          // propose_look/explain_safety/adjust_energy/...
  Situation situation;
  std::vector<Turn> turns;     // dialogue: 2..4 alternating; QA: Q then A
  double quality = 0.0;        // 0..1 heuristic (completeness/length/safety)
  std::string hash;            // FNV-1a64 hex of normalized turn text (dedup)
  std::string provenance = "synthetic-template";  // never a real source
};

struct Config {
  std::uint64_t seed = 3113;
  std::size_t count = 240;         // accepted examples wanted (1..200000)
  double valRatio = 0.2;           // 0..0.5, stratified by kind+lang
  double italianRatio = 0.5;       // exact quota over accepted examples
  double dialogueRatio = 0.6;      // exact quota over accepted examples
  double minQuality = 0.5;         // quality filter threshold 0..1
  std::size_t maxChars = 1200;     // per-example total turn chars cap
};
// Human-readable config problems; empty = usable as-is (no silent clamping
// of ratios: out-of-range is an error, count is capped with an issue note).
std::vector<std::string> validateConfig(const Config&);

struct Stats {
  std::size_t requested = 0, attempts = 0, accepted = 0;
  std::size_t duplicates = 0, rejectedQuality = 0, rejectedIncompatible = 0;
  std::size_t train = 0, val = 0, dialogue = 0, situationQa = 0, it = 0, en = 0;
  std::size_t distinctTags = 0;    // distinct axis:id present
  std::size_t minChars = 0, maxChars = 0;
  int avgTurnsMilli = 0, avgChars = 0, avgQualityMilli = 0;
  std::map<std::string, std::size_t> coverage;  // "event:concert" -> count
  std::map<std::string, std::size_t> intents;
};

struct Dataset {
  Config config;
  std::vector<Example> examples;
  Stats stats;
  bool ok() const { return error.empty(); }
  std::string error;               // non-empty => no examples generated
};

// Deterministic: same Config => byte-identical JSONL on any platform
// (own splitmix64 RNG; no std::*_distribution, no clock, no locale).
Dataset generate(const Config&);

// Quality / compatibility audit of one example (also used as the filter).
// Returns issue codes; empty = passes. Checks vocab, alternation, lengths,
// leftover placeholders, strobe/haze safety, sensitive-situation rules.
std::vector<std::string> audit(const Example&, std::size_t maxChars = 1200);
double qualityScore(const Example&);

// JSONL export (one object per line, schema convdata/1) + stats JSON.
// splitFilter nullopt = all examples, in generation order.
std::string exportJsonl(const Dataset&, std::optional<Split> = std::nullopt);
std::string statsJson(const Dataset&);
std::string jsonEscape(const std::string&);
std::string hashText(const std::string&);       // FNV-1a64 hex, normalized
std::string normalizeText(const std::string&);  // lower, de-accent, ws-fold

// Minimal reader for OUR JSONL (metadata round-trip / leakage checks):
// extracts id/kind/lang/split/intent/hash + turn count per line.
struct JsonlRow { std::string id, kind, lang, split, intent, hash;
                  std::size_t turns = 0; };
std::vector<JsonlRow> parseJsonl(const std::string&, std::string* error = nullptr);

std::string kindName(Kind); std::string langName(Lang);
std::string splitName(Split); std::string roleName(Role);

// Demo session for C ABI / bridge (SIM): seed 3113, 240 examples.
class ConvdataSession {
 public:
  bool seedDemo();
  bool seeded() const { return seeded_; }
  std::size_t count() const { return data_.examples.size(); }
  std::size_t train() const { return data_.stats.train; }
  std::size_t val() const { return data_.stats.val; }
  std::size_t dialogue() const { return data_.stats.dialogue; }
  std::size_t situationQa() const { return data_.stats.situationQa; }
  std::size_t duplicates() const { return data_.stats.duplicates; }
  std::size_t distinctTags() const { return data_.stats.distinctTags; }
  int avgQualityMilli() const { return data_.stats.avgQualityMilli; }
  std::string summary() const;      // stats line + first example turns
  std::string sampleJsonl() const;  // first 3 JSONL lines
 private:
  Dataset data_; bool seeded_ = false;
};

}  // namespace lumen::convdata
