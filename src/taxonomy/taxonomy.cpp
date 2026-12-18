// taxonomy.cpp — S31.09 (Vega). Controlled vocab + annotation schema.
// Labels only; no output path, no dataset access.
#include "lumen/taxonomy/taxonomy.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>

namespace lumen::taxonomy {
namespace {
bool hasTag(const std::vector<Tag>& v, Axis a, const std::string& id) {
  return std::any_of(v.begin(), v.end(),
                     [&](const Tag& t) { return t.axis == a && t.id == id; });
}
int lev(const std::string& a, const std::string& b) {  // Levenshtein, small strings
  std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
  for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = int(j);
  for (std::size_t i = 1; i <= a.size(); ++i) {
    cur[0] = int(i);
    for (std::size_t j = 1; j <= b.size(); ++j)
      cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1,
                         prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
    prev.swap(cur);
  }
  return prev[b.size()];
}
std::string fmt(const char* f, double v) { char b[64]; std::snprintf(b, sizeof b, f, v); return b; }
}  // namespace

std::string axisName(Axis a) {
  switch (a) { case Axis::Event: return "event"; case Axis::Venue: return "venue";
    case Axis::Genre: return "genre"; case Axis::Section: return "section";
    case Axis::Energy: return "energy"; case Axis::Look: return "look"; }
  return "?";
}
std::optional<Axis> axisFromName(const std::string& s) {
  const std::string n = normalize(s);
  for (Axis a : {Axis::Event, Axis::Venue, Axis::Genre, Axis::Section,
                 Axis::Energy, Axis::Look})
    if (normalize(axisName(a)) == n) return a;
  // IT axis names
  if (n == "evento") return Axis::Event;
  if (n == "luogo" || n == "locale") return Axis::Venue;
  if (n == "genere") return Axis::Genre;
  if (n == "sezione") return Axis::Section;
  if (n == "energia") return Axis::Energy;
  if (n == "aspetto") return Axis::Look;
  return std::nullopt;
}

std::string normalize(const std::string& s) {
  std::string out; bool space = true;
  for (std::size_t i = 0; i < s.size();) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    char ch = 0; std::size_t adv = 1;
    if (c < 0x80) ch = char(std::tolower(c));
    else if (c == 0xC3 && i + 1 < s.size()) {  // Latin-1 supplement accents
      unsigned char d = static_cast<unsigned char>(s[i + 1]); adv = 2;
      if ((d >= 0x80 && d <= 0x85) || (d >= 0xA0 && d <= 0xA5)) ch = 'a';
      else if (d == 0x87 || d == 0xA7) ch = 'c';
      else if ((d >= 0x88 && d <= 0x8B) || (d >= 0xA8 && d <= 0xAB)) ch = 'e';
      else if ((d >= 0x8C && d <= 0x8F) || (d >= 0xAC && d <= 0xAF)) ch = 'i';
      else if (d == 0x91 || d == 0xB1) ch = 'n';
      else if ((d >= 0x92 && d <= 0x96) || (d >= 0xB2 && d <= 0xB6)) ch = 'o';
      else if ((d >= 0x99 && d <= 0x9C) || (d >= 0xB9 && d <= 0xBC)) ch = 'u';
      else ch = ' ';
    } else {  // skip other UTF-8 sequences as separator
      while (i + adv < s.size() &&
             (static_cast<unsigned char>(s[i + adv]) & 0xC0) == 0x80) ++adv;
      ch = ' ';
    }
    i += adv;
    if (std::isalnum(static_cast<unsigned char>(ch))) { out += ch; space = false; }
    else if (!space) { out += ' '; space = true; }
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

// ---- vocabulary ------------------------------------------------------------
Taxonomy::Taxonomy() {
  auto T = [&](Axis a, std::string id, std::string en, std::string it,
               std::vector<std::string> al = {}, int ord = -1) {
    terms_.push_back(Term{a, std::move(id), std::move(en), std::move(it),
                          std::move(al), ord, false, "", {1, 0}});
  };
  using A = Axis;
  T(A::Event,"concert","Concert","Concerto",{"live","gig","spettacolo dal vivo"});
  T(A::Event,"festival","Festival","Festival",{"fest","rassegna"});
  T(A::Event,"club-night","Club night","Serata in discoteca",{"clubbing","dj set","serata dj"});
  T(A::Event,"wedding","Wedding","Matrimonio",{"sposalizio","nozze"});
  T(A::Event,"corporate","Corporate","Evento aziendale",{"azienda","convention","gala"});
  T(A::Event,"theatre-show","Theatre show","Spettacolo teatrale",{"teatro","play","musical"});
  T(A::Event,"worship","Worship","Celebrazione",{"messa","liturgia","church service"});
  T(A::Event,"sports","Sports","Evento sportivo",{"sport","match","partita"});
  T(A::Event,"broadcast","Broadcast","Trasmissione TV",{"tv","televisione","streaming show"});
  T(A::Event,"private-party","Private party","Festa privata",{"party","festa","compleanno","birthday"});
  T(A::Venue,"arena","Arena","Arena",{"palazzetto","indoor arena"});
  T(A::Venue,"stadium","Stadium","Stadio",{"stadio olimpico"});
  T(A::Venue,"club","Club","Discoteca",{"locale notturno","nightclub"});
  T(A::Venue,"theatre","Theatre","Teatro",{"sala teatrale"});
  T(A::Venue,"outdoor","Outdoor","All'aperto",{"open air","esterno","piazza"});
  T(A::Venue,"ballroom","Ballroom","Sala da ballo",{"sala ricevimenti","banquet hall"});
  T(A::Venue,"house-of-worship","House of worship","Luogo di culto",{"chiesa","church"});
  T(A::Venue,"tv-studio","TV studio","Studio TV",{"studio televisivo"});
  T(A::Venue,"warehouse","Warehouse","Magazzino",{"capannone","industrial"});
  T(A::Venue,"beach-club","Beach club","Stabilimento balneare",{"spiaggia","beach"});
  T(A::Genre,"rock","Rock","Rock",{"rock music"});
  T(A::Genre,"pop","Pop","Pop",{"pop music","musica pop"});
  T(A::Genre,"electronic","Electronic","Elettronica",{"edm","dance","musica elettronica"});
  T(A::Genre,"techno","Techno","Techno",{"techno music"});
  T(A::Genre,"house","House","House",{"house music"});
  T(A::Genre,"hip-hop","Hip-hop","Hip-hop",{"rap","hip hop"});
  T(A::Genre,"jazz","Jazz","Jazz",{"jazz music"});
  T(A::Genre,"classical","Classical","Classica",{"musica classica","orchestral","sinfonica"});
  T(A::Genre,"metal","Metal","Metal",{"heavy metal"});
  T(A::Genre,"latin","Latin","Latina",{"latino","reggaeton","salsa"});
  T(A::Genre,"folk","Folk","Folk",{"folk music","cantautorale"});
  T(A::Genre,"ambient-music","Ambient music","Musica ambient",{"ambient","chillout"});
  T(A::Section,"intro","Intro","Introduzione",{"opening","apertura"});
  T(A::Section,"verse","Verse","Strofa",{"strofa cantata"});
  T(A::Section,"chorus","Chorus","Ritornello",{"refrain","hook"});
  T(A::Section,"drop","Drop","Drop",{"drop elettronico"});
  T(A::Section,"breakdown","Breakdown","Pausa",{"break","pausa musicale","ponte calmo"});
  T(A::Section,"build","Build","Crescita",{"build up","salita","riser"});
  T(A::Section,"bridge","Bridge","Ponte",{"ponte musicale"});
  T(A::Section,"solo","Solo","Assolo",{"solo strumentale"});
  T(A::Section,"speech","Speech","Discorso",{"parlato","presentazione","annuncio"});
  T(A::Section,"encore","Encore","Bis",{"bis finale"});
  T(A::Section,"outro","Outro","Chiusura",{"ending","finale","chiusura brano"});
  T(A::Energy,"ambient","Ambient","Ambientale",{"atmosfera","background"},0);
  T(A::Energy,"calm","Calm","Tranquillo",{"soft","rilassato","low"},1);
  T(A::Energy,"groove","Groove","Groove",{"medium","medio","mid"},2);
  T(A::Energy,"driving","Driving","Spinto",{"high","alto","energetico"},3);
  T(A::Energy,"peak","Peak","Picco",{"massimo","climax","peak time"},4);
  T(A::Look,"warm-wash","Warm wash","Lavaggio caldo",{"warm","caldo","ambra"});
  T(A::Look,"cool-wash","Cool wash","Lavaggio freddo",{"cool","freddo","blu"});
  T(A::Look,"beam-show","Beam show","Fasci luminosi",{"beams","fasci","raggi"});
  T(A::Look,"strobe-heavy","Strobe-heavy","Strobo intenso",{"strobe","strobo","lampeggi"});
  T(A::Look,"haze-heavy","Haze-heavy","Fumo denso",{"haze","fumo","nebbia"});
  T(A::Look,"silhouette","Silhouette","Controluce",{"backlight","controluce forte"});
  T(A::Look,"blinders","Blinders","Accecanti",{"audience blinder","accecanti pubblico"});
  T(A::Look,"pixel-mapping","Pixel mapping","Pixel mapping",{"pixel","led wall","matrice led"});
  T(A::Look,"minimal","Minimal","Minimalista",{"minimalista","essenziale"});
  T(A::Look,"saturated","Saturated","Saturo",{"colori saturi","vivido"});
  T(A::Look,"monochrome","Monochrome","Monocromatico",{"monocromo","un colore"});
  T(A::Look,"blackout","Blackout","Buio totale",{"buio","dark","spento"});
  // Deprecated legacy term (schema 1.0) kept resolvable for migration.
  terms_.push_back(Term{A::Look,"disco","Disco (legacy)","Disco (legacy)",
                        {"disco look"},-1,true,"saturated",{1,0}});
  for (auto& t : terms_) if (t.id == "pixel-mapping" || t.id == "beach-club")
    t.since = {1, 2};
}

std::vector<Term> Taxonomy::terms(Axis a) const {
  std::vector<Term> v;
  for (auto& t : terms_) if (t.axis == a) v.push_back(t);
  return v;
}
const Term* Taxonomy::find(Axis a, const std::string& id) const {
  for (auto& t : terms_) if (t.axis == a && t.id == id) return &t;
  return nullptr;
}
bool Taxonomy::axisSingle(Axis a) { return a != Axis::Genre && a != Axis::Look; }
std::size_t Taxonomy::axisMax(Axis a) {
  return a == Axis::Genre ? 3 : a == Axis::Look ? 4 : 1;
}
bool Taxonomy::axisRequired(Axis a) { return a != Axis::Venue; }

std::optional<Tag> Taxonomy::resolve(const std::string& text,
                                     std::optional<Axis> axis,
                                     double confidence) const {
  const std::string n = normalize(text);
  if (n.empty()) return std::nullopt;
  std::optional<Tag> hit; bool ambiguous = false;
  for (auto& t : terms_) {
    if (axis && t.axis != *axis) continue;
    bool m = normalize(t.id) == n || normalize(t.labelEn) == n ||
             normalize(t.labelIt) == n ||
             std::any_of(t.aliases.begin(), t.aliases.end(),
                         [&](const std::string& al) { return normalize(al) == n; });
    if (!m) continue;
    if (hit && (hit->axis != t.axis || hit->id != t.id)) ambiguous = true;
    else hit = Tag{t.axis, t.id, std::clamp(confidence, 0.0, 1.0)};
  }
  if (ambiguous && !axis) return std::nullopt;  // e.g. "teatro" event vs venue
  return hit;
}

std::vector<std::string> Taxonomy::suggest(const std::string& text, Axis a,
                                           std::size_t max) const {
  const std::string n = normalize(text);
  std::vector<std::pair<int, std::string>> scored;
  for (auto& t : terms_) {
    if (t.axis != a || t.deprecated) continue;
    int d = lev(n, normalize(t.id));
    for (auto& al : t.aliases) d = std::min(d, lev(n, normalize(al)));
    if (normalize(t.id).rfind(n, 0) == 0 && n.size() >= 3) d = std::min(d, 1);
    if (d <= 2) scored.push_back({d, t.id});
  }
  std::sort(scored.begin(), scored.end());
  std::vector<std::string> out;
  for (auto& s : scored) if (out.size() < max) out.push_back(s.second);
  return out;
}

// ---- TagSet ----------------------------------------------------------------
bool TagSet::has(Axis a, const std::string& id) const { return hasTag(tags, a, id); }
std::vector<Tag> TagSet::ofAxis(Axis a) const {
  std::vector<Tag> v;
  for (auto& t : tags) if (t.axis == a) v.push_back(t);
  return v;
}
std::optional<Tag> TagSet::single(Axis a) const {
  for (auto& t : tags) if (t.axis == a) return t;
  return std::nullopt;
}

bool Taxonomy::add(TagSet& s, Tag tag) const {
  if (!find(tag.axis, tag.id)) return false;
  tag.confidence = std::clamp(tag.confidence, 0.0, 1.0);
  if (axisSingle(tag.axis))
    s.tags.erase(std::remove_if(s.tags.begin(), s.tags.end(),
                 [&](const Tag& t) { return t.axis == tag.axis && t.id != tag.id; }),
                 s.tags.end());
  for (auto& t : s.tags)
    if (t.axis == tag.axis && t.id == tag.id) {
      t.confidence = std::max(t.confidence, tag.confidence); return true; }
  s.tags.push_back(std::move(tag));
  return true;
}
bool Taxonomy::add(TagSet& s, const std::string& text, std::optional<Axis> axis,
                   double confidence) const {
  auto t = resolve(text, axis, confidence);
  return t && add(s, *t);
}
bool Taxonomy::remove(TagSet& s, Axis a, const std::string& id) const {
  auto before = s.tags.size();
  s.tags.erase(std::remove_if(s.tags.begin(), s.tags.end(),
               [&](const Tag& t) { return t.axis == a && t.id == id; }), s.tags.end());
  return s.tags.size() != before;
}

// ---- validation ------------------------------------------------------------
bool Validation::ok() const { return errors() == 0; }
int Validation::errors() const {
  return int(std::count_if(issues.begin(), issues.end(),
             [](const Issue& i) { return i.severity == Severity::Error; }));
}
int Validation::warnings() const {
  return int(std::count_if(issues.begin(), issues.end(),
             [](const Issue& i) { return i.severity == Severity::Warning; }));
}

Validation Taxonomy::validate(const TagSet& s, Completeness mode) const {
  Validation v;
  auto add = [&](Severity sev, std::string code, std::string msg, Axis a,
                 std::string id = "") {
    v.issues.push_back(Issue{sev, std::move(code), std::move(msg), a, std::move(id)});
  };
  if (!compatible(s.schema))
    add(Severity::Error, "schema", "unsupported schema " +
        std::to_string(s.schema.major) + "." + std::to_string(s.schema.minor),
        Axis::Event);
  std::set<std::pair<Axis, std::string>> seen;
  for (auto& t : s.tags) {
    const Term* term = find(t.axis, t.id);
    if (!term) { add(Severity::Error, "unknown", "unknown term " + axisName(t.axis) +
                     ":" + t.id, t.axis, t.id); continue; }
    if (!seen.insert({t.axis, t.id}).second)
      add(Severity::Error, "duplicate", "duplicate tag " + t.id, t.axis, t.id);
    if (t.confidence < 0.0 || t.confidence > 1.0 || std::isnan(t.confidence))
      add(Severity::Error, "confidence", "confidence out of [0,1] for " + t.id,
          t.axis, t.id);
    else if (t.confidence < 0.5)
      add(Severity::Warning, "low-confidence", "low confidence " + t.id, t.axis, t.id);
    if (term->deprecated)
      add(Severity::Warning, "deprecated", t.id + " deprecated, use " +
          term->replacedBy, t.axis, t.id);
    if (term->since.major > s.schema.major ||
        (term->since.major == s.schema.major && term->since.minor > s.schema.minor))
      add(Severity::Warning, "since", t.id + " introduced after set schema",
          t.axis, t.id);
  }
  for (Axis a : {Axis::Event, Axis::Venue, Axis::Genre, Axis::Section,
                 Axis::Energy, Axis::Look}) {
    auto n = s.ofAxis(a).size();
    if (n > axisMax(a))
      add(Severity::Error, "cardinality", axisName(a) + " has " +
          std::to_string(n) + " tags, max " + std::to_string(axisMax(a)), a);
    if (mode == Completeness::Complete && axisRequired(a) && n == 0)
      add(Severity::Error, "missing-axis", "required axis " + axisName(a) +
          " is empty", a);
  }
  // Cross-axis plausibility (warnings only: annotator may be right).
  auto energy = s.single(Axis::Energy);
  int ord = energy && find(Axis::Energy, energy->id)
                ? find(Axis::Energy, energy->id)->ordinal : -1;
  if (s.has(Axis::Look, "strobe-heavy") && ord >= 0 && ord <= 1)
    add(Severity::Warning, "conflict", "strobe-heavy look at low energy", Axis::Look, "strobe-heavy");
  if (s.has(Axis::Look, "blackout") && s.ofAxis(Axis::Look).size() > 1)
    add(Severity::Warning, "conflict", "blackout combined with other looks", Axis::Look, "blackout");
  if (s.has(Axis::Venue, "outdoor") && s.has(Axis::Look, "haze-heavy"))
    add(Severity::Warning, "conflict", "haze-heavy outdoors dissipates", Axis::Look, "haze-heavy");
  if (s.has(Axis::Section, "speech") && ord >= 3)
    add(Severity::Warning, "conflict", "speech section at high energy", Axis::Section, "speech");
  if (s.has(Axis::Section, "breakdown") && ord == 4)
    add(Severity::Warning, "conflict", "breakdown at peak energy", Axis::Section, "breakdown");
  if (s.has(Axis::Event, "worship") && s.has(Axis::Look, "strobe-heavy"))
    add(Severity::Warning, "conflict", "strobe-heavy at worship event", Axis::Look, "strobe-heavy");
  return v;
}

// ---- query -----------------------------------------------------------------
Match Taxonomy::match(const TagSet& s, const Query& q) const {
  Match m; int clauses = 0, hit = 0; bool hardFail = false;
  for (auto& t : q.required) { ++clauses;
    bool ok = s.has(t.axis, t.id); hit += ok; hardFail |= !ok;
    m.reasons.push_back(std::string(ok ? "has " : "missing ") + axisName(t.axis) + ":" + t.id); }
  for (auto& group : q.anyOf) { ++clauses;
    bool ok = std::any_of(group.begin(), group.end(),
                          [&](const Tag& t) { return s.has(t.axis, t.id); });
    hit += ok; hardFail |= !ok;
    m.reasons.push_back(ok ? "any-of satisfied" : "any-of unsatisfied"); }
  for (auto& t : q.excluded) { ++clauses;
    bool bad = s.has(t.axis, t.id); hit += !bad; hardFail |= bad;
    m.reasons.push_back(std::string(bad ? "excluded present " : "excluded absent ") +
                        axisName(t.axis) + ":" + t.id); }
  if (q.energyMin >= 0 || q.energyMax >= 0) { ++clauses;
    auto e = s.single(Axis::Energy);
    int ord = e && find(Axis::Energy, e->id) ? find(Axis::Energy, e->id)->ordinal : -1;
    bool ok = ord >= 0 && (q.energyMin < 0 || ord >= q.energyMin) &&
              (q.energyMax < 0 || ord <= q.energyMax);
    hit += ok; hardFail |= !ok;
    m.reasons.push_back("energy ordinal " + std::to_string(ord) +
                        (ok ? " in range" : " out of range")); }
  m.score = clauses ? double(hit) / clauses : 1.0;
  m.matched = !hardFail && m.score >= q.minScore;
  return m;
}
std::vector<std::size_t> Taxonomy::filter(const std::vector<TagSet>& sets,
                                          const Query& q) const {
  std::vector<std::size_t> out;
  for (std::size_t i = 0; i < sets.size(); ++i)
    if (match(sets[i], q).matched) out.push_back(i);
  return out;
}

// ---- diff / merge / agreement ----------------------------------------------
bool Diff::empty() const { return added.empty() && removed.empty() && confidenceChanged.empty(); }
Diff Taxonomy::diff(const TagSet& a, const TagSet& b) const {
  Diff d;
  for (auto& t : b.tags) if (!a.has(t.axis, t.id)) d.added.push_back(t);
  for (auto& t : a.tags) {
    if (!b.has(t.axis, t.id)) d.removed.push_back(t);
    else for (auto& u : b.tags)
      if (u.axis == t.axis && u.id == t.id &&
          std::fabs(u.confidence - t.confidence) > 1e-9)
        d.confidenceChanged.push_back(u);
  }
  return d;
}
MergeResult Taxonomy::merge(const TagSet& a, const TagSet& b,
                            MergeStrategy strat) const {
  MergeResult r; r.merged.annotationId = a.annotationId;
  r.merged.annotator = "merge(" + a.annotator + "," + b.annotator + ")";
  if (strat == MergeStrategy::Intersection) {
    for (auto& t : a.tags) if (b.has(t.axis, t.id)) {
      Tag u = t;
      for (auto& w : b.tags) if (w.axis == t.axis && w.id == t.id)
        u.confidence = std::min(t.confidence, w.confidence);
      add(r.merged, u);
    }
    return r;
  }
  const TagSet& first = strat == MergeStrategy::PreferB ? b : a;
  const TagSet& second = strat == MergeStrategy::PreferB ? a : b;
  for (auto& t : first.tags) add(r.merged, t);
  for (auto& t : second.tags) {
    if (axisSingle(t.axis)) {
      auto cur = r.merged.single(t.axis);
      if (cur && cur->id != t.id) {
        r.conflicts.push_back(axisName(t.axis) + ": " + cur->id + " vs " + t.id);
        if (strat == MergeStrategy::HighestConfidence &&
            t.confidence > cur->confidence) add(r.merged, t);
        continue;  // Prefer*/Union keep first on single axes (conflict noted)
      }
    }
    if (r.merged.ofAxis(t.axis).size() >= axisMax(t.axis) &&
        !r.merged.has(t.axis, t.id)) {
      r.conflicts.push_back(axisName(t.axis) + ": max tags, dropped " + t.id);
      continue;
    }
    add(r.merged, t);
  }
  return r;
}
Agreement Taxonomy::agreement(const std::vector<TagSet>& a,
                              const std::vector<TagSet>& b, Axis axis) const {
  Agreement ag; std::map<std::string, int> ca, cb; int agree = 0;
  for (auto& x : a) for (auto& y : b) {
    if (x.annotationId != y.annotationId || x.annotationId.empty()) continue;
    auto tx = x.single(axis), ty = y.single(axis);
    if (!tx || !ty) continue;
    ++ag.pairs; agree += tx->id == ty->id; ++ca[tx->id]; ++cb[ty->id];
  }
  if (!ag.pairs) return ag;
  ag.percent = double(agree) / double(ag.pairs);
  double pe = 0;
  for (auto& [id, n] : ca) pe += double(n) / ag.pairs * double(cb[id]) / ag.pairs;
  ag.kappa = pe >= 1.0 ? 1.0 : (ag.percent - pe) / (1.0 - pe);
  return ag;
}

// ---- serialization / migration ---------------------------------------------
bool Taxonomy::compatible(SchemaVersion v) const {
  return v.major == kSchema.major && v.minor <= kSchema.minor && v.minor >= 0;
}
std::string Taxonomy::serialize(const TagSet& s) const {
  std::ostringstream o;
  o << "taxonomy/" << s.schema.major << "." << s.schema.minor
    << " id=" << (s.annotationId.empty() ? "-" : s.annotationId)
    << " annotator=" << (s.annotator.empty() ? "-" : s.annotator);
  std::vector<Tag> tags = s.tags;
  std::sort(tags.begin(), tags.end(), [](const Tag& x, const Tag& y) {
    return x.axis != y.axis ? x.axis < y.axis : x.id < y.id; });
  for (auto& t : tags)
    o << " " << axisName(t.axis) << ":" << t.id << "@" << fmt("%.2f", t.confidence) << ";";
  return o.str();
}
std::optional<TagSet> Taxonomy::parse(const std::string& text,
                                      std::string* error) const {
  std::istringstream in(text); std::string tok;
  if (!(in >> tok) || tok.rfind("taxonomy/", 0) != 0) {
    if (error) *error = "missing taxonomy/<major>.<minor> header";
    return std::nullopt; }
  TagSet s;
  if (std::sscanf(tok.c_str(), "taxonomy/%d.%d", &s.schema.major, &s.schema.minor) != 2) {
    if (error) *error = "bad schema version";
    return std::nullopt; }
  while (in >> tok) {
    if (tok.rfind("id=", 0) == 0) { s.annotationId = tok.substr(3); continue; }
    if (tok.rfind("annotator=", 0) == 0) { s.annotator = tok.substr(10); continue; }
    if (!tok.empty() && tok.back() == ';') tok.pop_back();
    auto colon = tok.find(':'), at = tok.find('@');
    if (colon == std::string::npos) { if (error) *error = "bad token " + tok; return std::nullopt; }
    auto axis = axisFromName(tok.substr(0, colon));
    std::string id = tok.substr(colon + 1, at == std::string::npos
                                               ? std::string::npos : at - colon - 1);
    double conf = at == std::string::npos ? 1.0 : std::atof(tok.c_str() + at + 1);
    if (!axis || !find(*axis, id)) {
      if (error) *error = "unknown term " + tok;
      return std::nullopt; }
    s.tags.push_back(Tag{*axis, id, conf});  // raw: validate() reports issues
  }
  if (s.annotationId == "-") s.annotationId.clear();
  if (s.annotator == "-") s.annotator.clear();
  return s;
}
std::optional<TagSet> Taxonomy::migrate(const TagSet& s,
                                        std::vector<std::string>* notes) const {
  if (s.schema.major != kSchema.major) return std::nullopt;
  TagSet out = s; out.schema = kSchema; out.tags.clear();
  for (auto& t : s.tags) {
    const Term* term = find(t.axis, t.id);
    if (!term) { if (notes) notes->push_back("dropped unknown " + t.id); continue; }
    Tag u = t;
    if (term->deprecated && !term->replacedBy.empty()) {
      if (notes) notes->push_back(t.id + " -> " + term->replacedBy);
      u.id = term->replacedBy;
    }
    add(out, u);
  }
  return out;
}
std::string Taxonomy::exportSchema() const {
  std::ostringstream o;
  o << "taxonomy schema " << kSchema.major << "." << kSchema.minor << " terms="
    << terms_.size() << "\n";
  for (auto& t : terms_) {
    o << axisName(t.axis) << ":" << t.id << " en=\"" << t.labelEn << "\" it=\""
      << t.labelIt << "\"";
    if (t.ordinal >= 0) o << " ordinal=" << t.ordinal;
    if (t.deprecated) o << " deprecated->" << t.replacedBy;
    o << " aliases=";
    for (std::size_t i = 0; i < t.aliases.size(); ++i)
      o << (i ? "|" : "") << t.aliases[i];
    o << "\n";
  }
  return o.str();
}
std::string Taxonomy::summary(const TagSet& s, const Validation& v) const {
  std::ostringstream o;
  o << "Taxonomy S31.09 (SIM, labels only) schema " << kSchema.major << "."
    << kSchema.minor << " terms=" << terms_.size() << " tags=" << s.size()
    << " errors=" << v.errors() << " warnings=" << v.warnings() << "\n"
    << serialize(s) << "\n";
  for (auto& i : v.issues)
    o << (i.severity == Severity::Error ? "ERROR " :
          i.severity == Severity::Warning ? "WARN " : "INFO ")
      << i.code << ": " << i.message << "\n";
  return o.str();
}

// ---- demo session ----------------------------------------------------------
bool TaxonomySession::seedDemo() {
  set_ = TagSet{"demo-cue-1", "vega-demo", kSchema, {}};
  // Italian free text in, canonical tags out (alias/synonym resolution).
  bool ok = tax_.add(set_, "matrimonio", Axis::Event, 0.95) &&
            tax_.add(set_, "sala ricevimenti", Axis::Venue, 0.9) &&
            tax_.add(set_, "musica pop", Axis::Genre, 0.85) &&
            tax_.add(set_, "latino", Axis::Genre, 0.7) &&
            tax_.add(set_, "ritornello", Axis::Section, 0.92) &&
            tax_.add(set_, "spinto", Axis::Energy, 0.88) &&
            tax_.add(set_, "lavaggio caldo", Axis::Look, 0.9) &&
            tax_.add(set_, "fasci", Axis::Look, 0.75);
  val_ = tax_.validate(set_);
  Query q; q.required = {{Axis::Event, "wedding", 1}, {Axis::Section, "chorus", 1}};
  q.anyOf = {{{Axis::Genre, "pop", 1}, {Axis::Genre, "rock", 1}}};
  q.excluded = {{Axis::Look, "strobe-heavy", 1}};
  q.energyMin = 2; q.energyMax = 4;
  match_ = tax_.match(set_, q);
  seeded_ = ok && val_.ok() && match_.matched;
  return seeded_;
}
std::string TaxonomySession::summary() const {
  if (!seeded_) return "Taxonomy S31.09 (SIM): demo not seeded yet.";
  std::string s = tax_.summary(set_, val_);
  s += "query match=" + std::string(match_.matched ? "yes" : "no") +
       " score=" + fmt("%.2f", match_.score) + "\n";
  for (auto& r : match_.reasons) s += "  " + r + "\n";
  return s;
}

}  // namespace lumen::taxonomy
