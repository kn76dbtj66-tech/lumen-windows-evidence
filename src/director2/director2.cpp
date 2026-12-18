#include "lumen/director2/director2.hpp"

namespace lumen::director2 {

Preview previewIntent(const Situation& s, const TasteProfile& taste,
                      const OperatorState& op, SafetyEnvelope& envelope,
                      const StageAdapter2& adapter,
                      const std::vector<Fixture2>& fixtures,
                      std::int64_t nowMs, SituationTracker* tracker) {
    Preview p;
    p.kind = tracker ? tracker->update(s) : classify(s);
    p.requested = decideIntent(s, p.kind, taste);
    p.guarded = envelope.apply(p.requested, op, nowMs, s.atMs);
    p.commands = adapter.translate(p.guarded.intent, fixtures, s.beatPhase);
    p.explanation = explainIntent(p.requested) + " " + explainGuarded(p.guarded);
    return p;
}

} // namespace lumen::director2
