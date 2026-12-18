#pragma once
// Umbrella header + the composed pipeline (preview = AI suggest/preview
// hook; rendering the granted commands is the caller's virtual output).
#include "lumen/director2/common.hpp"
#include "lumen/director2/intent.hpp"
#include "lumen/director2/safety_envelope.hpp"
#include "lumen/director2/situation.hpp"
#include "lumen/director2/zones.hpp"

namespace lumen::director2 {

// AI hooks (read/preview): one-call dry run of decide -> envelope ->
// adapter with explanations, applying nothing anywhere.
struct Preview {
    SituationKind kind = SituationKind::Unknown;
    Intent requested;
    GuardedIntent guarded;
    std::vector<FixtureCommand2> commands;
    std::string explanation;
};

// Full dry-run pipeline. `tracker` supplies hysteresis; pass nullptr for
// a stateless classify(). Nothing is output anywhere — demo/virtual only.
Preview previewIntent(const Situation& s, const TasteProfile& taste,
                      const OperatorState& op, SafetyEnvelope& envelope,
                      const StageAdapter2& adapter,
                      const std::vector<Fixture2>& fixtures,
                      std::int64_t nowMs, SituationTracker* tracker = nullptr);

} // namespace lumen::director2
