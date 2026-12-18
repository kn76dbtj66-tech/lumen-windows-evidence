// converse12: epistemic modality & certainty calibration.
// Certo / probabilmente / forse / dubito / non sono sicuro, with
// hedges, boosters and conflict detection. Low certainty at high
// stakes demands confirmation; "sei sicuro?" asserts nothing.
#include "lumen/converse12/converse12.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::converse12 {
namespace {

struct Marker {
    const char* phrase;
    double certainty;
    bool hedge;
    bool booster;
};

}  // namespace

ModalityReport analyzeModality(const std::string& text, double stakes) {
    ModalityReport r;
    std::string f = foldText(text);
    std::string t = trim(f);
    r.isQuestion = !t.empty() && t.back() == '?';

    // Negated certainty first: it contains the booster words.
    bool negated = containsPhrase(f, "non sono sicuro") ||
                   containsPhrase(f, "non sono sicura") ||
                   containsPhrase(f, "non ne sono sicuro") ||
                   containsPhrase(f, "not sure") ||
                   containsPhrase(f, "non credo") ||
                   containsPhrase(f, "i don't think") ||
                   containsPhrase(f, "non penso");
    if (negated) {
        r.negatedCertainty = true;
        r.hedged = true;
        r.markers.emplace_back("non sono sicuro");
    }

    static const Marker kMarkers[] = {
        {"certamente", 0.97, false, true},
        {"sicuramente", 0.95, false, true},
        {"di sicuro", 0.95, false, true},
        {"definitely", 0.97, false, true},
        {"certainly", 0.96, false, true},
        {"sono sicuro", 0.93, false, true},
        {"sono sicura", 0.93, false, true},
        {"i'm sure", 0.93, false, true},
        {"certo", 0.92, false, true},
        {"sicuro", 0.90, false, true},
        {"deve essere", 0.85, false, false},
        {"must be", 0.85, false, false},
        {"probabilmente", 0.75, true, false},
        {"probably", 0.75, true, false},
        {"likely", 0.72, true, false},
        {"credo", 0.65, true, false},
        {"penso", 0.63, true, false},
        {"i think", 0.65, true, false},
        {"secondo me", 0.62, true, false},
        {"sembra", 0.60, true, false},
        {"seems", 0.60, true, false},
        {"pare", 0.58, true, false},
        {"forse", 0.50, true, false},
        {"maybe", 0.50, true, false},
        {"perhaps", 0.50, true, false},
        {"potrebbe", 0.45, true, false},
        {"might", 0.45, true, false},
        {"could be", 0.45, true, false},
        {"possibile", 0.42, true, false},
        {"possible", 0.42, true, false},
        {"dubito", 0.28, true, false},
        {"unlikely", 0.25, true, false},
        {"improbabile", 0.22, true, false},
        {"impossibile", 0.05, false, true},
        {"impossible", 0.05, false, true},
    };

    // Consumed-span matching: "sono sicuro" must not also fire
    // "sicuro", "non sono sicuro" must not fire either.
    std::string work = f;
    if (negated) {
        for (const char* p : {"non sono sicuro", "non sono sicura",
                              "non ne sono sicuro", "not sure",
                              "non credo", "i don't think", "non penso"}) {
            std::size_t pos = work.find(p);
            if (pos != std::string::npos)
                for (std::size_t i = pos; i < pos + std::string(p).size();
                     ++i)
                    work[i] = ' ';
        }
    }
    std::vector<double> values;
    if (negated) values.push_back(0.38);
    for (const auto& mk : kMarkers) {
        if (containsPhrase(work, mk.phrase)) {
            values.push_back(mk.certainty);
            r.markers.emplace_back(mk.phrase);
            if (mk.hedge) r.hedged = true;
            if (mk.booster) r.booster = true;
            std::size_t pos = work.find(mk.phrase);
            if (pos != std::string::npos)
                for (std::size_t i = pos;
                     i < pos + std::string(mk.phrase).size(); ++i)
                    work[i] = ' ';
        }
    }

    if (values.empty()) {
        r.certainty = 0.5;
        r.level = Certainty::Unknown;
    } else {
        double lo = *std::min_element(values.begin(), values.end());
        double hi = *std::max_element(values.begin(), values.end());
        double sum = 0;
        for (double v : values) sum += v;
        r.certainty = sum / static_cast<double>(values.size());
        // A booster and a strong hedge in one utterance do not
        // average into knowledge: flag the conflict.
        r.conflicting = (hi - lo) >= 0.4;
        if (r.certainty >= 0.85) r.level = Certainty::Certain;
        else if (r.certainty >= 0.62) r.level = Certainty::Probable;
        else if (r.certainty >= 0.38) r.level = Certainty::Possible;
        else r.level = Certainty::Doubtful;
    }
    if (r.isQuestion && r.markers.empty()) {
        // "Sei sicuro?" asks about certainty; it asserts none.
        r.level = Certainty::Unknown;
        r.certainty = 0.5;
    }
    r.requiresConfirmation =
        stakes >= 0.7 && !values.empty() && r.certainty < 0.7;
    if (r.conflicting && stakes >= 0.5) r.requiresConfirmation = true;
    return r;
}

}  // namespace lumen::converse12
