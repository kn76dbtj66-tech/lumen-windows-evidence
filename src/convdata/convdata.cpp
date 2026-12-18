// convdata.cpp — S31.13 (Vega). Synthetic dialogue + situation-QA generator.
// Deterministic (splitmix64), template-based IT/EN, taxonomy-compatible tags.
// No real conversations/dataset, no training, no output path. See README.md.
#include "lumen/convdata/convdata.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>

namespace lumen::convdata {
namespace {

// ---- deterministic RNG (platform-independent) ------------------------------
struct Rng {
  std::uint64_t s;
  explicit Rng(std::uint64_t seed) : s(seed ? seed : 0x9e3779b97f4a7c15ULL) {}
  std::uint64_t next() {  // splitmix64
    std::uint64_t z = (s += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
  }
  std::size_t below(std::size_t n) { return n ? std::size_t(next() % n) : 0; }
  int range(int lo, int hi) { return lo + int(below(std::size_t(hi - lo + 1))); }
  template <class T> const T& pick(const std::vector<T>& v) { return v[below(v.size())]; }
  bool chance(double p) { return (next() >> 11) < std::uint64_t(p * 9007199254740992.0); }
};

std::string fmt1(double v) { char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return b; }
std::string fmt2(double v) { char b[32]; std::snprintf(b, sizeof b, "%.2f", v); return b; }

// ---- vocabulary (S31.09 ids verbatim, non-deprecated) ----------------------
const std::vector<Term>& vocabImpl() {
  static const std::vector<Term> v = [] {
    std::vector<Term> out;
    auto add = [&](const char* axis, std::vector<std::string> rows) {
      for (auto& r : rows) {
        auto p1 = r.find('|'), p2 = r.find('|', p1 + 1);
        out.push_back(Term{axis, r.substr(0, p1), r.substr(p1 + 1, p2 - p1 - 1),
                           r.substr(p2 + 1)});
      }
    };
    add("event", {"concert|Concert|Concerto", "festival|Festival|Festival",
      "club-night|Club night|Serata in discoteca", "wedding|Wedding|Matrimonio",
      "corporate|Corporate event|Evento aziendale",
      "theatre-show|Theatre show|Spettacolo teatrale",
      "worship|Worship|Celebrazione", "sports|Sports event|Evento sportivo",
      "broadcast|Broadcast|Trasmissione TV", "private-party|Private party|Festa privata"});
    add("venue", {"arena|Arena|Arena", "stadium|Stadium|Stadio",
      "club|Club|Discoteca", "theatre|Theatre|Teatro", "outdoor|Outdoor|All'aperto",
      "ballroom|Ballroom|Sala da ballo", "house-of-worship|House of worship|Luogo di culto",
      "tv-studio|TV studio|Studio TV", "warehouse|Warehouse|Magazzino",
      "beach-club|Beach club|Stabilimento balneare"});
    add("genre", {"rock|Rock|Rock", "pop|Pop|Pop", "electronic|Electronic|Elettronica",
      "techno|Techno|Techno", "house|House|House", "hip-hop|Hip-hop|Hip-hop",
      "jazz|Jazz|Jazz", "classical|Classical|Classica", "metal|Metal|Metal",
      "latin|Latin|Latina", "folk|Folk|Folk", "ambient-music|Ambient music|Musica ambient"});
    add("section", {"intro|Intro|Introduzione", "verse|Verse|Strofa",
      "chorus|Chorus|Ritornello", "drop|Drop|Drop", "breakdown|Breakdown|Pausa",
      "build|Build|Crescita", "bridge|Bridge|Ponte", "solo|Solo|Assolo",
      "speech|Speech|Discorso", "encore|Encore|Bis", "outro|Outro|Chiusura"});
    add("energy", {"ambient|Ambient|Ambientale", "calm|Calm|Tranquillo",
      "groove|Groove|Groove", "driving|Driving|Spinto", "peak|Peak|Picco"});
    add("look", {"warm-wash|Warm wash|Lavaggio caldo", "cool-wash|Cool wash|Lavaggio freddo",
      "beam-show|Beam show|Fasci luminosi", "strobe-heavy|Strobe-heavy|Strobo intenso",
      "haze-heavy|Haze-heavy|Fumo denso", "silhouette|Silhouette|Controluce",
      "blinders|Blinders|Accecanti", "pixel-mapping|Pixel mapping|Pixel mapping",
      "minimal|Minimal|Minimalista", "saturated|Saturated|Saturo",
      "monochrome|Monochrome|Monocromatico", "blackout|Blackout|Buio totale"});
    return out;
  }();
  return v;
}

// ---- synthetic show profiles per event -------------------------------------
struct Profile {
  std::string event;
  std::vector<std::string> venues, genres, sections, looks;
  int eMin, eMax;
};
const std::vector<Profile>& profiles() {
  static const std::vector<Profile> p = {
    {"concert", {"arena", "theatre", "outdoor"}, {"rock", "pop", "folk", "metal", "jazz"},
     {"intro", "verse", "chorus", "bridge", "solo", "encore", "outro"},
     {"warm-wash", "cool-wash", "beam-show", "silhouette", "saturated", "blinders"}, 1, 4},
    {"festival", {"outdoor", "stadium", "beach-club"}, {"electronic", "pop", "rock", "latin", "hip-hop"},
     {"intro", "build", "drop", "chorus", "breakdown", "encore"},
     {"beam-show", "saturated", "pixel-mapping", "strobe-heavy", "haze-heavy", "blinders"}, 2, 4},
    {"club-night", {"club", "warehouse", "beach-club"}, {"techno", "house", "electronic", "hip-hop"},
     {"intro", "build", "drop", "breakdown", "outro"},
     {"beam-show", "strobe-heavy", "haze-heavy", "saturated", "monochrome", "pixel-mapping"}, 2, 4},
    {"wedding", {"ballroom", "outdoor", "beach-club"}, {"pop", "latin", "folk", "jazz"},
     {"intro", "verse", "chorus", "speech", "outro"},
     {"warm-wash", "minimal", "saturated", "cool-wash"}, 0, 3},
    {"corporate", {"ballroom", "tv-studio", "theatre"}, {"pop", "jazz", "ambient-music", "classical"},
     {"intro", "speech", "verse", "chorus", "outro"},
     {"warm-wash", "cool-wash", "minimal", "monochrome", "pixel-mapping"}, 0, 2},
    {"theatre-show", {"theatre", "arena"}, {"classical", "folk", "jazz", "ambient-music"},
     {"intro", "verse", "solo", "speech", "bridge", "outro"},
     {"warm-wash", "cool-wash", "silhouette", "minimal", "monochrome", "blackout"}, 0, 3},
    {"worship", {"house-of-worship", "theatre"}, {"folk", "classical", "ambient-music", "pop"},
     {"intro", "verse", "chorus", "speech", "outro"},
     {"warm-wash", "minimal", "cool-wash", "silhouette"}, 0, 2},
    {"sports", {"stadium", "arena", "outdoor"}, {"pop", "electronic", "rock", "hip-hop"},
     {"intro", "build", "chorus", "speech", "encore", "outro"},
     {"saturated", "beam-show", "pixel-mapping", "blinders", "cool-wash"}, 2, 4},
    {"broadcast", {"tv-studio", "theatre", "arena"}, {"pop", "jazz", "electronic", "latin"},
     {"intro", "verse", "chorus", "speech", "solo", "outro"},
     {"warm-wash", "cool-wash", "pixel-mapping", "saturated", "minimal"}, 1, 3},
    {"private-party", {"ballroom", "club", "beach-club", "outdoor"},
     {"pop", "latin", "house", "hip-hop", "electronic"},
     {"intro", "verse", "chorus", "build", "drop", "outro"},
     {"saturated", "beam-show", "warm-wash", "strobe-heavy", "pixel-mapping"}, 1, 4},
  };
  return p;
}

struct Palette { const char* hex; const char* en; const char* it; };
const std::vector<Palette>& palettes() {
  static const std::vector<Palette> p = {
    {"#ff9a3c", "amber", "ambra"}, {"#6366f1", "indigo", "indaco"},
    {"#22d3ee", "cyan", "ciano"}, {"#f43f5e", "rose", "rosa"},
    {"#a3e635", "lime", "lime"}, {"#facc15", "gold", "oro"},
    {"#e879f9", "magenta", "magenta"}, {"#f8fafc", "white", "bianco"},
    {"#fb7185", "coral", "corallo"}, {"#38bdf8", "sky blue", "azzurro"}};
  return p;
}
struct RoleInfo { const char* id; const char* en; const char* it; };
const std::vector<RoleInfo>& fixtureRoles() {
  static const std::vector<RoleInfo> r = {
    {"wash_movers", "wash movers", "wash motorizzati"},
    {"beam_movers", "beam movers", "beam motorizzati"},
    {"led_bars", "LED bars", "barre LED"}, {"strobes", "strobes", "strobo"},
    {"blinders", "blinders", "blinder"}, {"house", "house dimmers", "luci di sala"},
    {"pixel_panels", "pixel panels", "pannelli pixel"},
    {"spots", "profile spots", "sagomatori"}};
  return r;
}

bool sensitiveOf(const Situation& s) {
  return s.event == "wedding" || s.event == "worship" || s.section == "speech" ||
         s.genre == "classical";
}
bool incompatible(const Situation& s) {
  if (s.sensitive && (s.look == "strobe-heavy" || s.look == "haze-heavy" ||
                      s.look == "blinders" || s.look == "blackout")) return true;
  if ((s.look == "strobe-heavy" || s.look == "blinders") && s.energyOrdinal < 3) return true;
  if (s.look == "blackout" && s.section != "intro" && s.section != "outro" &&
      s.section != "breakdown") return true;
  if (s.section == "drop" && (s.genre == "classical" || s.genre == "jazz" ||
                              s.genre == "folk" || s.genre == "ambient-music")) return true;
  if (s.section == "speech" && s.energyOrdinal > 2) return true;
  return false;
}

int bpmFor(Rng& rng, const std::string& genre, int energy) {
  int lo = 90, hi = 128;
  if (genre == "techno") { lo = 124; hi = 140; }
  else if (genre == "house") { lo = 118; hi = 130; }
  else if (genre == "electronic") { lo = 112; hi = 140; }
  else if (genre == "hip-hop") { lo = 80; hi = 105; }
  else if (genre == "jazz" || genre == "folk") { lo = 72; hi = 120; }
  else if (genre == "classical" || genre == "ambient-music") { lo = 55; hi = 95; }
  else if (genre == "latin") { lo = 88; hi = 112; }
  else if (genre == "metal") { lo = 120; hi = 170; }
  else if (genre == "rock") { lo = 100; hi = 150; }
  int bpm = rng.range(lo, hi) + (energy - 2) * 3;
  return std::clamp(bpm, 50, 180);
}

Situation sampleSituation(Rng& rng) {
  const Profile& p = rng.pick(profiles());
  Situation s;
  s.event = p.event;
  s.venue = rng.pick(p.venues);
  s.genre = rng.pick(p.genres);
  s.section = rng.pick(p.sections);
  s.look = rng.pick(p.looks);
  s.energyOrdinal = rng.range(p.eMin, p.eMax);
  static const char* kEnergy[5] = {"ambient", "calm", "groove", "driving", "peak"};
  s.energy = kEnergy[s.energyOrdinal];
  s.sensitive = sensitiveOf(s);
  s.bpm = bpmFor(rng, s.genre, s.energyOrdinal);
  const Palette& pal = rng.pick(palettes());
  s.paletteHex = pal.hex; s.paletteName = pal.en;
  const RoleInfo& role = rng.pick(fixtureRoles());
  s.fixtureRole = role.id;
  s.fixtureCount = rng.range(2, 16);
  s.intensityPct = std::clamp(25 + s.energyOrdinal * 16 + rng.range(-8, 8), 5, 100);
  s.fadeSec = (s.section == "drop" || s.section == "chorus") ? rng.range(0, 15) / 10.0
              : rng.range(10, 60) / 10.0;
  s.strobeHz = (s.sensitive || s.look != "strobe-heavy") ? 0.0
               : rng.range(10, 30) / 10.0;  // 1.0..3.0, cap respected
  s.haze = s.sensitive ? 0.0 : (s.look == "haze-heavy" ? rng.range(50, 85) / 100.0
                                                         : rng.range(0, 45) / 100.0);
  return s;
}

// ---- template slots ---------------------------------------------------------
std::string paletteLabel(const Situation& s, Lang l) {
  for (auto& p : palettes()) if (s.paletteHex == p.hex) return l == Lang::It ? p.it : p.en;
  return s.paletteName;
}
std::string roleLabel(const Situation& s, Lang l) {
  for (auto& r : fixtureRoles()) if (s.fixtureRole == r.id) return l == Lang::It ? r.it : r.en;
  return s.fixtureRole;
}
std::string fill(std::string t, const Situation& s, Lang l) {
  auto rep = [&](const char* k, const std::string& v) {
    std::string key = std::string("{") + k + "}";
    for (std::size_t i; (i = t.find(key)) != std::string::npos;) t.replace(i, key.size(), v);
  };
  rep("event", label("event", s.event, l)); rep("venue", label("venue", s.venue, l));
  rep("genre", label("genre", s.genre, l)); rep("section", label("section", s.section, l));
  rep("energy", label("energy", s.energy, l)); rep("look", label("look", s.look, l));
  rep("bpm", std::to_string(s.bpm)); rep("palette", paletteLabel(s, l));
  rep("hex", s.paletteHex); rep("role", roleLabel(s, l));
  rep("count", std::to_string(s.fixtureCount));
  rep("intensity", std::to_string(s.intensityPct));
  rep("fade", fmt1(s.fadeSec)); rep("strobe", fmt1(s.strobeHz));
  rep("haze", std::to_string(int(std::lround(s.haze * 100))));
  return t;
}

const std::vector<std::string>& intents() {
  static const std::vector<std::string> v = {"propose_look", "adjust_energy",
    "explain_safety", "suggest_alternative", "confirm_preview", "explain_choice"};
  return v;
}

// Dialogue template banks. {slots} filled from the synthetic situation.
struct Banks { std::vector<std::string> open, propose, tweak, confirm, question, answer; };
const Banks& banks(Lang l) {
  static const Banks it = {
    {"Siamo in {section} per {event} ({genre}, {bpm} BPM): che look proponi?",
     "Fra poco arriva {section}, energia {energy}. Idee per le luci in {venue}?",
     "Per {event} voglio un momento {look}: come lo costruisci?",
     "Sezione {section}, {genre} a {bpm} BPM. Dammi una proposta sicura.",
     "Il pubblico è in {venue}: cosa facciamo in {section}?",
     "Prepara {section} per {event}, tono {energy}, senza esagerare.",
     "Che palette usi per {section}? Siamo su {genre}, {bpm} BPM.",
     "Vorrei più carattere in {section} ma restando leggibile: proposte?"},
    {"Propongo {look} in {palette} ({hex}): {count} {role} al {intensity}%, fade {fade} s. Te lo mostro in anteprima, applico solo se confermi.",
     "Andrei su {look}: base {palette}, {role} al {intensity}%, transizione di {fade} s agganciata ai {bpm} BPM. Anteprima pronta, reversibile.",
     "Look {look}, energia {energy}: {count} {role} al {intensity}% e accenti {palette}. Strobo {strobe} Hz, fumo {haze}%.",
     "Ti preparo {look} con dominante {palette} ({hex}); fade {fade} s così {section} respira. Nessuna uscita finché non approvi l'anteprima.",
     "Scelgo {look} perché segue {genre} senza coprire i volti: {role} al {intensity}%, palette {palette}.",
     "Proposta: {look}, {count} {role}, intensità {intensity}%, fade {fade} s. Se non ti piace torniamo indietro con un undo.",
     "Per {section} vedo bene {look} in {palette}: movimento lento sui {bpm} BPM, strobo {strobe} Hz entro il limite di sicurezza.",
     "Imposto {look} ({hex}) al {intensity}% con {role}; fumo {haze}% solo se il locale lo consente. Anteprima in 3D prima di applicare."},
    {"Bello, ma abbassa un filo l'intensità: voglio i volti leggibili.",
     "Ok, però niente strobo se il pubblico è vicino: alternative?",
     "Mi piace la palette {palette}; puoi rallentare il fade?",
     "E se l'energia sale a picco? Come reagisci senza strappare?",
     "Controlla la sicurezza: strobo e fumo sono entro i limiti?",
     "Prova una variante più minimal, poi confronto le anteprime."},
    {"Fatto in anteprima: intensità ridotta, volti leggibili, look {look} invariato. Confermi o annullo?",
     "Variante pronta senza strobo: stesso {look}, accenti {palette} più morbidi. È un intento reversibile, decidi tu.",
     "Fade allungato e {role} ammorbiditi: {section} resta {energy} ma più elegante. Applico?",
     "Se sale l'energia apro gradualmente i {role} fino al {intensity}% e tengo lo strobo sotto i 3 Hz; anteprima aggiornata.",
     "Verificato: strobo {strobe} Hz (limite 3 Hz), fumo {haze}%, nessun blackout in {section}. Tutto in anteprima, nessuna uscita reale.",
     "Variante minimal pronta accanto all'originale: confronti e scegli, io non applico niente da solo."},
    {"Perché {look} è adatto a {section} in un {event}?",
     "Lo strobo a {strobe} Hz è sicuro per il pubblico?",
     "Cosa cambia se {section} diventa un discorso parlato?",
     "Come reagisce il look se l'energia passa da {energy} a picco?",
     "Perché palette {palette} ({hex}) per {genre}?",
     "Che ruolo hanno i {count} {role} in questa situazione?",
     "Il fade di {fade} s è giusto per {section} a {bpm} BPM?",
     "Quale alternativa proponi se il fumo non è consentito in {venue}?",
     "Perché l'intensità è al {intensity}% e non al massimo?",
     "Quando useresti un blackout in un {event} come questo?"},
    {"Perché {section} chiede energia {energy}: {look} in {palette} sostiene {genre} senza rubare la scena, con {role} al {intensity}%.",
     "Sì entro i limiti: {strobe} Hz è sotto il tetto di 3 Hz e nelle situazioni sensibili lo strobo va a zero; resta comunque una proposta in anteprima.",
     "Con un discorso parlato spengo strobo e fumo, alzo la leggibilità dei volti e passo a un lavaggio caldo morbido: la sicurezza e la comprensione vengono prima dell'effetto.",
     "Apro gradualmente intensità e movimento seguendo i {bpm} BPM, senza salti: fade brevi ma strobo sempre sotto i 3 Hz e intento reversibile.",
     "La palette {palette} ({hex}) contrasta bene con {genre} e resta leggibile in {venue}; è una scelta estetica sintetica, da validare in anteprima.",
     "I {role} portano il look {look}: {count} unità al {intensity}% danno copertura uniforme senza punti caldi sul pubblico.",
     "Sì: {fade} s accompagna {section} senza inseguire ogni battuta a {bpm} BPM; se il brano accelera accorcio la transizione.",
     "Senza fumo sposto l'accento su palette {palette} e movimento dei {role}: i fasci si leggono meno, quindi compenso con contrasto e intensità controllata.",
     "Al {intensity}% resta margine per il picco e i volti non si bruciano: il massimo si riserva ai momenti chiave di {event}.",
     "Solo in transizioni brevi e mai durante parlato o momenti sensibili: in {section} con energia {energy} preferisco {look} controllato."}};
  static const Banks en = {
    {"We are at {section} for {event} ({genre}, {bpm} BPM): what look do you propose?",
     "{section} is coming, {energy} energy. Lighting ideas for {venue}?",
     "For {event} I want a {look} moment: how would you build it?",
     "Section {section}, {genre} at {bpm} BPM. Give me a safe proposal.",
     "The audience is in {venue}: what do we do for {section}?",
     "Prepare {section} for {event}, {energy} mood, without overdoing it.",
     "Which palette for {section}? We are on {genre}, {bpm} BPM.",
     "I want more character in {section} but keep faces readable: ideas?"},
    {"I propose {look} in {palette} ({hex}): {count} {role} at {intensity}%, {fade} s fade. Preview first, I apply only if you confirm.",
     "I would go {look}: {palette} base, {role} at {intensity}%, {fade} s transition locked to {bpm} BPM. Preview ready, fully undoable.",
     "{look} look, {energy} energy: {count} {role} at {intensity}% with {palette} accents. Strobe {strobe} Hz, haze {haze}%.",
     "Preparing {look} with a {palette} dominant ({hex}); {fade} s fade so {section} can breathe. No output until you approve the preview.",
     "Choosing {look} because it follows {genre} without hiding faces: {role} at {intensity}%, {palette} palette.",
     "Proposal: {look}, {count} {role}, {intensity}% intensity, {fade} s fade. If you dislike it we undo in one step.",
     "For {section} I see {look} in {palette}: slow movement on {bpm} BPM, strobe {strobe} Hz within the safety limit.",
     "Setting {look} ({hex}) at {intensity}% with {role}; haze {haze}% only if the venue allows it. 3D preview before applying."},
    {"Nice, but ease the intensity down: I want faces readable.",
     "OK, but no strobe if the audience is close: alternatives?",
     "I like the {palette} palette; can you slow the fade down?",
     "What if energy jumps to peak? How do you react without a jolt?",
     "Check safety: are strobe and haze within limits?",
     "Try a more minimal variant, then I will compare previews."},
    {"Done in preview: intensity lowered, faces readable, {look} unchanged. Confirm or cancel?",
     "No-strobe variant ready: same {look}, softer {palette} accents. It is a reversible intent, your call.",
     "Longer fade and softer {role}: {section} stays {energy} but classier. Apply?",
     "If energy rises I open the {role} gradually up to {intensity}% and keep strobe under 3 Hz; preview updated.",
     "Checked: strobe {strobe} Hz (3 Hz cap), haze {haze}%, no blackout during {section}. All preview, no real output.",
     "Minimal variant ready next to the original: compare and choose, I apply nothing on my own."},
    {"Why does {look} fit {section} at a {event}?",
     "Is strobe at {strobe} Hz safe for the audience?",
     "What changes if {section} becomes spoken word?",
     "How does the look react if energy goes from {energy} to peak?",
     "Why a {palette} palette ({hex}) for {genre}?",
     "What do the {count} {role} do in this situation?",
     "Is a {fade} s fade right for {section} at {bpm} BPM?",
     "What alternative if haze is not allowed in {venue}?",
     "Why {intensity}% intensity instead of full?",
     "When would you use a blackout at a {event} like this?"},
    {"Because {section} calls for {energy} energy: {look} in {palette} supports {genre} without stealing the scene, {role} at {intensity}%.",
     "Yes within limits: {strobe} Hz is under the 3 Hz cap and sensitive situations force strobe to zero; it stays a preview proposal either way.",
     "With spoken word I kill strobe and haze, raise face readability and move to a soft warm wash: safety and intelligibility beat effect.",
     "I open intensity and movement gradually following {bpm} BPM, no jumps: short fades but strobe always under 3 Hz and the intent stays undoable.",
     "The {palette} palette ({hex}) contrasts well with {genre} and stays readable in {venue}; a synthetic aesthetic choice to validate in preview.",
     "The {role} carry the {look} look: {count} units at {intensity}% give even coverage without hot spots on the audience.",
     "Yes: {fade} s follows {section} without chasing every beat at {bpm} BPM; if the track speeds up I shorten the transition.",
     "Without haze I shift emphasis to the {palette} palette and {role} movement: beams read less, so I compensate with contrast and controlled intensity.",
     "At {intensity}% there is headroom for the peak and faces do not blow out: full is reserved for key {event} moments.",
     "Only for brief transitions, never during speech or sensitive moments: in {section} at {energy} energy I prefer a controlled {look}."}};
  return l == Lang::It ? it : en;
}

bool quota(std::size_t i, double ratio, double phase) {
  return std::floor((i + 1) * ratio + phase) > std::floor(i * ratio + phase);
}
std::size_t totalChars(const Example& e) {
  std::size_t n = 0; for (auto& t : e.turns) n += t.text.size(); return n;
}
}  // namespace

// ---- public helpers ---------------------------------------------------------
const std::vector<Term>& vocabulary() { return vocabImpl(); }
bool isKnownTag(const std::string& axis, const std::string& id) {
  for (auto& t : vocabImpl()) if (t.axis == axis && t.id == id) return true;
  return false;
}
std::string label(const std::string& axis, const std::string& id, Lang l) {
  for (auto& t : vocabImpl())
    if (t.axis == axis && t.id == id) return l == Lang::It ? t.labelIt : t.labelEn;
  return id;
}
std::string kindName(Kind k) { return k == Kind::Dialogue ? "dialogue" : "situation-qa"; }
std::string langName(Lang l) { return l == Lang::It ? "it" : "en"; }
std::string splitName(Split s) { return s == Split::Train ? "train" : "val"; }
std::string roleName(Role r) { return r == Role::Operator ? "operator" : "director"; }

std::string normalizeText(const std::string& s) {
  std::string out; bool space = true;
  for (std::size_t i = 0; i < s.size();) {
    unsigned char c = static_cast<unsigned char>(s[i]); char ch = 0; std::size_t adv = 1;
    if (c < 0x80) ch = char(std::tolower(c));
    else if (c == 0xC3 && i + 1 < s.size()) {
      unsigned char d = static_cast<unsigned char>(s[i + 1]); adv = 2;
      if ((d >= 0x80 && d <= 0x85) || (d >= 0xA0 && d <= 0xA5)) ch = 'a';
      else if (d == 0x87 || d == 0xA7) ch = 'c';
      else if ((d >= 0x88 && d <= 0x8B) || (d >= 0xA8 && d <= 0xAB)) ch = 'e';
      else if ((d >= 0x8C && d <= 0x8F) || (d >= 0xAC && d <= 0xAF)) ch = 'i';
      else if (d == 0x91 || d == 0xB1) ch = 'n';
      else if ((d >= 0x92 && d <= 0x96) || (d >= 0xB2 && d <= 0xB6)) ch = 'o';
      else if ((d >= 0x99 && d <= 0x9C) || (d >= 0xB9 && d <= 0xBC)) ch = 'u';
      else ch = ' ';
    } else {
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
std::string hashText(const std::string& s) {  // FNV-1a 64 over normalized text
  std::uint64_t h = 1469598103934665603ULL;
  for (unsigned char c : normalizeText(s)) { h ^= c; h *= 1099511628211ULL; }
  char b[17]; std::snprintf(b, sizeof b, "%016llx", (unsigned long long)h); return b;
}

std::vector<std::string> validateConfig(const Config& c) {
  std::vector<std::string> issues;
  if (c.count == 0 || c.count > 200000) issues.push_back("count_out_of_range_1_200000");
  if (!(c.valRatio >= 0.0 && c.valRatio <= 0.5)) issues.push_back("val_ratio_out_of_range_0_0.5");
  if (!(c.italianRatio >= 0.0 && c.italianRatio <= 1.0)) issues.push_back("italian_ratio_out_of_range");
  if (!(c.dialogueRatio >= 0.0 && c.dialogueRatio <= 1.0)) issues.push_back("dialogue_ratio_out_of_range");
  if (!(c.minQuality >= 0.0 && c.minQuality <= 1.0)) issues.push_back("min_quality_out_of_range");
  if (c.maxChars < 200) issues.push_back("max_chars_below_200");
  return issues;
}

double qualityScore(const Example& e) {
  double q = 0.55;
  std::size_t chars = totalChars(e);
  if (e.turns.size() >= 4) q += 0.10;
  if (chars >= 180 && chars <= 900) q += 0.10;
  std::string all;
  for (auto& t : e.turns) all += t.text + " ";
  std::string n = normalizeText(all);
  if (n.find("anteprima") != std::string::npos || n.find("preview") != std::string::npos) q += 0.08;
  if (n.find("sicurezza") != std::string::npos || n.find("safety") != std::string::npos ||
      n.find("3 hz") != std::string::npos) q += 0.07;
  bool digit = std::any_of(all.begin(), all.end(),
                           [](unsigned char c) { return std::isdigit(c); });
  if (digit) q += 0.05;
  if (e.situation.strobeHz <= kMaxStrobeHz && (!e.situation.sensitive ||
      (e.situation.strobeHz == 0.0 && e.situation.haze == 0.0))) q += 0.05;
  return std::clamp(q, 0.0, 1.0);
}

std::vector<std::string> audit(const Example& e, std::size_t maxChars) {
  std::vector<std::string> issues;
  const Situation& s = e.situation;
  const std::pair<const char*, const std::string*> tags[6] = {
    {"event", &s.event}, {"venue", &s.venue}, {"genre", &s.genre},
    {"section", &s.section}, {"energy", &s.energy}, {"look", &s.look}};
  for (auto& [axis, id] : tags)
    if (!isKnownTag(axis, *id)) issues.push_back(std::string("unknown_tag:") + axis + ":" + *id);
  if (e.turns.size() < 2) issues.push_back("too_few_turns");
  if (e.kind == Kind::SituationQa && e.turns.size() != 2) issues.push_back("qa_must_have_2_turns");
  for (std::size_t i = 0; i < e.turns.size(); ++i) {
    if (e.turns[i].text.size() < 12) issues.push_back("turn_too_short");
    if (e.turns[i].text.find('{') != std::string::npos) issues.push_back("leftover_placeholder");
    if (i && e.turns[i].role == e.turns[i - 1].role) issues.push_back("roles_not_alternating");
    if (i && e.turns[i].text == e.turns[i - 1].text) issues.push_back("repeated_turn");
  }
  if (!e.turns.empty() && e.turns.front().role != Role::Operator)
    issues.push_back("first_turn_not_operator");
  if (totalChars(e) > maxChars) issues.push_back("too_long");
  if (s.strobeHz > kMaxStrobeHz + 1e-9) issues.push_back("strobe_over_cap");
  if (s.sensitive && (s.strobeHz != 0.0 || s.haze != 0.0))
    issues.push_back("sensitive_strobe_or_haze");
  if (incompatible(s)) issues.push_back("incompatible_situation");
  if (e.provenance != "synthetic-template") issues.push_back("provenance_not_synthetic");
  std::sort(issues.begin(), issues.end());
  issues.erase(std::unique(issues.begin(), issues.end()), issues.end());
  return issues;
}

Dataset generate(const Config& cfg) {
  Dataset d; d.config = cfg; d.stats.requested = cfg.count;
  auto issues = validateConfig(cfg);
  if (!issues.empty()) {
    for (auto& i : issues) d.error += (d.error.empty() ? "" : ";") + i;
    return d;
  }
  Rng rng(cfg.seed);
  std::set<std::string> seen;
  const std::size_t maxAttempts = cfg.count * 30 + 100;
  while (d.examples.size() < cfg.count && d.stats.attempts < maxAttempts) {
    ++d.stats.attempts;
    std::size_t slot = d.examples.size();  // quotas keyed on accepted slot
    Kind kind = quota(slot, cfg.dialogueRatio, 0.0) ? Kind::Dialogue : Kind::SituationQa;
    Lang lang = quota(slot, cfg.italianRatio, 0.37) ? Lang::It : Lang::En;
    Situation sit = sampleSituation(rng);
    if (incompatible(sit)) { ++d.stats.rejectedIncompatible; continue; }
    Example e;
    char idb[32]; std::snprintf(idb, sizeof idb, "syn-%06zu", slot + 1);
    e.id = idb; e.kind = kind; e.lang = lang; e.situation = sit;
    const Banks& b = banks(lang);
    if (kind == Kind::Dialogue) {
      e.intent = rng.pick(intents());
      std::size_t ti = rng.below(b.tweak.size());
      e.turns.push_back(Turn{Role::Operator, fill(rng.pick(b.open), sit, lang)});
      e.turns.push_back(Turn{Role::Director, fill(rng.pick(b.propose), sit, lang)});
      if (rng.chance(0.75)) {  // 4-turn: tweak + confirm (paired banks)
        e.turns.push_back(Turn{Role::Operator, fill(b.tweak[ti], sit, lang)});
        e.turns.push_back(Turn{Role::Director, fill(b.confirm[ti], sit, lang)});
      }
    } else {
      std::size_t qi = rng.below(b.question.size());
      e.intent = qi == 1 || qi == 2 ? "explain_safety"
                 : qi == 7 ? "suggest_alternative" : "explain_choice";
      e.turns.push_back(Turn{Role::Operator, fill(b.question[qi], sit, lang)});
      e.turns.push_back(Turn{Role::Director, fill(b.answer[qi], sit, lang)});
    }
    std::string joined;
    for (auto& t : e.turns) joined += t.text + "\n";
    e.hash = hashText(joined);
    if (!seen.insert(e.hash).second) { ++d.stats.duplicates; continue; }
    e.quality = qualityScore(e);
    if (e.quality < cfg.minQuality || !audit(e, cfg.maxChars).empty()) {
      seen.erase(e.hash); ++d.stats.rejectedQuality; continue;
    }
    d.examples.push_back(std::move(e));
  }
  if (d.examples.size() < cfg.count)
    d.error = "attempts_exhausted:accepted_" + std::to_string(d.examples.size()) +
              "_of_" + std::to_string(cfg.count);

  // Stratified split by kind+lang: hash order, exact per-group val quota.
  std::map<std::string, std::vector<std::size_t>> groups;
  for (std::size_t i = 0; i < d.examples.size(); ++i)
    groups[kindName(d.examples[i].kind) + "/" + langName(d.examples[i].lang)].push_back(i);
  for (auto& [key, idx] : groups) {
    (void)key;
    std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) {
      return hashText(std::to_string(cfg.seed) + ":" + d.examples[a].hash) <
             hashText(std::to_string(cfg.seed) + ":" + d.examples[b].hash);
    });
    std::size_t nVal = std::size_t(std::llround(double(idx.size()) * cfg.valRatio));
    for (std::size_t i = 0; i < idx.size(); ++i)
      d.examples[idx[i]].split = i < nVal ? Split::Val : Split::Train;
  }

  Stats& st = d.stats;
  st.accepted = d.examples.size();
  std::size_t turns = 0, chars = 0; double qsum = 0.0;
  st.minChars = d.examples.empty() ? 0 : SIZE_MAX;
  for (auto& e : d.examples) {
    (e.split == Split::Train ? st.train : st.val)++;
    (e.kind == Kind::Dialogue ? st.dialogue : st.situationQa)++;
    (e.lang == Lang::It ? st.it : st.en)++;
    st.intents[e.intent]++;
    const Situation& s = e.situation;
    const std::pair<const char*, const std::string*> tags[6] = {
      {"event", &s.event}, {"venue", &s.venue}, {"genre", &s.genre},
      {"section", &s.section}, {"energy", &s.energy}, {"look", &s.look}};
    for (auto& [axis, id] : tags) st.coverage[std::string(axis) + ":" + *id]++;
    turns += e.turns.size(); std::size_t c = totalChars(e); chars += c;
    st.minChars = std::min(st.minChars, c); st.maxChars = std::max(st.maxChars, c);
    qsum += e.quality;
  }
  if (d.examples.empty()) st.minChars = 0;
  st.distinctTags = st.coverage.size();
  if (!d.examples.empty()) {
    st.avgTurnsMilli = int(std::llround(1000.0 * double(turns) / double(d.examples.size())));
    st.avgChars = int(std::llround(double(chars) / double(d.examples.size())));
    st.avgQualityMilli = int(std::llround(1000.0 * qsum / double(d.examples.size())));
  }
  return d;
}

// ---- JSONL ------------------------------------------------------------------
std::string jsonEscape(const std::string& s) {
  std::string out;
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += char(c);
    }
  }
  return out;
}
namespace { std::string q(const std::string& s) { return "\"" + jsonEscape(s) + "\""; } }

std::string exportJsonl(const Dataset& d, std::optional<Split> filter) {
  std::string out;
  for (auto& e : d.examples) {
    if (filter && e.split != *filter) continue;
    const Situation& s = e.situation;
    std::ostringstream o;
    o << "{\"schema\":" << q(kSchema) << ",\"id\":" << q(e.id)
      << ",\"kind\":" << q(kindName(e.kind)) << ",\"lang\":" << q(langName(e.lang))
      << ",\"split\":" << q(splitName(e.split)) << ",\"intent\":" << q(e.intent)
      << ",\"provenance\":" << q(e.provenance)
      << ",\"seed\":" << d.config.seed << ",\"hash\":" << q(e.hash)
      << ",\"quality\":" << fmt2(e.quality)
      << ",\"situation\":{\"event\":" << q(s.event) << ",\"venue\":" << q(s.venue)
      << ",\"genre\":" << q(s.genre) << ",\"section\":" << q(s.section)
      << ",\"energy\":" << q(s.energy) << ",\"look\":" << q(s.look)
      << ",\"bpm\":" << s.bpm << ",\"palette\":" << q(s.paletteHex)
      << ",\"fixture_role\":" << q(s.fixtureRole)
      << ",\"fixture_count\":" << s.fixtureCount
      << ",\"intensity_pct\":" << s.intensityPct
      << ",\"fade_sec\":" << fmt1(s.fadeSec)
      << ",\"strobe_hz\":" << fmt1(s.strobeHz)
      << ",\"haze\":" << fmt2(s.haze)
      << ",\"sensitive\":" << (s.sensitive ? "true" : "false") << "}"
      << ",\"turns\":[";
    for (std::size_t i = 0; i < e.turns.size(); ++i) {
      if (i) o << ",";
      o << "{\"role\":" << q(roleName(e.turns[i].role))
        << ",\"text\":" << q(e.turns[i].text) << "}";
    }
    o << "]}\n";
    out += o.str();
  }
  return out;
}

std::string statsJson(const Dataset& d) {
  const Stats& st = d.stats;
  std::ostringstream o;
  o << "{\"schema\":" << q(kSchema) << ",\"seed\":" << d.config.seed
    << ",\"provenance\":\"synthetic-template\",\"requested\":" << st.requested
    << ",\"attempts\":" << st.attempts << ",\"accepted\":" << st.accepted
    << ",\"duplicates\":" << st.duplicates
    << ",\"rejected_quality\":" << st.rejectedQuality
    << ",\"rejected_incompatible\":" << st.rejectedIncompatible
    << ",\"train\":" << st.train << ",\"val\":" << st.val
    << ",\"dialogue\":" << st.dialogue << ",\"situation_qa\":" << st.situationQa
    << ",\"it\":" << st.it << ",\"en\":" << st.en
    << ",\"distinct_tags\":" << st.distinctTags
    << ",\"avg_turns_milli\":" << st.avgTurnsMilli
    << ",\"avg_chars\":" << st.avgChars
    << ",\"min_chars\":" << st.minChars << ",\"max_chars\":" << st.maxChars
    << ",\"avg_quality_milli\":" << st.avgQualityMilli << ",\"coverage\":{";
  bool first = true;
  for (auto& [k, v] : st.coverage) { if (!first) o << ","; first = false; o << q(k) << ":" << v; }
  o << "},\"intents\":{";
  first = true;
  for (auto& [k, v] : st.intents) { if (!first) o << ","; first = false; o << q(k) << ":" << v; }
  o << "}}";
  return o.str();
}

std::vector<JsonlRow> parseJsonl(const std::string& text, std::string* error) {
  std::vector<JsonlRow> rows;
  auto field = [](const std::string& line, const char* key) -> std::string {
    std::string pat = std::string("\"") + key + "\":\"";
    auto i = line.find(pat);
    if (i == std::string::npos) return "";
    i += pat.size();
    std::string out;
    for (; i < line.size() && line[i] != '"'; ++i) {
      if (line[i] == '\\' && i + 1 < line.size()) ++i;
      out += line[i];
    }
    return out;
  };
  std::istringstream in(text); std::string line; std::size_t ln = 0;
  while (std::getline(in, line)) {
    ++ln;
    if (line.empty()) continue;
    if (line.front() != '{' || line.back() != '}' ||
        line.find("\"schema\":\"convdata/1\"") == std::string::npos) {
      if (error) *error = "bad_jsonl_line_" + std::to_string(ln);
      return {};
    }
    JsonlRow r{field(line, "id"), field(line, "kind"), field(line, "lang"),
               field(line, "split"), field(line, "intent"), field(line, "hash"), 0};
    for (std::size_t i = 0; (i = line.find("\"role\":\"", i)) != std::string::npos; ++i)
      ++r.turns;
    if (r.id.empty() || r.hash.empty() || r.turns < 2) {
      if (error) *error = "incomplete_jsonl_line_" + std::to_string(ln);
      return {};
    }
    rows.push_back(r);
  }
  return rows;
}

// ---- demo session -----------------------------------------------------------
bool ConvdataSession::seedDemo() {
  data_ = generate(Config{});
  seeded_ = data_.ok() && data_.examples.size() == 240;
  return seeded_;
}
std::string ConvdataSession::summary() const {
  if (!seeded_) return "convdata SIM: not seeded";
  const Stats& st = data_.stats;
  std::ostringstream o;
  o << "convdata/1 SIM synthetic seed=" << data_.config.seed
    << " examples=" << st.accepted << " train=" << st.train << " val=" << st.val
    << " dialogue=" << st.dialogue << " qa=" << st.situationQa
    << " it=" << st.it << " en=" << st.en << " tags=" << st.distinctTags << "/60"
    << " dup=" << st.duplicates << " rejQ=" << st.rejectedQuality
    << " rejIncompat=" << st.rejectedIncompatible
    << " avgQuality=" << fmt2(st.avgQualityMilli / 1000.0) << "\n";
  const Example& e = data_.examples.front();
  o << e.id << " " << kindName(e.kind) << "/" << langName(e.lang) << " "
    << e.situation.event << "/" << e.situation.section << "/" << e.situation.look << "\n";
  for (auto& t : e.turns) o << roleName(t.role) << ": " << t.text << "\n";
  o << "100% synthetic templates: no real conversations, no dataset, no output.";
  return o.str();
}
std::string ConvdataSession::sampleJsonl() const {
  if (!seeded_) return "";
  std::string all = exportJsonl(data_), out; std::istringstream in(all); std::string line;
  for (int i = 0; i < 3 && std::getline(in, line); ++i) out += line + "\n";
  return out;
}

}  // namespace lumen::convdata
