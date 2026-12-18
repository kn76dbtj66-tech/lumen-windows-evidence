// LUMEN converse2 — see converse2.hpp for the contract.
#include "lumen/converse2/converse2.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <regex>
#include <set>
#include <utility>

namespace lumen::converse2 {
namespace {

// ---------- text helpers (accent-folded, word-boundary aware) ----------
std::string fold(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char d = static_cast<unsigned char>(s[i + 1]);
            char base = 0;
            if ((d >= 0x80 && d <= 0x85) || (d >= 0xA0 && d <= 0xA5)) base = 'a';
            else if (d == 0x87 || d == 0xA7) base = 'c';
            else if ((d >= 0x88 && d <= 0x8B) || (d >= 0xA8 && d <= 0xAB)) base = 'e';
            else if ((d >= 0x8C && d <= 0x8F) || (d >= 0xAC && d <= 0xAF)) base = 'i';
            else if (d == 0x91 || d == 0xB1) base = 'n';
            else if ((d >= 0x92 && d <= 0x96) || (d >= 0xB2 && d <= 0xB6)) base = 'o';
            else if ((d >= 0x99 && d <= 0x9C) || (d >= 0xB9 && d <= 0xBC)) base = 'u';
            if (base) { out += base; i += 2; continue; }
        }
        if (c == 0xE2 && i + 2 < s.size() &&
            static_cast<unsigned char>(s[i + 1]) == 0x80 &&
            static_cast<unsigned char>(s[i + 2]) == 0x99) {  // ’ -> '
            out += '\''; i += 3; continue;
        }
        out += static_cast<char>(std::tolower(c));
        ++i;
    }
    return out;
}
bool isWordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)); }
bool has(const std::string& f, const std::string& phrase) {
    std::size_t pos = 0;
    while ((pos = f.find(phrase, pos)) != std::string::npos) {
        bool leftOk = pos == 0 || !isWordChar(f[pos - 1]);
        std::size_t end = pos + phrase.size();
        bool rightOk = end >= f.size() || !isWordChar(f[end]);
        if (leftOk && rightOk) return true;
        pos += 1;
    }
    return false;
}
bool hasAny(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (has(f, p)) return true;
    return false;
}
std::vector<std::string> words(const std::string& f) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : f) {
        if (isWordChar(c) || c == '.' || c == ',') cur += c;
        else if (!cur.empty()) { out.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
std::string fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.4g", v);
    return buf;
}
std::uint64_t fnv1a(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}
std::string hex64(std::uint64_t h) {
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx",
                  static_cast<unsigned long long>(h));
    return buf;
}

// ---------- number words IT/EN ----------
const std::map<std::string, double>& numberWords() {
    static const std::map<std::string, double> t = {
        {"zero",0},{"uno",1},{"una",1},{"un",1},{"due",2},{"tre",3},
        {"quattro",4},{"cinque",5},{"sei",6},{"sette",7},{"otto",8},
        {"nove",9},{"dieci",10},{"undici",11},{"dodici",12},{"tredici",13},
        {"quattordici",14},{"quindici",15},{"sedici",16},{"diciassette",17},
        {"diciotto",18},{"diciannove",19},{"venti",20},{"trenta",30},
        {"quaranta",40},{"cinquanta",50},{"sessanta",60},{"settanta",70},
        {"ottanta",80},{"novanta",90},
        {"one",1},{"two",2},{"three",3},{"four",4},{"five",5},{"six",6},
        {"seven",7},{"eight",8},{"nine",9},{"ten",10},{"eleven",11},
        {"twelve",12},{"thirteen",13},{"fourteen",14},{"fifteen",15},
        {"sixteen",16},{"seventeen",17},{"eighteen",18},{"nineteen",19},
        {"twenty",20},{"thirty",30},{"forty",40},{"fifty",50},{"sixty",60},
        {"seventy",70},{"eighty",80},{"ninety",90},
        {"dozzina",12},{"dozen",12},{"decina",10},
        {"centinaio",100},{"cinquantina",50},{"ventina",20},
    };
    return t;
}
bool isMultiplier(const std::string& w, double& mult) {
    if (w == "cento" || w == "hundred") { mult = 100; return true; }
    if (w == "mille" || w == "mila" || w == "thousand") { mult = 1000; return true; }
    // Italian fused hundreds: duecento, trecento, cinquecento...
    static const std::map<std::string, double> fused = {
        {"duecento",200},{"trecento",300},{"quattrocento",400},
        {"cinquecento",500},{"seicento",600},{"settecento",700},
        {"ottocento",800},{"novecento",900},{"duemila",2000},
        {"tremila",3000},{"cinquemila",5000},{"diecimila",10000},
    };
    auto it = fused.find(w);
    if (it != fused.end()) { mult = -it->second; return true; }  // absolute
    return false;
}
// Parse a digit token: "1.000"/"1,000" thousands, "8,5"/"8.5" decimal.
std::optional<double> digitToken(const std::string& w) {
    if (w.empty() || !std::isdigit(static_cast<unsigned char>(w[0])))
        return std::nullopt;
    std::string t = w;
    while (!t.empty() && (t.back() == '.' || t.back() == ',')) t.pop_back();
    auto sep = t.find_first_of(".,");
    try {
        if (sep == std::string::npos) return std::stod(t);
        std::string tail = t.substr(sep + 1);
        if (tail.size() == 3 && t.find_first_of(".,", sep + 1) == std::string::npos &&
            std::all_of(tail.begin(), tail.end(),
                        [](char c) { return std::isdigit((unsigned char)c); }))
            return std::stod(t.substr(0, sep) + tail);  // thousands
        std::replace(t.begin(), t.end(), ',', '.');
        return std::stod(t);
    } catch (...) { return std::nullopt; }
}
// All numbers in folded text, in order. Composite word numbers merge:
// "duecento cinquanta" -> 250, "two hundred fifty" -> 250.
std::vector<double> allNumbers(const std::string& f) {
    auto ws = words(f);
    std::vector<double> out;
    double acc = 0; bool inWord = false;
    auto flush = [&] { if (inWord) { out.push_back(acc); acc = 0; inWord = false; } };
    for (std::size_t i = 0; i < ws.size(); ++i) {
        const std::string& w = ws[i];
        if (auto d = digitToken(w)) { flush(); out.push_back(*d); continue; }
        double mult = 0;
        if (isMultiplier(w, mult)) {
            if (mult < 0) { if (!inWord) { acc = -mult; inWord = true; }
                            else acc += -mult; }
            else { acc = (inWord && acc > 0 ? acc : 1) * mult; inWord = true; }
            continue;
        }
        auto it = numberWords().find(w);
        if (it != numberWords().end()) {
            // "un/una/a" alone is an article, not a count, unless a
            // multiplier or unit-ish word follows.
            if ((w == "un" || w == "una" || w == "uno") &&
                !(i + 1 < ws.size() &&
                  (isMultiplier(ws[i + 1], mult) ||
                   numberWords().count(ws[i + 1])))) {
                flush(); continue;
            }
            static const std::set<std::string> collectives = {
                "centinaio", "cinquantina", "ventina", "dozzina", "decina",
                "dozen"};
            if (collectives.count(w))
                acc = (inWord && acc > 1) ? acc + it->second : it->second;
            else
                acc += it->second;
            inWord = true; continue;
        }
        if (w == "e" || w == "and") { if (inWord) continue; }
        if ((w == "couple" || w == "paio") && inWord == false) {
            // "a couple hundred" handled by multiplier next round.
            acc = 2; inWord = true; continue;
        }
        flush();
    }
    flush();
    return out;
}
// Last number in the window before `unit` (closest to it), words or digits.
std::optional<double> numberBeforeUnit(const std::string& f,
                                       std::initializer_list<const char*> units,
                                       std::size_t window = 48) {
    for (const char* u : units) {
        std::size_t pos = f.find(u);
        if (pos == std::string::npos) continue;
        std::size_t begin = pos > window ? pos - window : 0;
        auto nums = allNumbers(f.substr(begin, pos - begin));
        if (!nums.empty()) return nums.back();
    }
    return std::nullopt;
}
std::optional<double> numberAfterKeyword(const std::string& f,
                                         std::initializer_list<const char*> kws,
                                         std::size_t window = 40) {
    for (const char* k : kws) {
        std::size_t pos = f.find(k);
        if (pos == std::string::npos) continue;
        auto nums = allNumbers(f.substr(pos + std::string(k).size(), window));
        if (!nums.empty()) return nums.front();
    }
    return std::nullopt;
}

}  // namespace

std::optional<double> parseNumber(const std::string& text) {
    auto nums = allNumbers(fold(text));
    if (nums.empty()) return std::nullopt;
    return nums.front();
}

// ============================ language ==============================
const char* toString(Lang l) {
    switch (l) {
        case Lang::It: return "it";
        case Lang::En: return "en";
        case Lang::Mixed: return "mixed";
        default: return "unknown";
    }
}
Lang detectLanguage(const std::string& text) {
    std::string f = fold(text);
    int it = 0, en = 0;
    for (const char* w : {"il","lo","la","di","che","per","con","una","sono",
                          "ho","mi","ci","del","della","nel","palco","fari",
                          "luci","matrimonio","serata","persone","ospiti",
                          "come","dove","perche","non","tutto","questo",
                          "voglio","abbiamo","festa","cena","strobo","fumo"})
        if (has(f, w)) ++it;
    for (const char* w : {"the","and","with","for","have","will","people",
                          "guests","stage","lights","wedding","party",
                          "how","where","why","not","this","want","we",
                          "fixtures","strobe","haze","night","show"})
        if (has(f, w)) ++en;
    if (it == 0 && en == 0) return Lang::Unknown;
    if (it >= 3 && en >= 3 && std::min(it, en) * 2 >= std::max(it, en))
        return Lang::Mixed;
    return it >= en ? Lang::It : Lang::En;
}

const char* toString(MusicSource m) {
    switch (m) {
        case MusicSource::LiveBand: return "live_band";
        case MusicSource::Dj: return "dj";
        case MusicSource::Playlist: return "playlist";
        case MusicSource::Orchestra: return "orchestra";
        case MusicSource::SpeechOnly: return "speech_only";
        case MusicSource::Mixed: return "mixed";
        default: return "unknown";
    }
}
const char* toString(BudgetTier b) {
    switch (b) {
        case BudgetTier::Low: return "low";
        case BudgetTier::Standard: return "standard";
        case BudgetTier::Premium: return "premium";
        default: return "unknown";
    }
}
const char* toString(ShowPhase p) {
    switch (p) {
        case ShowPhase::Doors: return "doors";
        case ShowPhase::Ceremony: return "ceremony";
        case ShowPhase::Speech: return "speech";
        case ShowPhase::Dinner: return "dinner";
        case ShowPhase::Performance: return "performance";
        case ShowPhase::Party: return "party";
        case ShowPhase::Awards: return "awards";
        case ShowPhase::Closing: return "closing";
    }
    return "unknown";
}

// ===================== extended situation ===========================
namespace {
// Rendered slot map for provenance diffing.
std::map<std::string, std::string> slotSnapshot(const ExtendedSituation& s) {
    std::map<std::string, std::string> m;
    auto put = [&](const char* k, std::string v) { m[k] = std::move(v); };
    put("category", converse::toString(s.base.category));
    put("venue", converse::toString(s.base.venue));
    if (s.base.audienceSize) put("audience_size", fmt(*s.base.audienceSize));
    if (s.audienceMin) put("audience_range",
                            fmt(*s.audienceMin) + "-" + fmt(s.audienceMax.value_or(0)));
    if (s.base.fixtureCount) put("fixture_count", fmt(*s.base.fixtureCount));
    if (s.base.stageWidthM) put("stage_width_m", fmt(*s.base.stageWidthM));
    if (s.stageDepthM) put("stage_depth_m", fmt(*s.stageDepthM));
    if (s.ceilingHeightM) put("ceiling_m", fmt(*s.ceilingHeightM));
    if (s.powerKw) put("power_kw", fmt(*s.powerKw));
    if (s.startHour) put("start_hour", fmt(*s.startHour));
    if (s.endHour) put("end_hour", fmt(*s.endHour));
    if (s.base.durationHours) put("duration_h", fmt(*s.base.durationHours));
    if (s.music != MusicSource::Unknown) put("music", toString(s.music));
    if (s.budget != BudgetTier::Unknown) put("budget", toString(s.budget));
    if (s.hazeAllowed) put("haze_allowed", *s.hazeAllowed ? "yes" : "no");
    if (s.base.hasHaze) put("has_haze", *s.base.hasHaze ? "yes" : "no");
    if (s.base.hasMovingHeads)
        put("moving_heads", *s.base.hasMovingHeads ? "yes" : "no");
    put("children", s.base.childrenPresent ? "yes" : "no");
    put("photosensitivity", s.base.photosensitivityRisk ? "yes" : "no");
    put("strobe_forbidden", s.base.strobeForbidden ? "yes" : "no");
    put("camera_stream", s.cameraOrStream ? "yes" : "no");
    put("led_wall", s.ledWall ? "yes" : "no");
    if (!s.base.genre.empty()) put("genre", s.base.genre);
    if (!s.base.mood.empty()) put("mood", s.base.mood);
    if (!s.phases.empty()) {
        std::string v;
        for (auto p : s.phases) { if (!v.empty()) v += ","; v += toString(p); }
        put("phases", v);
    }
    return m;
}
bool safetySlot(const std::string& k) {
    return k == "children" || k == "photosensitivity" ||
           k == "strobe_forbidden" || k == "haze_allowed";
}
void recomputeCategory(ExtendedSituation& s) {
    double best = 0, second = 0;
    SituationCategory bestCat = SituationCategory::Unknown;
    for (const auto& [cat, score] : s.base.categoryScores) {
        if (score > best) { second = best; best = score; bestCat = cat; }
        else if (score > second) second = score;
    }
    s.base.category = bestCat;
    s.categoryMargin = best > 0 ? (best - second) / best : 1.0;
    s.categoryAmbiguous = best > 0 && second > 0 && s.categoryMargin < 0.25;
    if (best > 0)
        s.base.categoryConfidence = clamp01(0.45 + 0.18 * best -
                                            0.25 * (second / best));
    else
        s.base.categoryConfidence = 0;
}
}  // namespace

double ExtendedSituation::completeness() const {
    double got = 0, total = 0;
    auto slot = [&](bool known, double w) { total += w; if (known) got += w; };
    slot(base.category != SituationCategory::Unknown, 3);
    slot(!categoryAmbiguous, 1);
    slot(base.venue != VenueKind::Unknown, 1.5);
    slot(base.audienceSize.has_value(), 1.5);
    slot(base.fixtureCount.has_value(), 1.5);
    slot(base.stageWidthM.has_value(), 1);
    slot(music != MusicSource::Unknown, 1);
    slot(!base.genre.empty() || !base.mood.empty() || base.energy.has_value(), 1);
    slot(startHour.has_value() || base.durationHours.has_value(), 0.5);
    slot(hazeAllowed.has_value() || base.hasHaze.has_value(), 0.5);
    return total ? got / total : 0;
}
bool ExtendedSituation::strobePermitted() const {
    return base.strobePermitted();
}
double ExtendedSituation::strobeCapHz() const {
    double cap = base.strobeCapHz();
    if (cameraOrStream && cap > 1.0) cap = 1.0;  // camera flicker duty
    return cap;
}
bool ExtendedSituation::hazeUsable() const {
    if (hazeAllowed.has_value() && !*hazeAllowed) return false;
    return base.hasHaze.value_or(false);
}
std::string ExtendedSituation::fingerprint() const {
    std::string canon;
    for (const auto& [k, v] : slotSnapshot(*this)) canon += k + "=" + v + ";";
    canon += "colors_wanted=";
    for (auto& c : base.colorsWanted) canon += c + ",";
    canon += ";colors_forbidden=";
    for (auto& c : base.colorsForbidden) canon += c + ",";
    return hex64(fnv1a(canon));
}

void extractExtended(const std::string& textIn, ExtendedSituation& s) {
    std::string text = textIn.substr(0, 4000);  // paste-bomb guard (v1 cfg)
    auto before = slotSnapshot(s);
    ++s.turns;
    Lang lang = detectLanguage(text);
    if (lang == Lang::It) s.language = "it";
    else if (lang == Lang::En) s.language = "en";
    std::string f = fold(text);

    // --- explicit retractions first: v1 scores only accumulate, so a
    // "non e' un matrimonio" must zero that category before v1 re-adds
    // its keyword weight for this same utterance.
    static const std::vector<std::pair<const char*, SituationCategory>> retract = {
        {"matrimonio", SituationCategory::Wedding},
        {"wedding", SituationCategory::Wedding},
        {"conferenza", SituationCategory::CorporateConference},
        {"conference", SituationCategory::CorporateConference},
        {"discoteca", SituationCategory::DjClubNight},
        {"festival", SituationCategory::FestivalOutdoor},
        {"concerto rock", SituationCategory::LiveRockConcert},
        {"concerto pop", SituationCategory::PopConcert},
        {"sfilata", SituationCategory::FashionRunway},
        {"runway", SituationCategory::FashionRunway},
        {"museo", SituationCategory::ExhibitionMuseum},
        {"museum", SituationCategory::ExhibitionMuseum},
        {"cena di gala", SituationCategory::GalaDinner},
        {"gala", SituationCategory::GalaDinner},
    };
    std::set<SituationCategory> retracted;
    for (const auto& [word, cat] : retract) {
        for (const char* neg : {"non e' un", "non e' una", "non e' il",
                                "non e' la", "not a", "not an", "not the",
                                "niente ", "no "}) {
            if (has(f, std::string(neg) + " " + word) ||
                has(f, std::string(neg) + word)) {
                retracted.insert(cat);
                s.base.categoryScores[cat] = -100;  // v1 add cannot revive
                break;
            }
        }
    }

    converse::extractSituation(text, s.base);
    for (auto cat : retracted) s.base.categoryScores.erase(cat);

    // --- extra category vocabulary v1 lacks ---
    auto addScore = [&](SituationCategory c, double weight,
                        std::initializer_list<const char*> ws) {
        if (retracted.count(c)) return;
        for (const char* w : ws) if (has(f, w)) { s.base.categoryScores[c] += weight; return; }
    };
    addScore(SituationCategory::HouseParty, 3,
             {"compleanno", "birthday", "festa di compleanno", "birthday party"});
    addScore(SituationCategory::GalaDinner, 3,
             {"battesimo", "comunione", "cresima", "anniversario",
              "anniversary", "festa aziendale", "company party",
              "festa di natale", "christmas party", "capodanno",
              "new year's eve", "laurea", "graduation party"});
    addScore(SituationCategory::BarPubLive, 2.5,
             {"karaoke", "stand up", "stand-up", "comedy night", "open mic"});
    addScore(SituationCategory::TheatreDrama, 2.5,
             {"commedia", "monologo", "cabaret"});
    if (hasAny(f, {"niente bambini", "no children", "senza bambini",
                   "non ci sono bambini", "no kids"}))
        s.base.categoryScores[SituationCategory::SchoolShow] -= 1.5;
    recomputeCategory(s);

    // --- safety-flag retractions (explicit only, recorded) ---
    if (hasAny(f, {"niente bambini", "no children", "non ci sono bambini",
                   "senza bambini", "no kids", "solo adulti", "adults only"}))
        s.base.childrenPresent = false;
    if (hasAny(f, {"nessuno e' fotosensibile", "no one is photosensitive",
                   "nessun fotosensibile", "no photosensitive guests",
                   "nessuna epilessia", "no epilepsy"}))
        s.base.photosensitivityRisk = false;
    if (hasAny(f, {"strobo va bene", "strobe is ok", "strobe is fine",
                   "lo strobo si puo", "strobe allowed"}) &&
        !s.base.photosensitivityRisk && !s.base.childrenPresent)
        s.base.strobeForbidden = false;

    // --- audience range / number words ---
    {
        static const std::regex rangeRe(
            R"((\d{1,6})\s*(?:-|–|/|e|and|to)\s*(\d{1,6})\s*(persone|people|ospiti|guests|spettatori|invitati))");
        std::smatch m;
        if (std::regex_search(f, m, rangeRe)) {
            int a = std::stoi(m[1].str()), b = std::stoi(m[2].str());
            if (a > b) std::swap(a, b);
            s.audienceMin = a; s.audienceMax = b;
            s.base.audienceSize = (a + b) / 2;
        } else if (auto n = numberBeforeUnit(
                       f, {"persone", "people", "ospiti", "guests",
                           "spettatori", "invitati", "posti"})) {
            if (*n >= 1 && *n <= 200000) s.base.audienceSize = int(*n);
        }
    }
    if (auto n = numberBeforeUnit(f, {"fari", "fixtures", "proiettori",
                                      "teste mobili", "moving heads"}))
        if (*n >= 0 && *n <= 5000) s.base.fixtureCount = int(*n);

    // --- stage dimensions "6x4 (metri)", feet conversion ---
    {
        static const std::regex dimRe(
            R"((\d+(?:[.,]\d+)?)\s*[x]\s*(\d+(?:[.,]\d+)?))");
        std::smatch m;
        if (std::regex_search(f, m, dimRe) &&
            hasAny(f, {"palco", "stage", "metri", "meters", "m "})) {
            auto num = [](std::string v) {
                std::replace(v.begin(), v.end(), ',', '.');
                return std::stod(v);
            };
            double a = num(m[1].str()), b = num(m[2].str());
            if (a >= 1 && a <= 100 && b >= 1 && b <= 100) {
                s.base.stageWidthM = a; s.stageDepthM = b;
            }
        }
    }
    if (auto n = numberBeforeUnit(f, {"metri di profondita", "m di profondita",
                                      "metres deep", "meters deep"}))
        s.stageDepthM = *n;
    if (hasAny(f, {"palco", "stage"})) {
        if (auto n = numberBeforeUnit(f, {"piedi", "feet", "ft"}))
            s.base.stageWidthM = *n * 0.3048;
        else if (auto n = numberBeforeUnit(f, {"metri", "meters", "metres"}))
            if (!s.base.stageWidthM || hasAny(f, {"largo", "wide", "larghezza"}))
                s.base.stageWidthM = *n;
    }
    if (auto n = numberAfterKeyword(f, {"soffitto", "ceiling"})) {
        bool feet = hasAny(f, {"piedi", "feet", "ft"});
        double v = feet ? *n * 0.3048 : *n;
        if (v >= 2 && v <= 60) s.ceilingHeightM = v;
    }
    if (auto n = numberBeforeUnit(f, {"metri di altezza", "m di altezza",
                                      "metres high", "meters high"}))
        s.ceilingHeightM = *n;

    // --- power ---
    if (auto n = numberBeforeUnit(f, {"kw", "kilowatt"})) s.powerKw = *n;
    else if (auto n = numberBeforeUnit(f, {"ampere", "amps", "amp"})) {
        bool three = hasAny(f, {"trifase", "three-phase", "three phase"});
        s.powerKw = *n * (three ? 0.693 : 0.23);  // 400V 3ph / 230V 1ph
    }

    // --- schedule: "dalle 21 alle 2", "from 9pm to 2am", "inizia alle 20:30"
    auto hourOf = [&](const std::string& tok, bool pmHint) -> std::optional<double> {
        static const std::regex hre(R"((\d{1,2})(?:[:.](\d{2}))?\s*(am|pm)?)");
        std::smatch m;
        if (!std::regex_search(tok, m, hre)) return std::nullopt;
        double h = std::stod(m[1].str());
        if (m[2].matched) h += std::stod(m[2].str()) / 60.0;
        std::string ap = m[3].matched ? m[3].str() : "";
        if (ap == "pm" && h < 12) h += 12;
        if (ap == "am" && h == 12) h = 0;
        if (ap.empty() && pmHint && h >= 1 && h <= 11) h += 12;
        if (h < 0 || h > 24) return std::nullopt;
        return h;
    };
    {
        static const std::regex rangeRe(
            R"((?:dalle|da|from)\s+(\d{1,2}(?:[:.]\d{2})?\s*(?:am|pm)?)\s+(?:alle|a|to|until)\s+(\d{1,2}(?:[:.]\d{2})?\s*(?:am|pm)?|mezzanotte|midnight))");
        std::smatch m;
        if (std::regex_search(f, m, rangeRe)) {
            bool evening = hasAny(f, {"sera", "evening", "notte", "night"});
            if (auto h = hourOf(m[1].str(), evening)) s.startHour = *h;
            std::string end = m[2].str();
            if (end == "mezzanotte" || end == "midnight") s.endHour = 24;
            else if (auto h = hourOf(end, false)) s.endHour = *h;
        }
        if (!s.startHour)
            if (auto n = numberAfterKeyword(
                    f, {"inizia alle", "inizio alle", "starts at", "start at",
                        "comincia alle", "alle ore"}))
                if (*n >= 0 && *n <= 24) s.startHour = *n;
        if (hasAny(f, {"fino a mezzanotte", "until midnight", "entro mezzanotte"}))
            s.endHour = 24;
        if (s.startHour && s.endHour) {
            double end = *s.endHour;
            if (end <= *s.startHour) end += 24;  // crosses midnight
            s.endHour = end;
            s.base.durationHours = end - *s.startHour;
        }
    }

    // --- music source / phases / duties ---
    if (hasAny(f, {"band dal vivo", "live band", "gruppo dal vivo", "band live"}))
        s.music = MusicSource::LiveBand;
    if (hasAny(f, {"orchestra", "orchestral"})) s.music = MusicSource::Orchestra;
    if (hasAny(f, {"playlist", "musica registrata", "recorded music", "spotify"}))
        s.music = MusicSource::Playlist;
    if (hasAny(f, {"solo discorsi", "speech only", "solo parlato", "no music",
                   "niente musica"}))
        s.music = MusicSource::SpeechOnly;
    if (has(f, "dj") && s.music == MusicSource::Unknown) s.music = MusicSource::Dj;
    if (hasAny(f, {"band e dj", "dj e band", "band and dj", "dj and band"}))
        s.music = MusicSource::Mixed;

    auto addPhase = [&](ShowPhase p, std::initializer_list<const char*> ws) {
        if (hasAny(f, ws) &&
            std::find(s.phases.begin(), s.phases.end(), p) == s.phases.end())
            s.phases.push_back(p);
    };
    addPhase(ShowPhase::Doors, {"apertura porte", "doors open", "accoglienza ospiti"});
    addPhase(ShowPhase::Ceremony, {"cerimonia", "ceremony"});
    addPhase(ShowPhase::Speech, {"discorsi", "speeches", "brindisi", "toast",
                                 "presentazione sul palco"});
    addPhase(ShowPhase::Dinner, {"cena", "dinner", "banchetto", "aperitivo"});
    addPhase(ShowPhase::Performance, {"esibizione", "performance", "concerto",
                                      "spettacolo", "show"});
    addPhase(ShowPhase::Party, {"festa finale", "party", "balli", "dancing",
                                "discoteca finale"});
    addPhase(ShowPhase::Awards, {"premiazione", "awards", "premi"});
    addPhase(ShowPhase::Closing, {"chiusura", "closing", "saluti finali"});
    std::sort(s.phases.begin(), s.phases.end(),
              [](ShowPhase a, ShowPhase b) { return int(a) < int(b); });

    if (hasAny(f, {"fumo vietato", "haze not allowed", "no fog allowed",
                   "fumo non consentito", "vietato il fumo", "no haze allowed",
                   "allarme antincendio", "smoke alarm"}))
        s.hazeAllowed = false;
    if (hasAny(f, {"fumo consentito", "haze allowed", "fumo permesso",
                   "fog allowed"}))
        s.hazeAllowed = true;
    if (hasAny(f, {"telecamera", "telecamere", "camera", "cameras",
                   "streaming", "diretta streaming", "livestream",
                   "registrazione video", "video recording"}))
        s.cameraOrStream = true;
    if (hasAny(f, {"ledwall", "led wall", "maxi schermo", "video wall",
                   "schermo led", "led screen"}))
        s.ledWall = true;
    if (hasAny(f, {"seguipersona", "followspot", "follow spot", "occhio di bue"}))
        s.followspotWanted = true;
    if (hasAny(f, {"coprifuoco", "curfew", "vicini", "neighbours", "neighbors",
                   "limite di rumore", "noise limit", "ordinanza"}))
        s.noiseCurfew = true;
    if (hasAny(f, {"rischio pioggia", "rain forecast", "meteo incerto",
                   "might rain", "se piove"}))
        s.outdoorWeatherRisk = true;

    // --- budget ---
    if (hasAny(f, {"budget basso", "poco budget", "low budget", "economico",
                   "spendere poco", "tight budget"}))
        s.budget = BudgetTier::Low;
    if (hasAny(f, {"budget alto", "premium", "senza limiti di budget",
                   "no budget limit", "top di gamma"}))
        s.budget = BudgetTier::Premium;
    if (auto n = numberAfterKeyword(f, {"budget di", "budget of", "budget:"}))
        s.budget = *n < 1000 ? BudgetTier::Low
                   : *n > 5000 ? BudgetTier::Premium : BudgetTier::Standard;

    // --- brand colours (hex literals) ---
    {
        static const std::regex hexRe(R"(#[0-9a-f]{6}\b)");
        for (auto it = std::sregex_iterator(f.begin(), f.end(), hexRe);
             it != std::sregex_iterator(); ++it) {
            std::string hex = it->str();
            if (std::find(s.brandColors.begin(), s.brandColors.end(), hex) ==
                s.brandColors.end())
                s.brandColors.push_back(hex);
        }
    }

    // --- provenance + contradictions from the snapshot diff ---
    auto after = slotSnapshot(s);
    std::string src = text.substr(0, 120);
    for (const auto& [k, v] : after) {
        auto it = before.find(k);
        if (it != before.end() && it->second == v) continue;
        bool corrected = it != before.end();
        s.provenance.push_back({k, v, src, s.turns,
                                k == "category" ? s.base.categoryConfidence
                                                : 0.85,
                                corrected});
        if (corrected) {
            bool material = safetySlot(k) || k == "category" || k == "venue" ||
                            k == "music" || k == "haze_allowed";
            if (k == "audience_size" || k == "fixture_count") {
                double a = std::stod(it->second), b = std::stod(v);
                material = a > 0 && std::abs(b - a) / a > 0.3;
            }
            if (material)
                s.contradictions.push_back(
                    {k, it->second, v,
                     "slot '" + k + "' changed from " + it->second + " to " +
                         v + " (later statement wins)",
                     safetySlot(k)});
        }
    }
}
ExtendedSituation extractExtended(const std::string& text) {
    ExtendedSituation s;
    extractExtended(text, s);
    return s;
}
}  // namespace lumen::converse2
