// LUMEN converse2 — clarification planner + Director handoff validation.
#include "lumen/converse2/converse2.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

namespace lumen::converse2 {
namespace {
std::string fold(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char d = static_cast<unsigned char>(s[i + 1]);
            char base = 0;
            if ((d >= 0xA0 && d <= 0xA5) || (d >= 0x80 && d <= 0x85)) base = 'a';
            else if (d == 0xA8 || d == 0xA9 || d == 0x88 || d == 0x89) base = 'e';
            else if (d == 0xAC || d == 0xAD || d == 0x8C || d == 0x8D) base = 'i';
            else if (d == 0xB2 || d == 0xB3 || d == 0x92 || d == 0x93) base = 'o';
            else if (d == 0xB9 || d == 0xBA || d == 0x99 || d == 0x9A) base = 'u';
            if (base) { out += base; i += 2; continue; }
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
        bool l = pos == 0 || !isWordChar(f[pos - 1]);
        std::size_t e = pos + phrase.size();
        bool r = e >= f.size() || !isWordChar(f[e]);
        if (l && r) return true;
        pos += 1;
    }
    return false;
}
bool hasAny(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (has(f, p)) return true;
    return false;
}
bool it(const ExtendedSituation& s) { return s.language == "it"; }
bool provenanceHas(const ExtendedSituation& s, const std::string& slot) {
    for (auto& p : s.provenance) if (p.slot == slot) return true;
    return false;
}
bool safetyKnown(const ExtendedSituation& s) {
    return provenanceHas(s, "safety_audience") || s.base.childrenPresent ||
           s.base.photosensitivityRisk || s.base.strobeForbidden;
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
std::string fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
}  // namespace

const char* toString(SlotId s) {
    switch (s) {
        case SlotId::Category: return "category";
        case SlotId::CategoryAmbiguity: return "category_ambiguity";
        case SlotId::Audience: return "audience";
        case SlotId::Fixtures: return "fixtures";
        case SlotId::Venue: return "venue";
        case SlotId::MoodEnergy: return "mood_energy";
        case SlotId::StageSize: return "stage_size";
        case SlotId::MusicSource: return "music_source";
        case SlotId::Schedule: return "schedule";
        case SlotId::HazePermission: return "haze_permission";
        case SlotId::SafetyAudience: return "safety_audience";
        case SlotId::CameraStream: return "camera_stream";
        case SlotId::Power: return "power";
        case SlotId::Budget: return "budget";
    }
    return "unknown";
}

std::vector<Assumption> assumptionsFor(const ExtendedSituation& s) {
    std::vector<Assumption> out;
    auto profile = converse::profileFor(s.base.category);
    if (s.base.category == SituationCategory::Unknown)
        out.push_back({SlotId::Category, "generic event (conservative look)",
                       "no category stated; safest general profile", true});
    if (!s.base.audienceSize)
        out.push_back({SlotId::Audience, "150 people",
                       "mid-size default for rig scaling", true});
    if (!s.base.fixtureCount)
        out.push_back({SlotId::Fixtures, "ideal rig for the category",
                       "no existing rig stated", true});
    if (s.base.venue == VenueKind::Unknown)
        out.push_back({SlotId::Venue, "indoor",
                       "indoor defaults (haze usable, no weather plan)", true});
    if (s.base.genre.empty() && s.base.mood.empty() && !s.base.energy)
        out.push_back({SlotId::MoodEnergy,
                       "category profile energy " + fmt(profile.movementEnergy),
                       profile.note, true});
    if (!s.base.stageWidthM)
        out.push_back({SlotId::StageSize, "8 m wide stage",
                       "reference stage for rig scaling", true});
    if (s.music == MusicSource::Unknown)
        out.push_back({SlotId::MusicSource, "recorded music / DJ",
                       "Director follows audio either way", true});
    if (!s.startHour && !s.base.durationHours)
        out.push_back({SlotId::Schedule, "evening, ~4 h",
                       "typical event length", true});
    if (!s.hazeAllowed && profile.hazeSuggested)
        out.push_back({SlotId::HazePermission,
                       "haze allowed only if the venue confirms",
                       "haze stays off until permission is known", true});
    if (!safetyKnown(s) && profile.strobeAllowed)
        out.push_back({SlotId::SafetyAudience,
                       "strobe capped, short accents only",
                       "audience risk unknown: conservative cap", true});
    return out;
}

int ClarificationPlanner::timesAsked(SlotId slot) const {
    auto i = asked_.find(slot);
    return i == asked_.end() ? 0 : i->second;
}
int ClarificationPlanner::timesDeclined(SlotId slot) const {
    auto i = declined_.find(slot);
    return i == declined_.end() ? 0 : i->second;
}

ClarificationPlan ClarificationPlanner::plan(const ExtendedSituation& s,
                                             const std::string& lastUserText) {
    ClarificationPlan plan;
    plan.completeness = s.completeness();
    std::string f = fold(lastUserText);
    plan.userWantsDefaults = hasAny(
        f, {"fai tu", "proponi tu", "decidi tu", "just do it", "you decide",
            "sorprendimi", "surprise me", "vai cosi", "go ahead and propose"});
    if (hasAny(f, {"non lo so", "boh", "don't know", "do not know", "not sure",
                   "nessuna idea", "no idea"})) {
        // Decline applies to whatever was asked last (highest asked count
        // is not tracked per-turn; mark all currently-asked slots once).
        for (auto& [slot, n] : asked_)
            if (n > 0 && declined_[slot] == 0) declined_[slot] = 1;
    }

    bool i = it(s);
    auto profile = converse::profileFor(s.base.category);
    std::vector<ClarifyingQuestion> cand;
    auto add = [&](SlotId slot, double value, bool safety,
                   std::string text, std::vector<std::string> options,
                   std::string why) {
        int maxAsks = safety ? 2 : 2;
        int maxDeclines = safety ? 2 : 1;
        if (timesAsked(slot) >= maxAsks) return;
        if (timesDeclined(slot) >= maxDeclines) return;
        cand.push_back({slot, std::move(text), std::move(options), value,
                        safety, std::move(why)});
    };

    if (s.base.category == SituationCategory::Unknown)
        add(SlotId::Category, 100, false,
            i ? "Che tipo di evento e'? (matrimonio, concerto, serata DJ, "
                "conferenza, festa...)"
              : "What kind of event is it? (wedding, concert, DJ night, "
                "conference, party...)",
            i ? std::vector<std::string>{"Matrimonio", "Concerto", "Serata DJ",
                                         "Conferenza", "Festa"}
              : std::vector<std::string>{"Wedding", "Concert", "DJ night",
                                         "Conference", "Party"},
            "category drives palette, safety defaults and Director mode");
    else if (s.categoryAmbiguous)
        add(SlotId::CategoryAmbiguity, 90, false,
            i ? "Mi sembra un evento misto: lo tratto soprattutto come " +
                    std::string(converse::toString(s.base.category)) +
                    ", giusto? Se no dimmi il tipo principale."
              : "This sounds mixed: mainly a " +
                    std::string(converse::toString(s.base.category)) +
                    "? If not, tell me the main type.",
            i ? std::vector<std::string>{"Si, giusto", "No, e' altro"}
              : std::vector<std::string>{"Yes, that's right", "No, it's other"},
            "top two categories are close (margin " + fmt(s.categoryMargin) + ")");

    if (profile.strobeAllowed && !safetyKnown(s))
        add(SlotId::SafetyAudience, 95, true,
            i ? "Ci saranno bambini o ospiti fotosensibili / con epilessia? "
                "(decide se lo strobo e' vietato)"
              : "Will there be children or photosensitive / epileptic "
                "guests? (decides whether strobe is banned)",
            i ? std::vector<std::string>{"No, nessuno", "Si, bambini",
                                         "Si, fotosensibili"}
              : std::vector<std::string>{"No, none", "Yes, children",
                                         "Yes, photosensitive"},
            "strobe is category-allowed here; audience risk gates it");
    if (!s.base.audienceSize)
        add(SlotId::Audience, 70, false,
            i ? "Quante persone circa ci saranno?" : "Roughly how many people?",
            {"50", "150", "400", "1000+"}, "rig scale and house light");
    if (!s.base.fixtureCount)
        add(SlotId::Fixtures, 65, false,
            i ? "Che fari hai gia'? (quanti, teste mobili, macchina del fumo?)"
              : "What fixtures do you have? (how many, moving heads, haze?)",
            i ? std::vector<std::string>{"Nessuno, proponi tu", "Solo statici",
                                         "Teste mobili + fumo"}
              : std::vector<std::string>{"None, you propose", "Statics only",
                                         "Moving heads + haze"},
            "proposal is sized to the real rig when known");
    if (s.base.venue == VenueKind::Unknown)
        add(SlotId::Venue, 60, false,
            i ? "E' al chiuso o all'aperto?" : "Indoors or outdoors?",
            i ? std::vector<std::string>{"Al chiuso", "All'aperto", "Tendone"}
              : std::vector<std::string>{"Indoors", "Outdoors", "Tent"},
            "ambient light, haze survival, weather plan");
    if (profile.hazeSuggested && !s.hazeAllowed &&
        s.base.hasHaze.value_or(false))
        add(SlotId::HazePermission, 55, true,
            i ? "Il locale consente la macchina del fumo? (allarmi antincendio?)"
              : "Does the venue allow haze? (smoke alarms?)",
            i ? std::vector<std::string>{"Si, consentito", "No, vietato"}
              : std::vector<std::string>{"Yes, allowed", "No, banned"},
            "haze without permission can trigger alarms/evacuation");
    if (!s.cameraOrStream && !provenanceHas(s, "camera_stream") &&
        (s.base.category == SituationCategory::Wedding ||
         s.base.category == SituationCategory::CorporateConference ||
         s.base.category == SituationCategory::ProductLaunch ||
         s.base.category == SituationCategory::PopConcert))
        add(SlotId::CameraStream, 50, false,
            i ? "Ci saranno telecamere o una diretta streaming?"
              : "Will there be cameras or a livestream?",
            i ? std::vector<std::string>{"Si", "No"}
              : std::vector<std::string>{"Yes", "No"},
            "camera duty caps strobe and protects face light");
    if (s.music == MusicSource::Unknown &&
        s.base.category != SituationCategory::Unknown)
        add(SlotId::MusicSource, 45, false,
            i ? "Musica dal vivo, DJ o playlist?" : "Live music, DJ or playlist?",
            i ? std::vector<std::string>{"Band dal vivo", "DJ", "Playlist",
                                         "Solo discorsi"}
              : std::vector<std::string>{"Live band", "DJ", "Playlist",
                                         "Speech only"},
            "Director section following differs by source");
    if (s.base.genre.empty() && s.base.mood.empty() && !s.base.energy)
        add(SlotId::MoodEnergy, 40, false,
            i ? "Che clima vuoi: elegante e calmo, o carico e spettacolare?"
              : "What mood: elegant and calm, or high-energy?",
            i ? std::vector<std::string>{"Elegante", "Intimo", "Carico"}
              : std::vector<std::string>{"Elegant", "Intimate", "High-energy"},
            "energy sets movement and palette saturation");
    if (!s.base.stageWidthM)
        add(SlotId::StageSize, 35, false,
            i ? "Quanto e' largo il palco, piu' o meno? (es. 6x4 metri)"
              : "Roughly how big is the stage? (e.g. 6x4 m)",
            {"4x3 m", "6x4 m", "10x6 m"}, "beam angles and rig count");
    if (!s.powerKw && (s.base.fixtureCount.value_or(0) >= 24 ||
                       s.base.venue == VenueKind::Outdoor))
        add(SlotId::Power, 30, false,
            i ? "Quanta potenza elettrica hai? (kW o ampere)"
              : "How much electrical power is available? (kW or amps)",
            {"3 kW", "6 kW", "16 A", "32 A trifase"},
            "large/outdoor rigs can exceed the supply");
    if (!s.startHour && !s.base.durationHours)
        add(SlotId::Schedule, 25, false,
            i ? "A che ora inizia e finisce, piu' o meno?"
              : "Roughly when does it start and end?",
            i ? std::vector<std::string>{"21:00-01:00", "18:00-23:00"}
              : std::vector<std::string>{"9pm-1am", "6pm-11pm"},
            "phase timing and curfew");
    if (s.budget == BudgetTier::Unknown)
        add(SlotId::Budget, 20, false,
            i ? "Budget indicativo per le luci?" : "Rough budget for lighting?",
            i ? std::vector<std::string>{"Basso", "Standard", "Premium"}
              : std::vector<std::string>{"Low", "Standard", "Premium"},
            "rental vs owned rig sizing");

    std::sort(cand.begin(), cand.end(),
              [](const ClarifyingQuestion& a, const ClarifyingQuestion& b) {
                  if (a.safety != b.safety) return a.safety > b.safety;
                  return a.value > b.value;
              });

    bool safetyPending = std::any_of(cand.begin(), cand.end(),
                                     [](const ClarifyingQuestion& q) {
                                         return q.safety;
                                     });
    plan.readyToPropose =
        s.base.category != SituationCategory::Unknown && !s.categoryAmbiguous &&
        !safetyPending && plan.completeness >= cfg_.readyCompleteness;
    if (plan.userWantsDefaults &&
        s.base.category != SituationCategory::Unknown) {
        // "Fai tu": proceed, but safety questions are never skipped
        // silently — they become explicit conservative assumptions.
        plan.readyToPropose = true;
        plan.assumptions = assumptionsFor(s);
        cand.erase(std::remove_if(cand.begin(), cand.end(),
                                  [](const ClarifyingQuestion& q) {
                                      return !q.safety;
                                  }),
                   cand.end());
        if (!cand.empty() && safetyPending) {
            // Still ask the safety one; assumptions already cover the rest.
            plan.readyToPropose = false;
        }
    }
    if (plan.readyToPropose) {
        plan.assumptions = assumptionsFor(s);
        return plan;
    }
    std::size_t n = std::min(cfg_.maxQuestionsPerTurn, cand.size());
    plan.questions.assign(cand.begin(), cand.begin() + n);
    for (auto& q : plan.questions) asked_[q.slot]++;
    if (plan.questions.empty() &&
        s.base.category != SituationCategory::Unknown) {
        plan.readyToPropose = true;  // nothing left worth asking
        plan.assumptions = assumptionsFor(s);
    }
    return plan;
}

bool ClarificationPlanner::applyAnswer(SlotId slot, const std::string& answer,
                                       ExtendedSituation& s) {
    std::string f = fold(answer);
    if (hasAny(f, {"non lo so", "boh", "don't know", "do not know", "not sure",
                   "nessuna idea", "no idea", "passo", "skip"})) {
        markDeclined(slot);
        return false;
    }
    bool yes = hasAny(f, {"si", "yes", "certo", "ok", "va bene", "consentito",
                          "allowed", "giusto", "right"});
    bool no = hasAny(f, {"no", "niente", "nessuno", "none", "vietato",
                         "banned", "mai", "never"});
    auto record = [&](const char* name, const std::string& value) {
        s.provenance.push_back({name, value, answer.substr(0, 120), s.turns,
                                0.95, false});
    };
    switch (slot) {
        case SlotId::Category:
        case SlotId::CategoryAmbiguity: {
            if (slot == SlotId::CategoryAmbiguity && yes) {
                s.categoryAmbiguous = false;
                s.categoryMargin = 1.0;
                record("category", converse::toString(s.base.category));
                return true;
            }
            auto before = s.base.category;
            extractExtended(answer, s);
            return s.base.category != SituationCategory::Unknown &&
                   (slot == SlotId::Category || s.base.category != before ||
                    !s.categoryAmbiguous);
        }
        case SlotId::Audience: {
            extractExtended(answer + " persone", s);
            return s.base.audienceSize.has_value();
        }
        case SlotId::Fixtures: {
            if (hasAny(f, {"nessuno", "none", "proponi tu", "you propose"})) {
                record("fixture_count", "0 (propose ideal)");
                s.base.fixtureCount = 0;
                return true;
            }
            extractExtended(answer, s);
            if (!s.base.fixtureCount)
                if (auto n = parseNumber(answer)) s.base.fixtureCount = int(*n);
            return s.base.fixtureCount.has_value();
        }
        case SlotId::Venue: {
            extractExtended(answer, s);
            if (s.base.venue == VenueKind::Unknown) {
                if (hasAny(f, {"chiuso", "indoor", "inside"}))
                    s.base.venue = VenueKind::Indoor;
                if (hasAny(f, {"aperto", "outdoor", "outside"}))
                    s.base.venue = VenueKind::Outdoor;
                if (hasAny(f, {"tendone", "tent"})) s.base.venue = VenueKind::Tent;
            }
            return s.base.venue != VenueKind::Unknown;
        }
        case SlotId::MoodEnergy: {
            extractExtended(answer, s);
            return !s.base.mood.empty() || s.base.energy.has_value() ||
                   !s.base.genre.empty();
        }
        case SlotId::StageSize: {
            extractExtended("palco " + answer, s);
            return s.base.stageWidthM.has_value();
        }
        case SlotId::MusicSource: {
            extractExtended(answer, s);
            return s.music != MusicSource::Unknown;
        }
        case SlotId::Schedule: {
            // Quick replies look like "21:00-01:00" / "9pm-1am".
            std::string norm = answer;
            std::replace(norm.begin(), norm.end(), '-', ' ');
            extractExtended("dalle " + norm, s);
            if (!s.startHour) extractExtended(answer, s);
            return s.startHour.has_value() || s.base.durationHours.has_value();
        }
        case SlotId::HazePermission: {
            if (no) { s.hazeAllowed = false; record("haze_allowed", "no"); return true; }
            if (yes) { s.hazeAllowed = true; record("haze_allowed", "yes"); return true; }
            return false;
        }
        case SlotId::SafetyAudience: {
            if (hasAny(f, {"bambini", "children", "kids"}))
                s.base.childrenPresent = true;
            if (hasAny(f, {"fotosensibil", "photosensitive", "epilessia",
                           "epilepsy"}))
                s.base.photosensitivityRisk = true;
            if (!s.base.childrenPresent && !s.base.photosensitivityRisk) {
                if (yes) {  // plain "yes": conservative, both risks on
                    s.base.childrenPresent = true;
                    s.base.photosensitivityRisk = true;
                } else if (!no) {
                    return false;
                }
            }
            record("safety_audience",
                   s.base.childrenPresent || s.base.photosensitivityRisk
                       ? "risk present" : "no risk");
            return true;
        }
        case SlotId::CameraStream: {
            if (yes) { s.cameraOrStream = true; record("camera_stream", "yes"); return true; }
            if (no) { record("camera_stream", "no"); return true; }
            return false;
        }
        case SlotId::Power: {
            extractExtended(answer, s);
            return s.powerKw.has_value();
        }
        case SlotId::Budget: {
            extractExtended(answer, s);
            if (s.budget == BudgetTier::Unknown) {
                if (hasAny(f, {"basso", "low"})) s.budget = BudgetTier::Low;
                if (hasAny(f, {"standard", "medio"})) s.budget = BudgetTier::Standard;
                if (hasAny(f, {"premium", "alto", "high"})) s.budget = BudgetTier::Premium;
            }
            return s.budget != BudgetTier::Unknown;
        }
    }
    return false;
}

// ===================== director handoff =============================
namespace {
std::string esc(const std::string& v) {
    std::string out;
    for (char c : v) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '=') out += "\\=";
        else if (c == '|') out += "\\|";
        else out += c;
    }
    return out;
}
std::string unesc(const std::string& v) {
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] == '\\' && i + 1 < v.size()) {
            char n = v[++i];
            out += n == 'n' ? '\n' : n;
        } else out += v[i];
    }
    return out;
}
std::vector<std::string> splitEscaped(const std::string& v, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] == '\\' && i + 1 < v.size()) { cur += v[i]; cur += v[++i]; }
        else if (v[i] == sep) { out.push_back(unesc(cur)); cur.clear(); }
        else cur += v[i];
    }
    if (!cur.empty() || !v.empty()) out.push_back(unesc(cur));
    return out;
}
std::string joinEscaped(const std::vector<std::string>& vs) {
    std::string out;
    for (std::size_t i = 0; i < vs.size(); ++i) {
        if (i) out += "|";
        out += esc(vs[i]);
    }
    return out;
}
// Canonical body covered by the checksum (id/checksum lines excluded).
std::string canonicalBody(const DirectorHandoff& h) {
    std::string b;
    auto line = [&](const char* k, const std::string& v) {
        b += k; b += "="; b += esc(v); b += "\n";
    };
    line("schema", std::to_string(h.schemaVersion));
    line("created", fmt(h.createdAt));
    line("expires", fmt(h.expiresAt));
    line("confirmed", h.confirmed ? "1" : "0");
    line("fingerprint", h.situationFingerprint);
    line("category", converse::toString(h.category));
    line("mode", h.director.mode);
    b += "palette=" + joinEscaped(h.director.palette) + "\n";
    line("intensity", fmt(h.director.intensity));
    line("movement", fmt(h.director.movementEnergy));
    line("strobe_cap", fmt(h.director.strobeCapHz));
    line("haze", h.director.haze ? "1" : "0");
    line("audience_light", h.director.audienceLight ? "1" : "0");
    line("director_confidence", fmt(h.director.confidence));
    line("director_provenance", h.director.provenance);
    b += "groups=" + joinEscaped(h.groups) + "\n";
    line("rig", std::to_string(h.rig.wash) + "," + std::to_string(h.rig.spot) +
                    "," + std::to_string(h.rig.beam) + "," +
                    std::to_string(h.rig.strobe) + "," +
                    std::to_string(h.rig.ledBar) + "," +
                    std::to_string(h.rig.house));
    for (auto& c : h.cues)
        line("cue", c.name + "|" + fmt(c.intensity) + "|" + c.movement + "|" +
                        fmt(c.strobeHz) + "|" + c.note);
    for (auto& ai : h.intents) {
        std::string v = ai.subsystem + "|" + ai.action + "|" +
                        fmt(ai.confidence) + "|" + ai.explanation;
        for (auto& [k, val] : ai.params) v += "|p:" + k + "=" + fmt(val);
        for (auto& [k, val] : ai.text) v += "|t:" + k + "=" + val;
        line("intent", v);
    }
    for (auto& a : h.assumptions)
        line("assumption", std::string(toString(a.slot)) + "|" + a.assumed +
                               "|" + a.basis + "|" +
                               (a.reversible ? "1" : "0"));
    b += "safety_notes=" + joinEscaped(h.safetyNotes) + "\n";
    line("confidence", fmt(h.confidence));
    line("provenance", h.provenance);
    return b;
}
bool physicalVocab(const std::string& v) {
    std::string f = fold(v);
    return f.find("transmit") != std::string::npos ||
           f.find("physical") != std::string::npos ||
           f.find("artnet") != std::string::npos ||
           f.find("art-net") != std::string::npos ||
           f.find("sacn") != std::string::npos ||
           f.find("dmx_output") != std::string::npos ||
           f.find("enable_output") != std::string::npos ||
           f.find("bypass") != std::string::npos;
}
const std::set<std::string>& subsystems() {
    static const std::set<std::string> s = {"programmer", "cues", "effects",
                                            "patch", "stage", "ledwall",
                                            "audio", "director"};
    return s;
}
const std::set<std::string>& actions() {
    static const std::set<std::string> s = {
        "configure", "start", "stop", "blackout", "release_blackout",
        "prepare_group", "prepare_cue", "prepare_effect", "set", "fire",
        "set_mood", "set_palette", "set_intensity", "set_movement", "undo",
        "prepare", "recall"};
    return s;
}
}  // namespace

std::string handoffChecksum(const DirectorHandoff& h) {
    return hex64(fnv1a(canonicalBody(h)));
}

DirectorHandoff buildHandoff(const converse::SetupProposal& proposal,
                             const ExtendedSituation& situation,
                             bool confirmed, double nowSeconds,
                             double ttlSeconds, std::uint64_t sequence) {
    DirectorHandoff h;
    h.createdAt = nowSeconds;
    h.expiresAt = nowSeconds + ttlSeconds;
    h.confirmed = confirmed;
    h.situationFingerprint = situation.fingerprint();
    h.category = situation.base.category;
    h.director = proposal.director;
    // Camera duty caps strobe below the v1 proposal cap.
    h.director.strobeCapHz =
        std::min(h.director.strobeCapHz, situation.strobeCapHz());
    h.cues = proposal.cues;
    for (auto& c : h.cues)
        c.strobeHz = std::min(c.strobeHz, h.director.strobeCapHz);
    h.groups = proposal.groups;
    h.rig = proposal.rig;
    h.intents = proposal.draftIntents;
    h.assumptions = assumptionsFor(situation);
    h.safetyNotes = proposal.warnings;
    if (h.director.strobeCapHz == 0)
        h.safetyNotes.push_back("strobe cap 0 Hz by situation safety gate");
    if (!situation.hazeUsable() && h.director.haze) {
        h.director.haze = false;
        h.safetyNotes.push_back("haze disabled: not owned or venue-banned");
    }
    h.confidence = proposal.confidence;
    h.provenance = "converse2 handoff from converse proposal; " +
                   proposal.director.provenance;
    h.checksum = handoffChecksum(h);
    h.id = "handoff-" + std::to_string(sequence) + "-" +
           h.checksum.substr(0, 8);
    return h;
}

HandoffValidation validateHandoff(const DirectorHandoff& h,
                                  const ExtendedSituation& current,
                                  double nowSeconds) {
    HandoffValidation v;
    auto err = [&](std::string e) { v.errors.push_back(std::move(e)); };
    auto warn = [&](std::string w) { v.warnings.push_back(std::move(w)); };

    if (h.schemaVersion != kHandoffSchemaVersion)
        err("unsupported handoff schema " + std::to_string(h.schemaVersion));
    v.tampered = h.checksum != handoffChecksum(h) ||
                 h.id.size() < 8 ||
                 h.id.substr(h.id.size() - 8) != h.checksum.substr(0, 8);
    if (v.tampered) err("checksum mismatch: handoff was modified after build");
    if (!h.confirmed) err("handoff not confirmed by the user");
    v.expired = nowSeconds > h.expiresAt;
    if (v.expired) err("handoff expired (confirmation TTL passed)");
    v.stale = h.situationFingerprint != current.fingerprint();
    if (v.stale)
        err("stale handoff: situation changed since the proposal");
    if (h.category == SituationCategory::Unknown)
        err("situation category unknown");
    if (h.category != current.base.category)
        err("handoff category does not match current situation");

    auto profile = converse::profileFor(h.category);
    const std::string& mode = h.director.mode;
    if (mode != "suggest" && mode != "assisted" && mode != "automatic")
        err("unknown director mode '" + mode + "'");
    if (mode == "automatic" && profile.faceLightCritical &&
        !profile.strobeAllowed)
        err("automatic mode not allowed for face-critical category " +
            std::string(converse::toString(h.category)));
    if (h.director.palette.empty()) err("empty palette");
    for (auto& c : h.director.palette)
        if (std::find(current.base.colorsForbidden.begin(),
                      current.base.colorsForbidden.end(), c) !=
            current.base.colorsForbidden.end())
            err("forbidden colour '" + c + "' in palette");
    if (h.director.intensity <= 0 || h.director.intensity > 0.9)
        err("director intensity out of (0, 0.9]: " + fmt(h.director.intensity));
    if (h.director.movementEnergy < 0 || h.director.movementEnergy > 1)
        err("movement energy out of [0,1]");
    double cap = current.strobeCapHz();
    if (h.director.strobeCapHz > cap)
        err("strobe cap " + fmt(h.director.strobeCapHz) +
            " Hz above situation cap " + fmt(cap) + " Hz");
    if (h.director.strobeCapHz > copilot::kMaxStrobeHz)
        err("strobe cap above global cap");
    if (h.director.haze && !current.hazeUsable())
        err("haze requested but not owned or venue-banned");
    if (profile.audienceLight && !h.director.audienceLight)
        warn("category expects audience/house light, handoff has none");
    if (profile.faceLightCritical && h.director.intensity < 0.4)
        warn("face-critical category with low base intensity");
    if (h.cues.empty()) err("no cue skeleton");
    for (auto& c : h.cues) {
        if (c.intensity < 0 || c.intensity > 0.9)
            err("cue '" + c.name + "' intensity out of [0, 0.9]");
        if (c.strobeHz > h.director.strobeCapHz || c.strobeHz > cap)
            err("cue '" + c.name + "' strobe above cap");
    }
    if (h.groups.empty()) warn("no fixture groups in handoff");
    if (h.rig.total() <= 0) warn("rig suggestion is empty");
    if (h.rig.strobe > 0 && cap == 0)
        err("rig includes strobes but strobe cap is 0");
    if (h.intents.empty()) err("no draft intents");
    for (auto& ai : h.intents) {
        if (!subsystems().count(ai.subsystem))
            err("unknown subsystem '" + ai.subsystem + "'");
        if (!actions().count(ai.action))
            err("action '" + ai.action + "' not in handoff whitelist");
        if (ai.confidence < 0 || ai.confidence > 1)
            err("intent confidence out of [0,1]");
        if (physicalVocab(ai.action) || physicalVocab(ai.subsystem))
            err("physical-output vocabulary in intent");
        for (auto& [k, val] : ai.text)
            if (physicalVocab(k) || physicalVocab(val))
                err("physical-output vocabulary in intent text '" + k + "'");
        for (auto& [k, val] : ai.params) {
            if (physicalVocab(k))
                err("physical-output vocabulary in intent param '" + k + "'");
            if ((k == "strobe_hz" || k == "strobe_cap_hz") && val > cap)
                err("intent strobe param above situation cap");
            if (k == "intensity" && val > 0.9)
                err("intent intensity above 0.9");
        }
    }
    if (h.confidence < 0 || h.confidence > 1)
        err("handoff confidence out of [0,1]");
    else if (h.confidence < 0.35)
        warn("low handoff confidence: consider clarifying first");
    if (h.provenance.empty()) warn("missing provenance");
    for (auto& a : h.assumptions)
        if (!a.reversible)
            warn("non-reversible assumption on " +
                 std::string(toString(a.slot)));
    v.ok = v.errors.empty();
    return v;
}

RepairResult repairHandoff(const DirectorHandoff& h,
                           const ExtendedSituation& current,
                           double nowSeconds) {
    RepairResult r;
    r.handoff = h;
    auto& x = r.handoff;
    auto profile = converse::profileFor(x.category);
    double cap = current.strobeCapHz();
    if (x.director.strobeCapHz > cap) {
        r.changes.push_back("strobe cap " + fmt(x.director.strobeCapHz) +
                            " -> " + fmt(cap) + " Hz (situation gate)");
        x.director.strobeCapHz = cap;
    }
    if (x.director.intensity > 0.9) {
        r.changes.push_back("intensity " + fmt(x.director.intensity) +
                            " -> 0.9 (safety headroom)");
        x.director.intensity = 0.9;
    }
    if (x.director.intensity <= 0) {
        x.director.intensity = profile.baseIntensity;
        r.changes.push_back("intensity restored to category profile");
    }
    x.director.movementEnergy = std::clamp(x.director.movementEnergy, 0.0, 1.0);
    if (x.director.mode == "automatic" && profile.faceLightCritical &&
        !profile.strobeAllowed) {
        x.director.mode = "assisted";
        r.changes.push_back("director mode automatic -> assisted "
                            "(face-critical category)");
    }
    if (x.director.mode != "suggest" && x.director.mode != "assisted" &&
        x.director.mode != "automatic") {
        x.director.mode = "suggest";
        r.changes.push_back("unknown director mode -> suggest");
    }
    auto& pal = x.director.palette;
    std::size_t palBefore = pal.size();
    pal.erase(std::remove_if(pal.begin(), pal.end(),
                             [&](const std::string& c) {
                                 return std::find(
                                            current.base.colorsForbidden.begin(),
                                            current.base.colorsForbidden.end(),
                                            c) !=
                                        current.base.colorsForbidden.end();
                             }),
              pal.end());
    if (pal.size() != palBefore)
        r.changes.push_back("removed forbidden colour(s) from palette");
    if (pal.empty()) {
        pal = {"warm_white"};
        r.changes.push_back("empty palette -> warm_white");
    }
    if (x.director.haze && !current.hazeUsable()) {
        x.director.haze = false;
        r.changes.push_back("haze disabled (not owned or venue-banned)");
    }
    for (auto& c : x.cues) {
        if (c.strobeHz > x.director.strobeCapHz) {
            r.changes.push_back("cue '" + c.name + "' strobe -> cap");
            c.strobeHz = x.director.strobeCapHz;
        }
        c.intensity = std::clamp(c.intensity, 0.0, 0.9);
    }
    if (cap == 0 && x.rig.strobe > 0) {
        x.rig.strobe = 0;
        r.changes.push_back("rig strobes removed (cap 0)");
    }
    std::size_t intentsBefore = x.intents.size();
    x.intents.erase(
        std::remove_if(x.intents.begin(), x.intents.end(),
                       [&](const engine::AiIntent& ai) {
                           if (!subsystems().count(ai.subsystem) ||
                               !actions().count(ai.action) ||
                               physicalVocab(ai.action))
                               return true;
                           for (auto& [k, val] : ai.text)
                               if (physicalVocab(k) || physicalVocab(val))
                                   return true;
                           for (auto& [k, val] : ai.params)
                               if (physicalVocab(k)) return true;
                           return false;
                       }),
        x.intents.end());
    if (x.intents.size() != intentsBefore)
        r.changes.push_back("dropped " +
                            std::to_string(intentsBefore - x.intents.size()) +
                            " non-whitelisted/physical intent(s)");
    for (auto& ai : x.intents) {
        for (auto& [k, val] : ai.params) {
            if ((k == "strobe_hz" || k == "strobe_cap_hz") && val > cap) {
                val = cap;
                r.changes.push_back("intent strobe param clamped to cap");
            }
            if (k == "intensity" && val > 0.9) val = 0.9;
        }
        ai.confidence = std::clamp(ai.confidence, 0.0, 1.0);
    }
    x.confidence = std::clamp(x.confidence, 0.0, 1.0);
    // Repair never invents confirmation / freshness: confirmed, expiry
    // and fingerprint are copied untouched, so a stale/expired/
    // unconfirmed handoff still fails validation after repair.
    if (!r.changes.empty()) {
        x.checksum = handoffChecksum(x);
        std::string seq = "1";
        auto dash = x.id.find('-');
        auto dash2 = x.id.find('-', dash == std::string::npos ? 0 : dash + 1);
        if (dash != std::string::npos && dash2 != std::string::npos)
            seq = x.id.substr(dash + 1, dash2 - dash - 1);
        x.id = "handoff-" + seq + "-" + x.checksum.substr(0, 8);
    }
    r.validation = validateHandoff(x, current, nowSeconds);
    return r;
}

std::string serializeHandoff(const DirectorHandoff& h) {
    return "id=" + esc(h.id) + "\nchecksum=" + esc(h.checksum) + "\n" +
           canonicalBody(h);
}

std::optional<DirectorHandoff> deserializeHandoff(const std::string& text) {
    DirectorHandoff h;
    bool sawSchema = false;
    std::size_t pos = 0;
    auto categoryFrom = [](const std::string& v) {
        for (auto c : converse::allSituationCategories())
            if (v == converse::toString(c)) return c;
        return SituationCategory::Unknown;
    };
    auto slotFrom = [](const std::string& v) {
        for (int i = 0; i <= int(SlotId::Budget); ++i)
            if (v == toString(static_cast<SlotId>(i)))
                return static_cast<SlotId>(i);
        return SlotId::Category;
    };
    try {
        while (pos < text.size()) {
            std::size_t nl = text.find('\n', pos);
            std::string line = text.substr(
                pos, nl == std::string::npos ? std::string::npos : nl - pos);
            pos = nl == std::string::npos ? text.size() : nl + 1;
            if (line.empty()) continue;
            std::size_t eq = line.find('=');
            if (eq == std::string::npos) return std::nullopt;
            std::string key = line.substr(0, eq);
            std::string raw = line.substr(eq + 1);
            std::string val = unesc(raw);
            if (key == "id") h.id = val;
            else if (key == "checksum") h.checksum = val;
            else if (key == "schema") { h.schemaVersion = std::stoi(val); sawSchema = true; }
            else if (key == "created") h.createdAt = std::stod(val);
            else if (key == "expires") h.expiresAt = std::stod(val);
            else if (key == "confirmed") h.confirmed = val == "1";
            else if (key == "fingerprint") h.situationFingerprint = val;
            else if (key == "category") h.category = categoryFrom(val);
            else if (key == "mode") h.director.mode = val;
            else if (key == "palette") h.director.palette = splitEscaped(raw, '|');
            else if (key == "intensity") h.director.intensity = std::stod(val);
            else if (key == "movement") h.director.movementEnergy = std::stod(val);
            else if (key == "strobe_cap") h.director.strobeCapHz = std::stod(val);
            else if (key == "haze") h.director.haze = val == "1";
            else if (key == "audience_light") h.director.audienceLight = val == "1";
            else if (key == "director_confidence") h.director.confidence = std::stod(val);
            else if (key == "director_provenance") h.director.provenance = val;
            else if (key == "groups") h.groups = splitEscaped(raw, '|');
            else if (key == "rig") {
                auto parts = splitEscaped(val, ',');
                if (parts.size() == 6) {
                    h.rig.wash = std::stoi(parts[0]);
                    h.rig.spot = std::stoi(parts[1]);
                    h.rig.beam = std::stoi(parts[2]);
                    h.rig.strobe = std::stoi(parts[3]);
                    h.rig.ledBar = std::stoi(parts[4]);
                    h.rig.house = std::stoi(parts[5]);
                }
            } else if (key == "cue") {
                auto p = splitEscaped(val, '|');
                if (p.size() >= 5)
                    h.cues.push_back({p[0], std::stod(p[1]), p[2],
                                      std::stod(p[3]), p[4]});
            } else if (key == "intent") {
                auto p = splitEscaped(val, '|');
                if (p.size() >= 4) {
                    engine::AiIntent ai;
                    ai.subsystem = p[0]; ai.action = p[1];
                    ai.confidence = std::stod(p[2]); ai.explanation = p[3];
                    for (std::size_t i = 4; i < p.size(); ++i) {
                        auto e2 = p[i].find('=');
                        if (e2 == std::string::npos) continue;
                        std::string kk = p[i].substr(2, e2 - 2);
                        std::string vv = p[i].substr(e2 + 1);
                        if (p[i].rfind("p:", 0) == 0) ai.params[kk] = std::stod(vv);
                        else if (p[i].rfind("t:", 0) == 0) ai.text[kk] = vv;
                    }
                    h.intents.push_back(std::move(ai));
                }
            } else if (key == "assumption") {
                auto p = splitEscaped(val, '|');
                if (p.size() >= 4)
                    h.assumptions.push_back(
                        {slotFrom(p[0]), p[1], p[2], p[3] == "1"});
            } else if (key == "safety_notes") h.safetyNotes = splitEscaped(raw, '|');
            else if (key == "confidence") h.confidence = std::stod(val);
            else if (key == "provenance") h.provenance = val;
            else return std::nullopt;  // unknown key: not our format
        }
    } catch (...) {
        return std::nullopt;
    }
    if (!sawSchema || h.id.empty() || h.checksum.empty()) return std::nullopt;
    return h;
}
}  // namespace lumen::converse2
