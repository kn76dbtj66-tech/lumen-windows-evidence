// taxonomy.hpp — S31.09 situation-tag taxonomy & annotation schema (Vega).
// Controlled vocabulary over 6 axes (event/venue/genre/section/energy/look)
// for annotating situations in a LOCAL dataset. Labels only: this module
// drives no output (no DMX/TX/RDM/laser), loads no dataset (dataset BLOCKED,
// 0 items), and makes no Director decision. C++20 stdlib-only.
#pragma once
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::taxonomy {

enum class Axis { Event, Venue, Genre, Section, Energy, Look };
enum class Severity { Info, Warning, Error };
enum class Completeness { Draft, Complete };  // required-axis strictness
enum class MergeStrategy { Union, Intersection, PreferA, PreferB, HighestConfidence };

struct SchemaVersion { int major = 1, minor = 2;
  bool operator==(const SchemaVersion&) const = default; };
inline constexpr SchemaVersion kSchema{1, 2};

struct Term {
  Axis axis; std::string id;                 // canonical slug, unique per axis
  std::string labelEn, labelIt;
  std::vector<std::string> aliases;          // EN + IT synonyms (any case/accent)
  int ordinal = -1;                          // Energy only: 0..4, else -1
  bool deprecated = false; std::string replacedBy;  // canonical id if deprecated
  SchemaVersion since{1, 0};
};

struct Tag { Axis axis; std::string id; double confidence = 1.0;  // 0..1
  bool operator==(const Tag&) const = default; };

struct TagSet {
  std::string annotationId;                  // dataset item / cue id (local)
  std::string annotator;                     // who/what assigned (provenance)
  SchemaVersion schema = kSchema;
  std::vector<Tag> tags;                     // canonical, deduplicated by add()
  bool has(Axis, const std::string& id) const;
  std::vector<Tag> ofAxis(Axis) const;
  std::optional<Tag> single(Axis) const;     // first tag of axis, if any
  std::size_t size() const { return tags.size(); }
};

struct Issue { Severity severity; std::string code, message; Axis axis; std::string id; };
struct Validation { std::vector<Issue> issues;
  bool ok() const; int errors() const; int warnings() const; };

struct Query {
  std::vector<Tag> required;                 // all must be present
  std::vector<std::vector<Tag>> anyOf;       // >=1 per group
  std::vector<Tag> excluded;                 // none may be present
  int energyMin = -1, energyMax = -1;        // ordinal bounds, -1 = unbounded
  double minScore = 0.0;                     // 0..1 matched fraction threshold
};
struct Match { bool matched = false; double score = 0.0;
  std::vector<std::string> reasons; };       // human explain, per clause

struct Diff { std::vector<Tag> added, removed;  // in B not A / in A not B
  std::vector<Tag> confidenceChanged; bool empty() const; };
struct MergeResult { TagSet merged; std::vector<std::string> conflicts; };

struct Agreement { std::size_t pairs = 0; double percent = 0.0;
  double kappa = 0.0; };                     // Cohen's kappa, single-tag axes

class Taxonomy {
 public:
  Taxonomy();                                // built-in controlled vocabulary
  const std::vector<Term>& terms() const { return terms_; }
  std::vector<Term> terms(Axis) const;
  std::size_t termCount() const { return terms_.size(); }
  const Term* find(Axis, const std::string& id) const;
  // Resolve free text (id, EN/IT label or alias; case/accent/punct-insensitive)
  // within one axis, or across axes when axis is nullopt (nullopt if ambiguous).
  std::optional<Tag> resolve(const std::string& text,
                             std::optional<Axis> axis = std::nullopt,
                             double confidence = 1.0) const;
  std::vector<std::string> suggest(const std::string& text, Axis,
                                   std::size_t max = 3) const;  // fuzzy ids
  // Add by free text or canonical tag; dedups (keeps max confidence),
  // enforces single-cardinality axes by replacing. False = unresolvable.
  bool add(TagSet&, const std::string& text, std::optional<Axis> = std::nullopt,
           double confidence = 1.0) const;
  bool add(TagSet&, Tag) const;
  bool remove(TagSet&, Axis, const std::string& id) const;

  Validation validate(const TagSet&, Completeness = Completeness::Complete) const;
  static bool axisSingle(Axis);              // event/venue/section/energy
  static std::size_t axisMax(Axis);          // genre 3, look 4, single 1
  static bool axisRequired(Axis);            // all but venue (draft: none)

  Match match(const TagSet&, const Query&) const;
  std::vector<std::size_t> filter(const std::vector<TagSet>&, const Query&) const;
  Diff diff(const TagSet& a, const TagSet& b) const;
  MergeResult merge(const TagSet& a, const TagSet& b, MergeStrategy) const;
  Agreement agreement(const std::vector<TagSet>& a,
                      const std::vector<TagSet>& b, Axis) const;  // by annotationId

  // Versioned canonical text: "taxonomy/1.2 id=.. annotator=.. event:concert@0.90;.."
  std::string serialize(const TagSet&) const;
  std::optional<TagSet> parse(const std::string&, std::string* error = nullptr) const;
  // Migrate an older-schema set to kSchema (renames/deprecations applied,
  // unknown terms dropped + reported). Nullopt = unsupported major.
  std::optional<TagSet> migrate(const TagSet&, std::vector<std::string>* notes) const;
  bool compatible(SchemaVersion) const;      // same major, minor <= current
  std::string exportSchema() const;          // full vocab, one term per line
  std::string summary(const TagSet&, const Validation&) const;

 private:
  std::vector<Term> terms_;
};

std::string axisName(Axis);
std::optional<Axis> axisFromName(const std::string&);
std::string normalize(const std::string&);   // lower, de-accent, punct->space

// Demo session for C ABI / bridge (SIM): builds one annotation from Italian
// free text, validates it, runs a query; no dataset, no output.
class TaxonomySession {
 public:
  bool seedDemo();
  bool seeded() const { return seeded_; }
  std::size_t termCount() const { return tax_.termCount(); }
  std::size_t tagCount() const { return set_.size(); }
  int issueCount() const { return static_cast<int>(val_.issues.size()); }
  bool valid() const { return seeded_ && val_.ok(); }
  int matchMilli() const { return static_cast<int>(match_.score * 1000 + 0.5); }
  std::string summary() const;
  std::string exportSchema() const { return tax_.exportSchema(); }
 private:
  Taxonomy tax_; TagSet set_; Validation val_; Match match_; bool seeded_ = false;
};

}  // namespace lumen::taxonomy
