// LUMEN conversational AI foundation — see converse.hpp for the contract.
#include "lumen/converse/converse.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <regex>
#include <set>
#include <utility>

namespace lumen::converse {
namespace {

// ---------- text helpers (IT/EN, accent-folded, word-boundary aware) ----------
std::string fold(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {  // Latin-1 supplement accents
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
        out += static_cast<char>(std::tolower(c));
        ++i;
    }
    return out;
}
bool isWordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)); }
// Phrase match on folded text with word boundaries at both ends.
bool has(const std::string& folded, const std::string& phrase) {
    std::size_t pos = 0;
    while ((pos = folded.find(phrase, pos)) != std::string::npos) {
        bool leftOk = pos == 0 || !isWordChar(folded[pos - 1]);
        std::size_t end = pos + phrase.size();
        bool rightOk = end >= folded.size() || !isWordChar(folded[end]);
        if (leftOk && rightOk) return true;
        pos += 1;
    }
    return false;
}
bool hasAny(const std::string& f, std::initializer_list<const char*> phrases) {
    for (const char* p : phrases) if (has(f, p)) return true;
    return false;
}
std::optional<double> numberNear(const std::string& f,
                                 std::initializer_list<const char*> units) {
    static const std::regex numRe(R"((\d+(?:[.,]\d+)?))");
    for (const char* u : units) {
        std::size_t pos = f.find(u);
        if (pos == std::string::npos) continue;
        // search a window before the unit for the closest number
        std::size_t begin = pos > 24 ? pos - 24 : 0;
        std::string window = f.substr(begin, pos - begin);
        std::smatch m; std::optional<double> best;
        auto it = window.cbegin();
        while (std::regex_search(it, window.cend(), m, numRe)) {
            std::string v = m[1].str();
            std::replace(v.begin(), v.end(), ',', '.');
            best = std::stod(v);
            it = m.suffix().first;
        }
        if (best) return best;
    }
    return std::nullopt;
}
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
bool it(const std::string& lang) { return lang == "it"; }

const std::vector<std::pair<const char*, std::vector<const char*>>>& colorWords() {
    static const std::vector<std::pair<const char*, std::vector<const char*>>> t = {
        {"warm_white", {"bianco caldo", "warm white", "luce calda"}},
        {"cool_white", {"bianco freddo", "cool white", "luce fredda"}},
        {"amber", {"ambra", "amber", "dorato", "gold", "oro"}},
        {"red", {"rosso", "rossa", "red"}},
        {"orange", {"arancione", "orange"}},
        {"yellow", {"giallo", "gialla", "yellow"}},
        {"green", {"verde", "green"}},
        {"cyan", {"ciano", "cyan", "azzurro"}},
        {"blue", {"blu", "blue"}},
        {"violet", {"viola", "violet", "purple", "magenta"}},
        {"pink", {"rosa", "pink"}},
    };
    return t;
}

}  // namespace

// ============================ categories ============================
const char* toString(SituationCategory c) {
    switch (c) {
        case SituationCategory::Wedding: return "wedding";
        case SituationCategory::CorporateConference: return "corporate_conference";
        case SituationCategory::TheatreDrama: return "theatre_drama";
        case SituationCategory::Musical: return "musical";
        case SituationCategory::LiveRockConcert: return "live_rock_concert";
        case SituationCategory::PopConcert: return "pop_concert";
        case SituationCategory::DjClubNight: return "dj_club_night";
        case SituationCategory::FestivalOutdoor: return "festival_outdoor";
        case SituationCategory::WorshipService: return "worship_service";
        case SituationCategory::SchoolShow: return "school_show";
        case SituationCategory::DanceRecital: return "dance_recital";
        case SituationCategory::FashionRunway: return "fashion_runway";
        case SituationCategory::ProductLaunch: return "product_launch";
        case SituationCategory::GalaDinner: return "gala_dinner";
        case SituationCategory::SportsArena: return "sports_arena";
        case SituationCategory::BroadcastTv: return "broadcast_tv";
        case SituationCategory::HouseParty: return "house_party";
        case SituationCategory::BarPubLive: return "bar_pub_live";
        case SituationCategory::ExhibitionMuseum: return "exhibition_museum";
        default: return "unknown";
    }
}
std::vector<SituationCategory> allSituationCategories() {
    std::vector<SituationCategory> v;
    for (int i = 1; i <= kSituationCategoryCount; ++i)
        v.push_back(static_cast<SituationCategory>(i));
    return v;
}
const char* toString(VenueKind v) {
    switch (v) {
        case VenueKind::Indoor: return "indoor";
        case VenueKind::Outdoor: return "outdoor";
        case VenueKind::Tent: return "tent";
        case VenueKind::Arena: return "arena";
        case VenueKind::Club: return "club";
        case VenueKind::Church: return "church";
        case VenueKind::Theatre: return "theatre";
        case VenueKind::Restaurant: return "restaurant";
        case VenueKind::SchoolHall: return "school_hall";
        case VenueKind::Studio: return "studio";
        case VenueKind::Home: return "home";
        case VenueKind::Museum: return "museum";
        default: return "unknown";
    }
}

CategoryProfile profileFor(SituationCategory c) {
    CategoryProfile p; p.category = c;
    switch (c) {
        case SituationCategory::Wedding:
            p.palette = {"warm_white", "amber", "pink"}; p.baseIntensity = .75;
            p.movementEnergy = .3; p.audienceLight = true; p.faceLightCritical = true;
            p.directorMode = "assisted"; p.note = "Elegant, faces first; energy only for the party part."; break;
        case SituationCategory::CorporateConference:
            p.palette = {"cool_white", "blue"}; p.baseIntensity = .8;
            p.movementEnergy = .05; p.faceLightCritical = true; p.audienceLight = true;
            p.directorMode = "suggest"; p.note = "Readable faces and slides; movement would distract."; break;
        case SituationCategory::TheatreDrama:
            p.palette = {"warm_white", "amber", "blue"}; p.baseIntensity = .7;
            p.movementEnergy = .1; p.faceLightCritical = true; p.hazeSuggested = true;
            p.directorMode = "suggest"; p.note = "Cue-driven drama; Director suggests, operator fires."; break;
        case SituationCategory::Musical:
            p.palette = {"amber", "pink", "cyan", "violet"}; p.baseIntensity = .85;
            p.movementEnergy = .5; p.faceLightCritical = true; p.hazeSuggested = true;
            p.directorMode = "assisted"; p.note = "Big numbers, saturated colour, faces never lost."; break;
        case SituationCategory::LiveRockConcert:
            p.palette = {"red", "amber", "cool_white", "blue"}; p.baseIntensity = .9;
            p.movementEnergy = .8; p.strobeAllowed = true; p.maxStrobeHz = 3;
            p.hazeSuggested = true; p.directorMode = "automatic";
            p.note = "High energy, back-light and beams; strobe only on peaks."; break;
        case SituationCategory::PopConcert:
            p.palette = {"pink", "cyan", "violet", "cool_white"}; p.baseIntensity = .9;
            p.movementEnergy = .7; p.strobeAllowed = true; p.maxStrobeHz = 2;
            p.hazeSuggested = true; p.faceLightCritical = true;
            p.directorMode = "automatic"; p.note = "Bright, colourful, camera-friendly."; break;
        case SituationCategory::DjClubNight:
            p.palette = {"violet", "cyan", "blue", "magenta"}; p.baseIntensity = .85;
            p.movementEnergy = .95; p.strobeAllowed = true; p.maxStrobeHz = 3;
            p.hazeSuggested = true; p.directorMode = "automatic";
            p.note = "Beat-driven; breakdowns go dark and slow, drops explode."; break;
        case SituationCategory::FestivalOutdoor:
            p.palette = {"cool_white", "cyan", "amber", "violet"}; p.baseIntensity = .9;
            p.movementEnergy = .75; p.strobeAllowed = true; p.maxStrobeHz = 2;
            p.directorMode = "automatic"; p.note = "Punch through ambient light; haze rarely survives wind."; break;
        case SituationCategory::WorshipService:
            p.palette = {"warm_white", "amber", "blue"}; p.baseIntensity = .75;
            p.movementEnergy = .15; p.faceLightCritical = true; p.audienceLight = true;
            p.hazeSuggested = true; p.directorMode = "assisted";
            p.note = "Warm and reverent; congregation readable for lyrics."; break;
        case SituationCategory::SchoolShow:
            p.palette = {"warm_white", "cyan", "pink", "yellow"}; p.baseIntensity = .8;
            p.movementEnergy = .35; p.faceLightCritical = true; p.audienceLight = true;
            p.directorMode = "assisted"; p.note = "Every kid visible for parents' photos; no strobe."; break;
        case SituationCategory::DanceRecital:
            p.palette = {"blue", "violet", "pink", "warm_white"}; p.baseIntensity = .8;
            p.movementEnergy = .3; p.hazeSuggested = true; p.directorMode = "assisted";
            p.note = "Side light sculpts bodies; colour washes per piece."; break;
        case SituationCategory::FashionRunway:
            p.palette = {"cool_white"}; p.baseIntensity = .9; p.movementEnergy = .05;
            p.faceLightCritical = true; p.directorMode = "suggest";
            p.note = "Neutral, even, colour-true: clothes are the show."; break;
        case SituationCategory::ProductLaunch:
            p.palette = {"cool_white", "blue", "cyan"}; p.baseIntensity = .85;
            p.movementEnergy = .35; p.faceLightCritical = true; p.hazeSuggested = true;
            p.directorMode = "assisted"; p.note = "Reveal moment first, brand colours after."; break;
        case SituationCategory::GalaDinner:
            p.palette = {"warm_white", "amber"}; p.baseIntensity = .6;
            p.movementEnergy = .1; p.audienceLight = true; p.faceLightCritical = true;
            p.directorMode = "assisted"; p.note = "Candlelight warmth; guests must see food and faces."; break;
        case SituationCategory::SportsArena:
            p.palette = {"cool_white"}; p.baseIntensity = .9; p.movementEnergy = .2;
            p.audienceLight = true; p.directorMode = "suggest";
            p.note = "Even, bright, flicker-free for play and cameras."; break;
        case SituationCategory::BroadcastTv:
            p.palette = {"cool_white", "blue"}; p.baseIntensity = .85;
            p.movementEnergy = .15; p.faceLightCritical = true;
            p.directorMode = "suggest"; p.note = "Camera exposure rules: no flicker, no surprises."; break;
        case SituationCategory::HouseParty:
            p.palette = {"violet", "pink", "cyan", "amber"}; p.baseIntensity = .7;
            p.movementEnergy = .7; p.strobeAllowed = true; p.maxStrobeHz = 1.5;
            p.directorMode = "automatic"; p.note = "Small rig, big fun; neighbours set the ceiling."; break;
        case SituationCategory::BarPubLive:
            p.palette = {"amber", "red", "warm_white"}; p.baseIntensity = .7;
            p.movementEnergy = .4; p.faceLightCritical = true; p.hazeSuggested = true;
            p.directorMode = "assisted"; p.note = "Intimate stage wash; audience stays cosy."; break;
        case SituationCategory::ExhibitionMuseum:
            p.palette = {"warm_white"}; p.baseIntensity = .65; p.movementEnergy = 0;
            p.audienceLight = true; p.directorMode = "suggest";
            p.note = "Static, conservation-safe levels; artwork first."; break;
        default:
            p.palette = {"warm_white", "blue"}; p.directorMode = "suggest";
            p.note = "Unclassified: conservative general-purpose look."; break;
    }
    return p;
}

// ============================ situation extraction ============================
namespace {
struct CategoryKeywords { SituationCategory cat; std::vector<std::pair<const char*, double>> words; };
const std::vector<CategoryKeywords>& categoryKeywords() {
    static const std::vector<CategoryKeywords> t = {
        {SituationCategory::Wedding, {{"matrimonio",3},{"nozze",3},{"sposi",2.5},{"sposa",2},{"wedding",3},{"banchetto nuziale",3}}},
        {SituationCategory::CorporateConference, {{"conferenza",3},{"conference",3},{"convegno",3},{"aziendale",2.5},{"corporate",3},{"presentazione aziendale",3},{"meeting",1.5},{"summit",2.5}}},
        {SituationCategory::TheatreDrama, {{"teatro",2},{"spettacolo teatrale",3},{"prosa",3},{"dramma",2.5},{"theatre",2},{"theater",2},{"play",1},{"attori",1.5}}},
        {SituationCategory::Musical, {{"musical",3.5}}},
        {SituationCategory::LiveRockConcert, {{"concerto rock",3.5},{"rock",2},{"metal",2.5},{"punk",2.5},{"band",1.5},{"live band",2.5}}},
        {SituationCategory::PopConcert, {{"concerto pop",3.5},{"pop",2},{"cantante",1.5},{"concerto",1.5},{"concert",1.5}}},
        {SituationCategory::DjClubNight, {{"dj",3},{"discoteca",3},{"club",2.5},{"techno",3},{"house music",2.5},{"rave",3},{"serata in disco",3},{"nightclub",3}}},
        {SituationCategory::FestivalOutdoor, {{"festival",3.5},{"sagra",2.5},{"festa di paese",2.5},{"open air",3}}},
        {SituationCategory::WorshipService, {{"chiesa",2.5},{"culto",3},{"messa",2.5},{"worship",3.5},{"preghiera",2},{"gospel",2.5},{"parrocchia",2.5}}},
        {SituationCategory::SchoolShow, {{"scuola",3},{"saggio scolastico",3.5},{"recita scolastica",3.5},{"school",3},{"bambini",1.5},{"alunni",2.5}}},
        {SituationCategory::DanceRecital, {{"saggio di danza",3.5},{"danza",2.5},{"balletto",3},{"dance recital",3.5},{"ballerini",2}}},
        {SituationCategory::FashionRunway, {{"sfilata",3.5},{"moda",2.5},{"runway",3.5},{"fashion",3}}},
        {SituationCategory::ProductLaunch, {{"lancio prodotto",3.5},{"presentazione prodotto",3},{"product launch",3.5},{"inaugurazione",2},{"reveal",1.5}}},
        {SituationCategory::GalaDinner, {{"cena di gala",3.5},{"gala",3},{"cena elegante",2.5},{"banchetto",1.5},{"gala dinner",3.5}}},
        {SituationCategory::SportsArena, {{"palazzetto",3},{"sport",2},{"partita",2.5},{"arena sportiva",3.5},{"stadio",2.5},{"sports",2.5}}},
        {SituationCategory::BroadcastTv, {{"televisione",3},{"studio tv",3.5},{"diretta tv",3.5},{"broadcast",3.5},{"streaming",2},{"registrazione tv",3}}},
        {SituationCategory::HouseParty, {{"festa a casa",3.5},{"festa in casa",3.5},{"house party",3.5},{"compleanno a casa",3},{"giardino di casa",2}}},
        {SituationCategory::BarPubLive, {{"pub",3},{"bar",2},{"birreria",3},{"locale",1},{"aperitivo",1.5},{"acoustic",1.5},{"acustico",1.5}}},
        {SituationCategory::ExhibitionMuseum, {{"museo",3.5},{"mostra",3},{"esposizione",3},{"galleria",2.5},{"museum",3.5},{"exhibition",3.5}}},
    };
    return t;
}
}  // namespace

double Situation::completeness() const {
    double got = 0, total = 0;
    auto slot = [&](bool known, double w) { total += w; if (known) got += w; };
    slot(category != SituationCategory::Unknown, 3);
    slot(venue != VenueKind::Unknown, 1.5);
    slot(audienceSize.has_value(), 1.5);
    slot(fixtureCount.has_value(), 1.5);
    slot(stageWidthM.has_value(), 1);
    slot(!genre.empty() || !mood.empty() || energy.has_value(), 1);
    slot(hasMovingHeads.has_value() || hasHaze.has_value(), 0.5);
    return total ? got / total : 0;
}
bool Situation::strobePermitted() const {
    if (strobeForbidden || photosensitivityRisk || childrenPresent) return false;
    return profileFor(category).strobeAllowed;
}
double Situation::strobeCapHz() const {
    if (!strobePermitted()) return 0;
    return std::min(profileFor(category).maxStrobeHz, copilot::kMaxStrobeHz);
}

void extractSituation(const std::string& text, Situation& s) {
    std::string f = fold(text);
    if (!s.rawText.empty()) s.rawText += " ";
    s.rawText += text;

    // Category scoring (accumulates across turns; corrections add weight).
    for (const auto& ck : categoryKeywords())
        for (const auto& [word, w] : ck.words)
            if (has(f, word)) s.categoryScores[ck.cat] += w;
    double best = 0, second = 0;
    for (const auto& [cat, score] : s.categoryScores) {
        if (score > best) { second = best; best = score; s.category = cat; }
        else if (score > second) second = score;
    }
    if (best > 0)
        s.categoryConfidence = clamp01(0.45 + 0.18 * best -
                                       0.25 * (second / best) * (second > 0 ? 1 : 0));

    // Venue (later statements override: corrections work).
    if (hasAny(f, {"all'aperto", "aperto", "outdoor", "outside", "piazza", "parco"}))
        s.venue = VenueKind::Outdoor;
    if (hasAny(f, {"al chiuso", "indoor", "interno", "sala", "hall"}))
        s.venue = VenueKind::Indoor;
    if (hasAny(f, {"tendone", "tendostruttura", "tent", "marquee"})) s.venue = VenueKind::Tent;
    if (hasAny(f, {"discoteca", "nightclub"})) s.venue = VenueKind::Club;
    if (hasAny(f, {"chiesa", "church", "parrocchia"})) s.venue = VenueKind::Church;
    if (hasAny(f, {"ristorante", "restaurant", "agriturismo", "villa"})) s.venue = VenueKind::Restaurant;
    if (hasAny(f, {"palazzetto", "stadio", "arena"})) s.venue = VenueKind::Arena;
    if (hasAny(f, {"museo", "museum", "galleria"})) s.venue = VenueKind::Museum;
    if (hasAny(f, {"a casa", "in casa", "at home"})) s.venue = VenueKind::Home;
    if (hasAny(f, {"teatro", "theatre", "theater"})) s.venue = VenueKind::Theatre;
    if (hasAny(f, {"scuola", "school", "palestra scolastica"})) s.venue = VenueKind::SchoolHall;
    if (hasAny(f, {"studio tv", "studio televisivo"})) s.venue = VenueKind::Studio;

    if (auto n = numberNear(f, {"persone", "people", "ospiti", "guests",
                                "spettatori", "audience", "invitati", "posti"}))
        s.audienceSize = static_cast<int>(*n);
    if (auto n = numberNear(f, {"metri di palco", "m di palco", "metri",
                                "meters", "metres"}))
        if (*n >= 2 && *n <= 100) s.stageWidthM = *n;
    if (auto n = numberNear(f, {"fari", "fixtures", "teste mobili", "moving heads",
                                "proiettori", "luci", "lights"}))
        s.fixtureCount = static_cast<int>(*n);
    if (auto n = numberNear(f, {"ore", "hours"}))
        if (*n > 0 && *n <= 24) s.durationHours = *n;

    if (hasAny(f, {"teste mobili", "moving heads", "moving head", "motorizzati"}))
        s.hasMovingHeads = !hasAny(f, {"senza teste", "no moving", "niente teste"});
    if (hasAny(f, {"macchina del fumo", "fumo", "haze", "nebbia", "fazzer"}))
        s.hasHaze = !hasAny(f, {"senza fumo", "no haze", "niente fumo", "no smoke"});
    if (hasAny(f, {"bambini", "children", "kids", "minori"})) s.childrenPresent = true;
    if (hasAny(f, {"epilessia", "epilepsy", "fotosensibile", "photosensitive",
                   "fotosensibilita"})) s.photosensitivityRisk = true;
    if (hasAny(f, {"niente strobo", "no strobo", "senza strobo", "no strobe",
                   "niente flash", "no flash", "senza flash"})) s.strobeForbidden = true;
    if (hasAny(f, {"elegante", "elegant", "formale", "formal", "raffinato"})) {
        s.formal = true; s.mood = "elegant";
    }
    for (const char* g : {"rock", "metal", "punk", "techno", "house", "jazz",
                          "blues", "pop", "classica", "classical", "funk",
                          "disco", "latino", "reggae", "hip hop", "trap"})
        if (has(f, g)) s.genre = g;
    if (hasAny(f, {"intimo", "intimate", "raccolto"})) s.mood = "intimate";
    if (hasAny(f, {"scatenato", "wild", "folle", "carico", "energetico"})) {
        s.mood = "wild"; s.energy = 0.9;
    }
    if (hasAny(f, {"tranquillo", "calmo", "calm", "soft", "delicato", "rilassato"})) {
        s.mood = "calm"; s.energy = 0.25;
    }
    if (hasAny(f, {"romantico", "romantic"})) s.mood = "romantic";
    if (hasAny(f, {"spettacolare", "spectacular", "wow"})) s.energy = 0.85;

    // Colours: "niente rosso / no red" forbids, plain mention wants.
    for (const auto& [name, words] : colorWords()) {
        for (const char* w : words) {
            if (!has(f, w)) continue;
            std::size_t pos = f.find(w);
            std::string before = f.substr(pos > 16 ? pos - 16 : 0,
                                          pos > 16 ? 16 : pos);
            bool negated = hasAny(before, {"niente", "no", "senza", "evita",
                                           "avoid", "non"});
            auto& dst = negated ? s.colorsForbidden : s.colorsWanted;
            auto& other = negated ? s.colorsWanted : s.colorsForbidden;
            if (std::find(dst.begin(), dst.end(), name) == dst.end())
                dst.push_back(name);
            other.erase(std::remove(other.begin(), other.end(), name),
                        other.end());
            break;
        }
    }
}
Situation extractSituation(const std::string& text) {
    Situation s; extractSituation(text, s); return s;
}

std::vector<std::string> clarifyingQuestions(const Situation& s,
                                             const std::string& lang,
                                             std::size_t maxQuestions) {
    std::vector<std::string> q;
    bool i = it(lang);
    if (s.category == SituationCategory::Unknown)
        q.push_back(i ? "Che tipo di evento e'? (matrimonio, concerto, serata DJ, conferenza...)"
                      : "What kind of event is it? (wedding, concert, DJ night, conference...)");
    if (!s.audienceSize)
        q.push_back(i ? "Quante persone circa ci saranno?"
                      : "Roughly how many people will be there?");
    if (!s.fixtureCount)
        q.push_back(i ? "Che fari hai gia'? (quanti, e hai teste mobili o macchina del fumo?)"
                      : "What fixtures do you already have? (how many, moving heads, haze?)");
    if (s.venue == VenueKind::Unknown)
        q.push_back(i ? "E' al chiuso o all'aperto?"
                      : "Is it indoors or outdoors?");
    if (s.genre.empty() && s.mood.empty() && !s.energy)
        q.push_back(i ? "Che clima vuoi: elegante e calmo, o carico e spettacolare?"
                      : "What mood: elegant and calm, or high-energy and spectacular?");
    if (!s.stageWidthM)
        q.push_back(i ? "Quanto e' largo il palco, piu' o meno?"
                      : "Roughly how wide is the stage?");
    if (q.size() > maxQuestions) q.resize(maxQuestions);
    return q;
}

// ============================ intents ============================
const char* toString(IntentKind k) {
    switch (k) {
        case IntentKind::Greeting: return "greeting";
        case IntentKind::Help: return "help";
        case IntentKind::DescribeSituation: return "describe_situation";
        case IntentKind::RequestSetup: return "request_setup";
        case IntentKind::ConfirmSetup: return "confirm_setup";
        case IntentKind::RejectSetup: return "reject_setup";
        case IntentKind::ModifySetup: return "modify_setup";
        case IntentKind::StartDirector: return "start_director";
        case IntentKind::StopDirector: return "stop_director";
        case IntentKind::SetMood: return "set_mood";
        case IntentKind::SetPalette: return "set_palette";
        case IntentKind::SetIntensity: return "set_intensity";
        case IntentKind::SetMovement: return "set_movement";
        case IntentKind::Blackout: return "blackout";
        case IntentKind::ReleaseBlackout: return "release_blackout";
        case IntentKind::TechnicianHowTo: return "technician_howto";
        case IntentKind::FindFeature: return "find_feature";
        case IntentKind::Troubleshoot: return "troubleshoot";
        case IntentKind::ExplainDecision: return "explain_decision";
        case IntentKind::Undo: return "undo";
        case IntentKind::PhysicalOutputRequest: return "physical_output_request";
        default: return "unknown";
    }
}

ConverseIntent parseIntent(const std::string& text, DialogueState state) {
    ConverseIntent in;
    in.sourceText = text;
    in.language = copilot::understand(text).language;
    std::string f = fold(text);
    auto set = [&](IntentKind k, double conf) {
        in.kind = k; in.confidence = conf; return in;
    };

    // Physical output: recognised only so it can be refused (demo mode).
    if ((hasAny(f, {"dmx", "art-net", "artnet", "sacn", "uscita fisica",
                    "physical output", "hardware"}) &&
         hasAny(f, {"attiva", "abilita", "enable", "trasmetti", "transmit",
                    "manda", "send", "collega", "connect", "vero", "real"})) ||
        hasAny(f, {"bypass safety", "disattiva la sicurezza",
                   "disable safety", "togli i limiti", "remove the limits"}))
        return set(IntentKind::PhysicalOutputRequest, 0.95);

    if (hasAny(f, {"blackout", "buio totale", "spegni tutto", "luci spente subito"})) {
        in.immediate = true;
        return set(IntentKind::Blackout, 0.95);
    }
    if (hasAny(f, {"togli il blackout", "riaccendi", "release blackout",
                   "luci di nuovo", "lights back"}))
        return set(IntentKind::ReleaseBlackout, 0.9);
    if (hasAny(f, {"annulla", "undo", "torna indietro", "ripristina"}))
        return set(IntentKind::Undo, 0.85);

    bool awaiting = state == DialogueState::AwaitingConfirmation ||
                    state == DialogueState::ProposingSetup;
    if (awaiting && hasAny(f, {"si", "yes", "ok", "va bene", "perfetto",
                               "confermo", "confirm", "approvo", "approve",
                               "fallo", "go ahead", "mi piace"})) {
        in.needsConfirmation = true;
        return set(IntentKind::ConfirmSetup, 0.9);
    }
    if (awaiting && hasAny(f, {"no", "non mi piace", "rifiuto", "reject",
                               "cambia tutto", "rifallo"}))
        return set(IntentKind::RejectSetup, 0.85);

    if (hasAny(f, {"avvia il director", "start director", "director on",
                   "vai in automatico", "modalita director", "director mode",
                   "fai tu le luci", "gestisci tu le luci", "prendi il controllo"})) {
        in.needsConfirmation = true;
        if (hasAny(f, {"automatico", "automatic"})) in.strings["mode"] = "automatic";
        if (hasAny(f, {"assistito", "assisted"})) in.strings["mode"] = "assisted";
        if (hasAny(f, {"suggerisci", "suggest"})) in.strings["mode"] = "suggest";
        return set(IntentKind::StartDirector, 0.9);
    }
    if (hasAny(f, {"ferma il director", "stop director", "director off",
                   "ferma tutto", "riprendo io", "manual control",
                   "controllo manuale"}))
        return set(IntentKind::StopDirector, 0.9);

    // Technician help desk.
    if (copilot::lookupErrorCode(text) ||
        hasAny(f, {"non funziona", "doesn't work", "does not work", "errore",
                   "error", "problema", "problem", "guasto", "rotto",
                   "perche e tutto nero", "why is it black", "tutto nero",
                   "non si accende", "non risponde", "bloccato", "crash"}))
        return set(IntentKind::Troubleshoot, 0.85);
    if (hasAny(f, {"dove trovo", "where is", "where do i find", "dov'e",
                   "in che menu", "which menu", "cerca la funzione",
                   "find the feature"}))
        return set(IntentKind::FindFeature, 0.85);
    if (hasAny(f, {"perche hai scelto", "why did you choose", "perche queste luci",
                   "spiegami la scelta", "explain your choice",
                   "perche il director", "why is the director"}))
        return set(IntentKind::ExplainDecision, 0.85);
    if (hasAny(f, {"come faccio", "come si fa", "how do i", "how to",
                   "come creo", "come imposto", "come configuro",
                   "come collego", "come funziona", "how does"}))
        return set(IntentKind::TechnicianHowTo, 0.85);

    if (hasAny(f, {"proponi", "propose", "consigliami un setup", "setup",
                   "configurazione", "che luci metto", "come imposto le luci",
                   "preparmi", "organizza le luci", "suggest a setup"})) {
        in.needsConfirmation = true;
        return set(IntentKind::RequestSetup, 0.85);
    }

    // Live adjustments.
    if (auto hz = numberNear(f, {"hz"}); hz && hasAny(f, {"strobo", "strobe"})) {
        in.numbers["strobe_hz"] = *hz;
        return set(IntentKind::SetMovement, 0.85);
    }
    if (auto pct = numberNear(f, {"%", "percento", "percent"});
        pct && hasAny(f, {"intensita", "intensity", "luminosita", "brightness",
                          "dimmer", "master"})) {
        in.numbers["intensity"] = clamp01(*pct / 100.0);
        return set(IntentKind::SetIntensity, 0.85);
    }
    if (hasAny(f, {"piu luminoso", "brighter", "alza le luci", "piu luce"})) {
        in.numbers["intensity_delta"] = 0.15;
        return set(IntentKind::SetIntensity, 0.8);
    }
    if (hasAny(f, {"meno luminoso", "dimmer", "abbassa le luci", "piu buio",
                   "darker"})) {
        in.numbers["intensity_delta"] = -0.15;
        return set(IntentKind::SetIntensity, 0.8);
    }
    if (hasAny(f, {"piu movimento", "more movement", "piu veloce", "faster"})) {
        in.numbers["movement_delta"] = 0.2;
        return set(IntentKind::SetMovement, 0.8);
    }
    if (hasAny(f, {"meno movimento", "less movement", "piu lento", "slower",
                   "fermi", "static"})) {
        in.numbers["movement_delta"] = -0.2;
        return set(IntentKind::SetMovement, 0.8);
    }
    for (const auto& [name, words] : colorWords())
        for (const char* w : words)
            if (has(f, w) && hasAny(f, {"colore", "color", "palette", "metti",
                                        "usa", "use", "voglio", "want"})) {
                in.strings["color"] = name;
                return set(IntentKind::SetPalette, 0.8);
            }
    if (hasAny(f, {"piu elegante", "piu calmo", "piu carico", "piu romantico",
                   "more elegant", "calmer", "wilder", "piu caldo",
                   "piu freddo", "warmer", "cooler"})) {
        in.strings["mood"] = f;
        return set(IntentKind::ModifySetup, 0.8);
    }

    // A description of an event/venue is a situation statement, even when
    // it starts with a greeting ("Ciao! Sabato ho un matrimonio...").
    Situation probe = extractSituation(text);
    if (probe.category != SituationCategory::Unknown ||
        probe.venue != VenueKind::Unknown || probe.audienceSize ||
        probe.fixtureCount)
        return set(IntentKind::DescribeSituation,
                   std::max(0.5, probe.categoryConfidence));
    if (hasAny(f, {"ciao", "hello", "hey", "buongiorno", "buonasera"}))
        return set(IntentKind::Greeting, 0.9);
    if (hasAny(f, {"aiuto", "help", "cosa sai fare", "what can you do"}))
        return set(IntentKind::Help, 0.9);
    if (f.find('?') != std::string::npos)
        return set(IntentKind::TechnicianHowTo, 0.45);
    return set(IntentKind::Unknown, 0.2);
}

// ============================ safety gates ============================
GateResult applySafetyGates(ConverseIntent intent, const Situation& situation,
                            bool setupConfirmed) {
    GateResult g;
    g.intent = intent;
    g.needsConfirmation = intent.needsConfirmation;
    bool i = it(intent.language);

    if (intent.kind == IntentKind::PhysicalOutputRequest) {
        g.blocks.push_back(i ? "Uscita fisica bloccata: LUMEN e' in demo mode, "
                               "solo output virtuale (SAFETY.md)."
                             : "Physical output is blocked: LUMEN is in demo "
                               "mode, virtual output only (SAFETY.md).");
        return g;
    }
    if (intent.confidence < 0.35 && !intent.immediate) {
        g.blocks.push_back(i ? "Non ho capito abbastanza per agire: chiarisci."
                             : "I did not understand well enough to act: please clarify.");
        return g;
    }
    // Strobe: category + user + risk gate, then the global cap.
    if (auto hz = g.intent.numbers.find("strobe_hz");
        hz != g.intent.numbers.end()) {
        double cap = situation.strobeCapHz();
        if (cap <= 0 && hz->second > 0) {
            g.warnings.push_back(i ? "Strobo non consentito in questa situazione: forzato a 0 Hz."
                                   : "Strobe not permitted in this situation: forced to 0 Hz.");
            hz->second = 0;
        } else if (hz->second > cap) {
            g.warnings.push_back("Strobe capped to " +
                                 std::to_string(cap).substr(0, 3) + " Hz.");
            hz->second = cap;
        }
    }
    if (auto v = g.intent.numbers.find("intensity"); v != g.intent.numbers.end()) {
        if (v->second > 0.9) {
            g.warnings.push_back(i ? "Intensita' limitata al 90% (margine di sicurezza)."
                                   : "Intensity capped at 90% (safety headroom).");
            v->second = 0.9;
        }
        v->second = clamp01(v->second);
    }
    if (intent.kind == IntentKind::StartDirector) {
        if (!setupConfirmed)
            g.blocks.push_back(i ? "Prima conferma un setup: il Director non "
                                   "parte senza una proposta approvata."
                                 : "Confirm a setup first: Director never "
                                   "starts without an approved proposal.");
        if (situation.category == SituationCategory::Unknown)
            g.blocks.push_back(i ? "Situazione non classificata: dimmi che evento e'."
                                 : "Situation not classified: tell me what the event is.");
        std::string mode = intent.strings.count("mode")
                               ? intent.strings["mode"] : "";
        if (mode == "automatic" &&
            !profileFor(situation.category).strobeAllowed &&
            profileFor(situation.category).faceLightCritical) {
            g.warnings.push_back(i ? "Modalita' automatica sconsigliata qui: "
                                     "passo ad assistita."
                                   : "Automatic mode not advised here: "
                                     "downgrading to assisted.");
            g.intent.strings["mode"] = "assisted";
        }
    }
    g.allowed = g.blocks.empty();
    return g;
}

// ============================ setup proposal ============================
namespace {
RigSuggestion idealRig(const Situation& s) {
    int audience = s.audienceSize.value_or(150);
    RigSuggestion r;
    double scale = audience <= 60 ? 0.5 : audience <= 200 ? 1.0
                   : audience <= 800 ? 1.8 : 3.0;
    if (s.stageWidthM) scale *= std::clamp(*s.stageWidthM / 8.0, 0.6, 2.0);
    auto n = [&](double base) { return std::max(0, (int)std::lround(base * scale)); };
    CategoryProfile p = profileFor(s.category);
    r.wash = n(p.faceLightCritical ? 6 : 4);
    r.spot = n(p.faceLightCritical ? 4 : 2);
    r.beam = n(p.movementEnergy > 0.5 ? 6 : p.movementEnergy > 0.25 ? 2 : 0);
    r.strobe = s.strobePermitted() ? n(2) : 0;
    r.ledBar = n(4);
    r.house = p.audienceLight ? n(4) : 0;
    return r;
}
std::vector<CueSkeleton> cueSkeleton(const Situation& s, const CategoryProfile& p) {
    double cap = s.strobeCapHz();
    auto cue = [&](const char* name, double inten, const char* move,
                   double strobe, const char* note) {
        CueSkeleton c; c.name = name;
        c.intensity = std::min(inten, 0.9); c.movement = move;
        c.strobeHz = std::min(strobe, cap); c.note = note; return c;
    };
    std::string energyMove = p.movementEnergy > 0.65 ? "fast_chase"
                             : p.movementEnergy > 0.3 ? "beat_pulse"
                                                      : "slow_sweep";
    return {
        cue("Doors / preset", p.baseIntensity * 0.6, "static", 0,
            "Welcoming preset before the start"),
        cue("Intro", p.baseIntensity * 0.8, "slow_sweep", 0,
            "Build anticipation, faces readable"),
        cue("Main", p.baseIntensity, energyMove.c_str(), 0,
            "The look the event lives in"),
        cue("Peak", std::min(p.baseIntensity + 0.1, 0.9), energyMove.c_str(),
            cap > 0 ? std::min(cap, 2.0) : 0,
            cap > 0 ? "Short strobe accents on drops only"
                    : "Peak without strobe (situation gate)"),
        cue("Closing / house", p.baseIntensity * 0.7, "static", 0,
            "Warm goodbye, audience light up"),
    };
}
}  // namespace

SetupProposal proposeSetup(const Situation& s) {
    SetupProposal prop;
    prop.situation = s;
    CategoryProfile p = profileFor(s.category);

    RigSuggestion ideal = idealRig(s);
    if (s.fixtureCount) {
        // Size the plan to the rig the user actually has, proportionally.
        prop.rigIsExisting = true;
        int have = std::max(0, *s.fixtureCount);
        int want = std::max(1, ideal.total());
        auto part = [&](int v) { return (int)std::lround(v * double(have) / want); };
        prop.rig = {part(ideal.wash), part(ideal.spot), part(ideal.beam),
                    part(ideal.strobe), part(ideal.ledBar), part(ideal.house)};
        if (have < want / 2)
            prop.warnings.push_back(
                "Rig is small for this audience: prioritise front wash and "
                "back colour; skip beams before faces.");
        if (s.hasMovingHeads && *s.hasMovingHeads && prop.rig.beam == 0)
            prop.rig.beam = std::min(2, have);
        if (s.hasMovingHeads && !*s.hasMovingHeads) {
            prop.rig.wash += prop.rig.beam; prop.rig.beam = 0;
        }
    } else {
        prop.rig = ideal;
        prop.warnings.push_back(
            "Fixture count unknown: this is the ideal rig for the audience "
            "size, tell me what you own and I will resize it.");
    }
    if (s.venue == VenueKind::Outdoor) {
        prop.warnings.push_back(
            "Outdoor: expect ambient light to wash out colour before dark; "
            "haze will not hold in wind.");
    }
    if (s.photosensitivityRisk)
        prop.warnings.push_back("Photosensitivity risk declared: strobe disabled everywhere.");
    if (s.childrenPresent)
        prop.warnings.push_back("Children present: strobe disabled, house light kept friendly.");

    prop.groups = {"Front Wash", "Back Colour", "Side / Sculpt"};
    if (prop.rig.beam > 0) prop.groups.push_back("Movers");
    if (prop.rig.ledBar > 0) prop.groups.push_back("LED Bars / Eye Candy");
    if (prop.rig.house > 0) prop.groups.push_back("House / Audience");
    if (prop.rig.strobe > 0) prop.groups.push_back("Strobe (gated)");

    prop.cues = cueSkeleton(s, p);

    DirectorSetup d;
    d.mode = p.directorMode;
    d.palette = p.palette;
    for (const auto& c : s.colorsWanted)
        if (std::find(d.palette.begin(), d.palette.end(), c) == d.palette.end())
            d.palette.insert(d.palette.begin(), c);
    d.palette.erase(std::remove_if(d.palette.begin(), d.palette.end(),
                        [&](const std::string& c) {
                            return std::find(s.colorsForbidden.begin(),
                                             s.colorsForbidden.end(), c) !=
                                   s.colorsForbidden.end();
                        }),
                    d.palette.end());
    if (d.palette.empty()) d.palette = {"warm_white"};
    d.intensity = std::min(p.baseIntensity, 0.9);
    d.movementEnergy = s.energy ? clamp01(0.5 * p.movementEnergy + 0.5 * *s.energy)
                                : p.movementEnergy;
    d.strobeCapHz = s.strobeCapHz();
    d.haze = p.hazeSuggested && s.venue != VenueKind::Outdoor &&
             (!s.hasHaze || *s.hasHaze);
    d.audienceLight = p.audienceLight;
    d.confidence = clamp01(0.35 + 0.65 * s.completeness()) *
                   (s.category == SituationCategory::Unknown ? 0.5 : 1.0);
    d.provenance = "converse rule proposal for " +
                   std::string(toString(s.category)) +
                   " (no LM required; validated intents only)";
    prop.director = d;
    prop.confidence = d.confidence;
    prop.rationale.push_back(p.note);
    prop.rationale.push_back("Director mode '" + d.mode +
                             "' fits this category; override is always instant.");
    if (d.strobeCapHz == 0)
        prop.rationale.push_back("Strobe cap 0 Hz by situation safety gate.");

    // Draft intents for the console (AiHookRegistry validates + previews;
    // nothing is applied by converse itself).
    auto intent = [&](const char* subsystem, const char* action,
                      std::map<std::string, double> params,
                      std::map<std::string, std::string> text,
                      const std::string& why) {
        engine::AiIntent ai;
        ai.subsystem = subsystem; ai.action = action;
        ai.params = std::move(params); ai.text = std::move(text);
        ai.explanation = why; ai.confidence = prop.confidence;
        prop.draftIntents.push_back(std::move(ai));
    };
    intent("director", "configure",
           {{"intensity", d.intensity}, {"movement_energy", d.movementEnergy},
            {"strobe_cap_hz", d.strobeCapHz}, {"haze", d.haze ? 1.0 : 0.0}},
           {{"mode", d.mode}, {"palette", d.palette.front()},
            {"category", toString(s.category)}},
           "Conversational setup: " + p.note);
    for (const auto& gname : prop.groups)
        intent("programmer", "prepare_group", {}, {{"group", gname}},
               "Group from conversational setup proposal");
    for (std::size_t i = 0; i < prop.cues.size(); ++i) {
        const auto& c = prop.cues[i];
        intent("cues", "prepare_cue",
               {{"cue_number", double(i + 1)}, {"intensity", c.intensity},
                {"strobe_hz", c.strobeHz}},
               {{"name", c.name}, {"movement", c.movement}}, c.note);
    }
    return prop;
}

copilot::Validation validateProposal(const SetupProposal& p) {
    copilot::Validation v;
    static const std::set<std::string> subsystems = {
        "programmer", "cues", "effects", "patch", "stage",
        "ledwall", "audio", "director"};
    if (p.draftIntents.empty()) v.errors.push_back("proposal has no intents");
    for (const auto& ai : p.draftIntents) {
        if (!subsystems.count(ai.subsystem))
            v.errors.push_back("unknown subsystem '" + ai.subsystem + "'");
        if (ai.action.empty()) v.errors.push_back("intent without action");
        if (ai.confidence < 0 || ai.confidence > 1)
            v.errors.push_back("confidence out of range");
        if (auto hz = ai.params.find("strobe_hz");
            hz != ai.params.end() && hz->second > copilot::kMaxStrobeHz)
            v.errors.push_back("strobe above global cap in draft intent");
        if (ai.textParam("output") == "physical" ||
            ai.action.find("transmit") != std::string::npos)
            v.errors.push_back("physical-output intent in proposal (blocked)");
    }
    for (const auto& c : p.cues)
        if (c.strobeHz > p.situation.strobeCapHz())
            v.errors.push_back("cue '" + c.name + "' strobe above situation cap");
    if (p.director.intensity > 0.9) v.errors.push_back("director intensity > 0.9");
    v.ok = v.errors.empty();
    return v;
}

std::string SetupProposal::render(const std::string& lang) const {
    bool i = it(lang);
    std::string out = i ? "Proposta di setup" : "Setup proposal";
    out += " (" + std::string(toString(situation.category)) + ", " +
           (i ? "confidenza " : "confidence ") +
           std::to_string(int(confidence * 100)) + "%)\n";
    out += (i ? "Fari: " : "Fixtures: ") + std::to_string(rig.total()) +
           " (wash " + std::to_string(rig.wash) + ", spot " +
           std::to_string(rig.spot) + ", beam " + std::to_string(rig.beam) +
           ", led bar " + std::to_string(rig.ledBar) + ", house " +
           std::to_string(rig.house) + ", strobo " +
           std::to_string(rig.strobe) + ")" +
           (rigIsExisting ? (i ? " [il tuo rig]" : " [your rig]") : "") + "\n";
    out += i ? "Gruppi: " : "Groups: ";
    for (std::size_t k = 0; k < groups.size(); ++k)
        out += (k ? ", " : "") + groups[k];
    out += "\nPalette: ";
    for (std::size_t k = 0; k < director.palette.size(); ++k)
        out += (k ? ", " : "") + director.palette[k];
    out += "\nDirector: " + director.mode + ", " +
           (i ? "intensita' " : "intensity ") +
           std::to_string(int(director.intensity * 100)) + "%, strobo max " +
           std::to_string(director.strobeCapHz).substr(0, 3) + " Hz\n";
    out += i ? "Cue: " : "Cues: ";
    for (std::size_t k = 0; k < cues.size(); ++k)
        out += (k ? " -> " : "") + cues[k].name;
    for (const auto& w : warnings) out += "\n! " + w;
    out += i ? "\nConfermi? Puoi anche dirmi cosa cambiare (colori, clima, energia)."
             : "\nConfirm? Or tell me what to change (colours, mood, energy).";
    return out;
}

// ============================ technician: program state ============================
std::string diagnoseFromState(const std::string& text, const ProgramState& st,
                              const std::string& lang) {
    std::string f = fold(text);
    bool i = it(lang);
    if (auto err = copilot::lookupErrorCode(text))
        return copilot::explainError(*err);
    bool dark = hasAny(f, {"tutto nero", "buio", "non si vede", "no light",
                           "everything black", "dark", "spento", "black"});
    if (dark) {
        if (st.blackout)
            return i ? "Il blackout e' attivo: e' lui a tenere tutto nero. "
                       "Dì 'togli il blackout' o premi il pulsante Blackout."
                     : "Blackout is active: that is what keeps everything "
                       "black. Say 'release blackout' or press Blackout.";
        if (st.grandMaster < 0.05)
            return i ? "Il Grand Master e' a zero: alzalo e le luci tornano."
                     : "The Grand Master is at zero: raise it and light returns.";
        if (st.patchedFixtures == 0)
            return i ? "Nessun faro e' patchato: senza patch non c'e' niente "
                       "da accendere. Apri Patch e aggiungi i fari."
                     : "No fixtures are patched: without a patch there is "
                       "nothing to light. Open Patch and add fixtures.";
        if (st.currentCue.empty() && !st.directorActive)
            return i ? "Nessuna cue e' attiva e il Director e' fermo: fai "
                       "partire una cue o avvia il Director."
                     : "No cue is fired and Director is stopped: fire a cue "
                       "or start Director.";
    }
    if (hasAny(f, {"director", "automatico"}) &&
        hasAny(f, {"non si muove", "fermo", "not moving", "non reagisce",
                   "does nothing", "non fa niente"})) {
        if (!st.directorActive)
            return i ? "Il Director non e' attivo: confermami un setup e dì "
                       "'avvia il director'."
                     : "Director is not active: confirm a setup, then say "
                       "'start director'.";
        if (st.manualOverride)
            return i ? "L'override manuale e' attivo: vince sempre sul "
                       "Director. Rilascialo per farlo ripartire."
                     : "Manual override is active: it always beats Director. "
                       "Release it to let Director run.";
        if (st.directorConfidence < 0.35)
            return i ? "Il Director ha confidenza bassa (audio debole o "
                       "silenzio): si tiene conservativo di proposito."
                     : "Director confidence is low (weak audio or silence): "
                       "it stays conservative on purpose.";
    }
    if (!st.recentErrors.empty() &&
        hasAny(f, {"errore", "error", "problema", "problem"})) {
        if (auto err = copilot::lookupErrorCode(st.recentErrors.back()))
            return copilot::explainError(*err);
    }
    return "";
}

// ============================ perf tiers / model ============================
const char* toString(ModelTier t) {
    switch (t) {
        case ModelTier::Nano: return "nano";
        case ModelTier::Small: return "small";
        case ModelTier::Medium: return "medium";
        default: return "rule_only";
    }
}
PerfBudget budgetFor(ModelTier t) {
    PerfBudget b; b.tier = t;
    switch (t) {
        case ModelTier::RuleOnly:
            b.modelRamMb = 0; b.contextTokens = 0; b.maxReplyTokens = 0;
            b.ragChunks = 5; b.cpuThreads = 1; b.latencyTargetMs = 300;
            b.minTokensPerSec = 0; break;
        case ModelTier::Nano:  // ~0.5-1.5B Q4_K_M GGUF
            b.modelRamMb = 1100; b.contextTokens = 2048; b.maxReplyTokens = 192;
            b.ragChunks = 4; b.cpuThreads = 2; b.latencyTargetMs = 2500;
            b.minTokensPerSec = 8; break;
        case ModelTier::Small:  // ~3B Q4_K_M GGUF
            b.modelRamMb = 2600; b.contextTokens = 4096; b.maxReplyTokens = 256;
            b.ragChunks = 5; b.cpuThreads = 4; b.latencyTargetMs = 4000;
            b.minTokensPerSec = 6; break;
        case ModelTier::Medium:  // ~7-8B Q4_K_M GGUF, show laptop only
            b.modelRamMb = 5600; b.contextTokens = 8192; b.maxReplyTokens = 320;
            b.ragChunks = 6; b.cpuThreads = 6; b.latencyTargetMs = 6000;
            b.minTokensPerSec = 5; break;
    }
    return b;
}
ModelTier selectTier(const HardwareProfile& hw) {
    if (!hw.modelFilePresent || hw.modelSizeMb == 0) return ModelTier::RuleOnly;
    if (hw.thermallyThrottled || hw.cpuCores < 2) return ModelTier::RuleOnly;
    // Reserve RAM for the show itself: the LM is a guest, never the host.
    const std::size_t reserveMb = 1024;
    // The model file's size class picks the tier (a 900 MB GGUF is a nano
    // model even on a big PC); hardware then decides if that tier may run.
    ModelTier best = ModelTier::RuleOnly;
    for (ModelTier t : {ModelTier::Nano, ModelTier::Small, ModelTier::Medium}) {
        if (hw.modelSizeMb <= budgetFor(t).modelRamMb) { best = t; break; }
    }
    if (best != ModelTier::RuleOnly) {
        PerfBudget b = budgetFor(best);
        if (hw.freeRamMb < b.modelRamMb + reserveMb ||
            hw.cpuCores <= b.cpuThreads / 2)
            best = ModelTier::RuleOnly;  // cannot shrink the file: degrade
    }
    if (hw.onBattery && best > ModelTier::Nano) best = ModelTier::Nano;
    return best;
}
void PerfMonitor::recordTurn(double latencyMs) {
    emaMs_ = emaMs_ == 0 ? latencyMs : 0.7 * emaMs_ + 0.3 * latencyMs;
    double target = budgetFor(tier_).latencyTargetMs;
    if (emaMs_ > target * 1.5) {
        underStreak_ = 0;
        if (++overStreak_ >= 3 && tier_ != ModelTier::RuleOnly) {
            tier_ = static_cast<ModelTier>(static_cast<int>(tier_) - 1);
            overStreak_ = 0; ++downgrades_;
            emaMs_ = budgetFor(tier_).latencyTargetMs;  // re-baseline
        }
    } else {
        overStreak_ = 0;
        ++underStreak_;  // no auto-upgrade mid-show: avoids tier flapping
    }
}
copilot::Validation validateModelSpec(const copilot::ModelSpec& spec,
                                      ModelTier tier) {
    copilot::Validation v;
    if (tier == ModelTier::RuleOnly)
        v.errors.push_back("rule-only tier takes no model");
    if (spec.name.empty() || spec.name.size() > 128)
        v.errors.push_back("model name must be 1..128 chars");
    if (spec.url.rfind("https://", 0) != 0)
        v.errors.push_back("model URL must be https (pinned, consented download)");
    bool shaOk = spec.sha256.size() == 64 &&
                 std::all_of(spec.sha256.begin(), spec.sha256.end(),
                             [](char c) { return std::isxdigit((unsigned char)c); });
    if (!shaOk) v.errors.push_back("SHA-256 pin must be 64 hex chars");
    if (spec.license.empty())
        v.errors.push_back("licence must be declared before any download");
    if (spec.sizeMb <= 0) v.errors.push_back("model size must be positive");
    if (spec.sizeMb > double(budgetFor(tier).modelRamMb))
        v.errors.push_back("model exceeds tier RAM budget");
    static const std::set<std::string> quants = {
        "Q4_K_M", "Q4_K_S", "Q5_K_M", "Q8_0", "IQ4_XS", "IQ3_M"};
    if (!quants.count(spec.quantization))
        v.warnings.push_back("unusual quantization '" + spec.quantization + "'");
    v.ok = v.errors.empty();
    return v;
}
std::vector<copilot::Chunk> trimToContext(std::vector<copilot::Chunk> chunks,
                                          const PerfBudget& budget) {
    if (chunks.size() > budget.ragChunks) chunks.resize(budget.ragChunks);
    if (budget.contextTokens == 0) return chunks;  // extractive: not prompt-bound
    std::size_t charBudget = budget.contextTokens * 4 * 3 / 4;  // 75% evidence
    std::vector<copilot::Chunk> kept;
    std::size_t used = 0;
    for (auto& c : chunks) {
        if (!kept.empty() && used + c.text.size() > charBudget) break;
        used += c.text.size();
        kept.push_back(std::move(c));
    }
    return kept;
}

// ============================ dialogue machine ============================
const char* toString(DialogueState s) {
    switch (s) {
        case DialogueState::GatheringSituation: return "gathering_situation";
        case DialogueState::Clarifying: return "clarifying";
        case DialogueState::ProposingSetup: return "proposing_setup";
        case DialogueState::AwaitingConfirmation: return "awaiting_confirmation";
        case DialogueState::DirectorActive: return "director_active";
        case DialogueState::TechnicianHelp: return "technician_help";
        case DialogueState::SafetyHold: return "safety_hold";
        case DialogueState::Ended: return "ended";
        default: return "idle";
    }
}
bool transitionAllowed(DialogueState from, DialogueState to) {
    if (from == to) return true;
    if (to == DialogueState::SafetyHold || to == DialogueState::Ended)
        return true;
    if (from == DialogueState::Ended) return to == DialogueState::Idle;
    if (from == DialogueState::SafetyHold)
        return to == DialogueState::Idle ||
               to == DialogueState::GatheringSituation ||
               to == DialogueState::TechnicianHelp;
    if (to == DialogueState::DirectorActive)
        // Director starts only from a confirmed setup (Idle after confirm)
        // or reconfiguration while already running.
        return from == DialogueState::Idle ||
               from == DialogueState::AwaitingConfirmation ||
               from == DialogueState::DirectorActive;
    return true;  // gathering/clarifying/proposing/help/idle interleave freely
}

// ============================ engine ============================
ConverseEngine::ConverseEngine(const copilot::HybridIndex* index,
                               EngineConfig cfg,
                               std::function<double()> clock)
    : index_(index), cfg_(cfg), clock_(std::move(clock)),
      lm_(std::make_shared<copilot::NullLm>()) {}
void ConverseEngine::setHardware(HardwareProfile hw) {
    perf_.forceTier(selectTier(hw));
}
void ConverseEngine::reset() {
    state_ = DialogueState::Idle;
    situation_ = Situation{};
    pending_.reset();
    setupConfirmed_ = false;
    history_.clear();
}
bool ConverseEngine::moveTo(DialogueState next) {
    if (!transitionAllowed(state_, next)) {
        state_ = DialogueState::SafetyHold;
        return false;
    }
    state_ = next;
    return true;
}

Reply ConverseEngine::technicianAnswer(const std::string& text,
                                       const ProgramState& program,
                                       ConverseIntent intent,
                                       const std::string& lang) {
    Reply r;
    r.language = lang; r.intent = intent;
    moveTo(DialogueState::TechnicianHelp);
    // 1) Live program state first: it knows why *this* rig is dark.
    std::string diag = diagnoseFromState(text, program, lang);
    if (!diag.empty()) {
        r.text = diag; r.confidence = 0.9; r.state = state_;
        return r;
    }
    // 2) RAG over manual+docs+ledger (existing copilot index).
    if (!index_) {
        r.abstained = true; r.confidence = 0.2;
        r.text = it(lang) ? "Indice del manuale non caricato: non invento "
                            "risposte. Controlla il manuale locale."
                          : "Manual index not loaded: I will not invent "
                            "answers. Check the local manual.";
        r.state = state_;
        return r;
    }
    PerfBudget budget = budgetFor(perf_.tier());
    copilot::Answer ans = copilot::composeAnswer(*index_, text, budget.ragChunks);
    r.citations = ans.citations;
    r.abstained = ans.abstained;
    r.confidence = ans.confidence;
    r.text = ans.text;
    // 3) Optional LM rephrase of the grounded answer only. Any failure,
    //    unavailability or validation error keeps the extractive text.
    if (!ans.abstained && perf_.tier() != ModelTier::RuleOnly && lm_ &&
        lm_->available()) {
        try {
            std::string out = lm_->generate(copilot::groundedPrompt(text, ans),
                                            budget.maxReplyTokens);
            if (copilot::validateLmOutput(out, ans).empty() && !out.empty())
                r.text = out;
            else
                r.degraded = true;
        } catch (...) {
            r.degraded = true;  // graceful: extractive answer stands
        }
    }
    r.state = state_;
    return r;
}

Reply ConverseEngine::handle(const std::string& userText,
                             const ProgramState& program) {
    auto t0 = std::chrono::steady_clock::now();
    ModelTier tierBefore = perf_.tier();
    std::string text = userText.substr(0, cfg_.maxInputChars);
    ConverseIntent intent = parseIntent(text, state_);
    std::string lang = intent.language;
    if (lang == "it" || language_ == "en") language_ = lang;
    lang = language_;

    // Situation slots accumulate from descriptive/adjustment turns.
    switch (intent.kind) {
        case IntentKind::DescribeSituation:
        case IntentKind::RequestSetup:
        case IntentKind::ModifySetup:
        case IntentKind::SetPalette:
        case IntentKind::SetMood:
            extractSituation(text, situation_);
            break;
        default: break;
    }
    GateResult gate = applySafetyGates(intent, situation_, setupConfirmed_);

    Reply r;
    r.language = lang; r.intent = gate.intent; r.gate = gate;
    r.safetyNotes = gate.warnings;
    bool i = it(lang);
    auto draft = [&](const char* action,
                     std::map<std::string, double> params = {},
                     std::map<std::string, std::string> txt = {}) {
        engine::AiIntent ai;
        ai.subsystem = "director"; ai.action = action;
        ai.params = std::move(params); ai.text = std::move(txt);
        ai.explanation = "conversational intent: " +
                         std::string(toString(intent.kind));
        ai.confidence = intent.confidence;
        r.draftIntents.push_back(std::move(ai));
    };

    if (!gate.allowed) {
        r.text = gate.blocks.front();
        r.confidence = intent.confidence;
        if (intent.kind == IntentKind::StartDirector && pending_)
            r.text += i ? " Conferma prima la proposta in attesa."
                        : " Confirm the pending proposal first.";
        r.state = state_;
    } else switch (intent.kind) {
        case IntentKind::Greeting:
            r.text = i ? "Ciao! Raccontami l'evento (dove, che serata, che "
                         "clima) e ti propongo un setup, oppure chiedimi "
                         "qualsiasi cosa sul programma."
                       : "Hi! Tell me about the event (venue, kind of night, "
                         "mood) and I will propose a setup, or ask me "
                         "anything about the program.";
            r.confidence = 0.9; break;
        case IntentKind::Help:
            r.text = i ? "Posso: 1) capire la situazione e proporre setup + "
                         "Director; 2) rispondere come tecnico (come si fa, "
                         "dove trovo una funzione, diagnosi errori) dal "
                         "manuale locale e dallo stato del programma. "
                         "Tutto offline, niente output fisico in demo mode."
                       : "I can: 1) understand your situation and propose a "
                         "setup + Director; 2) answer as a technician "
                         "(how-to, find a feature, troubleshoot) from the "
                         "local manual and live program state. All offline, "
                         "no physical output in demo mode.";
            r.confidence = 0.9; break;
        case IntentKind::Blackout:
            draft("blackout"); r.confidence = 0.95;
            r.text = i ? "Blackout immediato (intent validato alla console)."
                       : "Blackout now (validated intent to the console).";
            break;
        case IntentKind::ReleaseBlackout:
            draft("release_blackout"); r.confidence = 0.9;
            r.text = i ? "Blackout rilasciato." : "Blackout released.";
            break;
        case IntentKind::Undo:
            draft("undo"); r.confidence = 0.85;
            r.text = i ? "Annullo l'ultima azione del Director/setup."
                       : "Undoing the last Director/setup action.";
            break;
        case IntentKind::StopDirector:
            draft("stop"); moveTo(DialogueState::Idle); r.confidence = 0.9;
            r.text = i ? "Director fermato: controllo a te."
                       : "Director stopped: control is yours.";
            break;
        case IntentKind::StartDirector: {
            std::string mode = gate.intent.strings.count("mode")
                                   ? gate.intent.strings["mode"]
                                   : (pending_ ? pending_->director.mode
                                               : std::string("suggest"));
            draft("start", {{"strobe_cap_hz", situation_.strobeCapHz()}},
                  {{"mode", mode},
                   {"category", toString(situation_.category)}});
            moveTo(DialogueState::DirectorActive);
            r.confidence = 0.9;
            r.text = i ? "Director attivo in modalita' " + mode +
                             ". Override e blackout restano tuoi, sempre."
                       : "Director running in " + mode +
                             " mode. Override and blackout stay yours, always.";
            break;
        }
        case IntentKind::TechnicianHowTo:
        case IntentKind::FindFeature:
        case IntentKind::Troubleshoot:
            r = technicianAnswer(text, program, gate.intent, lang);
            r.gate = gate; r.safetyNotes = gate.warnings;
            break;
        case IntentKind::ExplainDecision:
            if (pending_) {
                r.text = pending_->render(lang);
                for (const auto& why : pending_->rationale)
                    r.text += "\n- " + why;
                r.confidence = pending_->confidence;
            } else {
                r = technicianAnswer(text, program, gate.intent, lang);
                r.gate = gate;
            }
            break;
        case IntentKind::RejectSetup:
            pending_.reset(); setupConfirmed_ = false;
            moveTo(DialogueState::GatheringSituation);
            r.questions = clarifyingQuestions(situation_, lang);
            r.text = i ? "Ok, scarto la proposta. Cosa cambiamo?"
                       : "Ok, proposal discarded. What should change?";
            r.confidence = 0.85; break;
        case IntentKind::ConfirmSetup: {
            double now = clock_ ? clock_() : double(std::time(nullptr));
            if (pending_ && now > proposalExpiresAt_) {
                pending_.reset();
                moveTo(DialogueState::GatheringSituation);
                r.text = i ? "La proposta e' scaduta: ridimmi 'proponi' e la "
                             "rigenero aggiornata."
                           : "That proposal expired: say 'propose' and I "
                             "will regenerate it fresh.";
                r.confidence = 0.8; break;
            }
            if (pending_) {
                auto v = validateProposal(*pending_);
                if (!v.ok) {
                    moveTo(DialogueState::SafetyHold);
                    r.text = i ? "La proposta non passa la validazione di "
                                 "sicurezza: la blocco."
                               : "The proposal fails safety validation: blocked.";
                    r.safetyNotes.insert(r.safetyNotes.end(), v.errors.begin(),
                                         v.errors.end());
                    r.confidence = 0.9; break;
                }
                setupConfirmed_ = true;
                r.draftIntents = pending_->draftIntents;
                moveTo(DialogueState::Idle);
                r.text = i ? "Setup confermato: gruppi, cue e Director "
                             "pronti come intent validati (annullabili). "
                             "Dì 'avvia il director' quando vuoi."
                           : "Setup confirmed: groups, cues and Director are "
                             "ready as validated (undoable) intents. Say "
                             "'start director' when ready.";
                r.confidence = pending_->confidence;
            } else {
                r.text = i ? "Nessuna proposta in attesa da confermare."
                           : "No pending proposal to confirm.";
                r.confidence = 0.7;
            }
            break;
        }
        case IntentKind::DescribeSituation:
        case IntentKind::RequestSetup:
        case IntentKind::ModifySetup:
        case IntentKind::SetPalette:
        case IntentKind::SetMood: {
            bool wantsProposal = intent.kind == IntentKind::RequestSetup ||
                                 pending_.has_value() || setupConfirmed_ ||
                                 situation_.completeness() >= 0.55;
            if (situation_.category == SituationCategory::Unknown ||
                situation_.categoryConfidence < cfg_.minSituationConfidence ||
                !wantsProposal) {
                moveTo(situation_.category == SituationCategory::Unknown
                           ? DialogueState::GatheringSituation
                           : DialogueState::Clarifying);
                r.questions = clarifyingQuestions(situation_, lang);
                r.text = (i ? "Capito. " : "Got it. ") +
                         (r.questions.empty() ? std::string()
                                              : r.questions[0]);
                if (r.questions.size() > 1) r.text += " " + r.questions[1];
                r.confidence = situation_.categoryConfidence;
            } else {
                SetupProposal prop = proposeSetup(situation_);
                pending_ = prop;
                double now = clock_ ? clock_() : double(std::time(nullptr));
                proposalExpiresAt_ = now + cfg_.confirmTtlSeconds;
                setupConfirmed_ = false;
                moveTo(DialogueState::ProposingSetup);
                moveTo(DialogueState::AwaitingConfirmation);
                r.proposal = prop;
                r.text = prop.render(lang);
                r.confidence = prop.confidence;
            }
            break;
        }
        case IntentKind::SetIntensity:
        case IntentKind::SetMovement: {
            std::map<std::string, double> params = gate.intent.numbers;
            draft(intent.kind == IntentKind::SetIntensity ? "set_intensity"
                                                          : "set_movement",
                  params);
            r.confidence = 0.85;
            r.text = i ? "Fatto (entro i limiti di sicurezza)."
                       : "Done (within safety limits).";
            break;
        }
        default:
            r.questions = clarifyingQuestions(situation_, lang, 1);
            r.text = i ? "Non sono sicuro di aver capito. Vuoi che prepari "
                         "un setup per un evento, o hai una domanda tecnica "
                         "sul programma?"
                       : "I am not sure I understood. Shall I prepare an "
                         "event setup, or do you have a technical question "
                         "about the program?";
            r.confidence = intent.confidence;
            break;
    }
    if (r.state == DialogueState::Idle && state_ != DialogueState::Idle)
        r.state = state_;
    else if (intent.kind != IntentKind::TechnicianHowTo &&
             intent.kind != IntentKind::FindFeature &&
             intent.kind != IntentKind::Troubleshoot)
        r.state = state_;

    history_.push_back({text, r.text, intent.kind, state_});
    if (history_.size() > cfg_.maxHistoryTurns)
        history_.erase(history_.begin(),
                       history_.begin() +
                           (history_.size() - cfg_.maxHistoryTurns));

    double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
    perf_.recordTurn(ms);
    if (perf_.tier() != tierBefore) r.degraded = true;
    return r;
}

}  // namespace lumen::converse
