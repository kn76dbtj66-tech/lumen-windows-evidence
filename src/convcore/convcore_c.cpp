// S41.01 conversational core C ABI demo (rule-based model, demo only).
#include "lumen/convcore/convcore.hpp"

using namespace lumen::convcore;

extern "C" {
// 7 values: full dialogue flow, clarification flow, context fill,
// ambiguous-target clarification, Director handoff, codec round-trip,
// history turn count of the main session.
int lumen_convcore_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;

    DialogueCore core;
    bool flow = core.submit_utterance(
                    "intent:set_intensity target:wash1 value:80 "
                    "situation:chorus") &&
                core.state() == DialogueState::Confirming && core.confirm() &&
                core.state() == DialogueState::Applying && core.apply_done() &&
                core.state() == DialogueState::Idle &&
                core.context().last_situation == "chorus";

    DialogueCore clar;
    bool clarification =
        clar.submit_utterance("intent:set_intensity target:beam2") &&
        clar.clarification().reason == ClarificationReason::MissingSlot &&
        clar.answer_clarification("55") && clar.evaluate() &&
        clar.state() == DialogueState::Confirming;

    bool context_fill =
        core.submit_utterance("intent:set_color color:cyan") &&
        core.state() == DialogueState::Confirming &&
        core.pending_intent().find(SlotKind::Target) &&
        core.pending_intent().find(SlotKind::Target)->value == "wash1" &&
        core.pending_intent().find(SlotKind::Target)->source ==
            SlotSource::Context;
    if (context_fill) context_fill = core.confirm() && core.apply_done();

    DialogueCore amb;
    bool ambiguous =
        amb.submit_utterance("intent:set_intensity target:wash1|wash2 value:40") &&
        amb.clarification().reason == ClarificationReason::AmbiguousTarget &&
        amb.answer_clarification("wash2") && amb.evaluate() &&
        amb.state() == DialogueState::Confirming;

    bool handoff = core.request_handoff("demo") &&
                   core.mode() == Mode::Director && core.handoff().pending &&
                   core.acknowledge_handoff() &&
                   core.return_to_conversational() &&
                   core.mode() == Mode::Conversational;

    DialogueCore restored;
    bool codec = DialogueCore::decode(core.encode(), restored) &&
                 restored.encode() == core.encode() &&
                 restored.context() == core.context();

    out[0] = flow ? 1 : 0;
    out[1] = clarification ? 1 : 0;
    out[2] = context_fill ? 1 : 0;
    out[3] = ambiguous ? 1 : 0;
    out[4] = handoff ? 1 : 0;
    out[5] = codec ? 1 : 0;
    out[6] = static_cast<double>(core.history().size());
    return 7;
}
}
