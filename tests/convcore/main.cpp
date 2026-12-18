#include "lumen/convcore/convcore.hpp"

#include <cmath>
#include <iostream>

namespace {
int checks = 0;
int passed = 0;
#define CHECK(...) do { \
    ++checks; \
    if ((__VA_ARGS__)) { ++passed; } \
    else std::cerr << "FAIL line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; \
} while (false)
}  // namespace

int main() {
    using namespace lumen::convcore;

    // Names / transitions / required slots.
    CHECK(state_name(DialogueState::Confirming) == "confirming");
    CHECK(intent_name(IntentKind::SetIntensity) == "set_intensity");
    CHECK(slot_name(SlotKind::Cue) == "cue");
    CHECK(mode_name(Mode::Director) == "director");
    CHECK(intent_from_name("recall_cue") == IntentKind::RecallCue);
    CHECK(!intent_from_name("nonsense"));
    CHECK(is_valid_transition(DialogueState::Idle, DialogueState::Listening));
    CHECK(is_valid_transition(DialogueState::Thinking, DialogueState::Listening));
    CHECK(!is_valid_transition(DialogueState::Idle, DialogueState::Applying));
    CHECK(!is_valid_transition(DialogueState::Applying, DialogueState::Listening));
    CHECK(required_slots(IntentKind::SetColor).size() == 2);
    CHECK(required_slots(IntentKind::Blackout).empty());

    // Rule-based parse: tags, keywords (EN/IT), colour, number, unknown.
    const Intent tagged = parse_rule_based(
        "intent:set_intensity target:wash1 value:80 situation:chorus conf:0.9");
    CHECK(tagged.kind == IntentKind::SetIntensity && tagged.complete());
    CHECK(tagged.find(SlotKind::Value)->numeric == 80.0);
    CHECK(tagged.confidence == 0.9);
    const Intent kw = parse_rule_based("alza intensita 65");
    CHECK(kw.kind == IntentKind::SetIntensity);
    CHECK(kw.find(SlotKind::Value) && kw.find(SlotKind::Value)->numeric == 65.0);
    CHECK(!kw.complete());  // target still missing
    const Intent colour = parse_rule_based("colore rosso");
    CHECK(colour.kind == IntentKind::SetColor);
    CHECK(colour.find(SlotKind::Color)->value == "red");
    CHECK(parse_rule_based("blackout").kind == IntentKind::Blackout);
    CHECK(parse_rule_based("richiama cue 12").find(SlotKind::Cue)->numeric == 12.0);
    const Intent unknown = parse_rule_based("blah blah");
    CHECK(unknown.kind == IntentKind::Unknown && unknown.confidence < 0.6);

    // Happy path state machine + context memory update.
    DialogueCore core;
    CHECK(core.state() == DialogueState::Idle);
    CHECK(!core.confirm());  // invalid from idle
    CHECK(core.submit_utterance(
        "intent:set_intensity target:wash1 value:80 situation:chorus"));
    CHECK(core.state() == DialogueState::Confirming);
    CHECK(core.confirm() && core.state() == DialogueState::Applying);
    CHECK(core.apply_done() && core.state() == DialogueState::Idle);
    CHECK(core.context().last_situation == "chorus");
    CHECK(core.context().last_selection == "wash1");
    CHECK(core.context().applied_count == 1);
    CHECK(core.history().size() == 2);

    // Context fills a missing target on the next turn.
    CHECK(core.submit_utterance("intent:set_color color:cyan"));
    CHECK(core.state() == DialogueState::Confirming);
    const Slot* filled = core.pending_intent().find(SlotKind::Target);
    CHECK(filled && filled->value == "wash1" &&
          filled->source == SlotSource::Context);
    CHECK(core.reject() && core.state() == DialogueState::Idle);

    // Clarification: missing value, invalid answer, then valid answer.
    DialogueCore clar;
    CHECK(clar.submit_utterance("intent:set_intensity target:beam2"));
    CHECK(clar.state() == DialogueState::Listening);
    CHECK(clar.clarification().reason == ClarificationReason::MissingSlot);
    CHECK(clar.clarification().question_tag == "missing_value");
    CHECK(!clar.answer_clarification(""));
    CHECK(clar.clarification().attempts == 1);
    CHECK(clar.answer_clarification("55"));
    CHECK(clar.state() == DialogueState::Thinking);
    CHECK(clar.evaluate() && clar.state() == DialogueState::Confirming);
    const Slot* value = clar.pending_intent().find(SlotKind::Value);
    CHECK(value && value->numeric == 55.0 &&
          value->source == SlotSource::Clarification);
    CHECK(clar.cancel() && clar.state() == DialogueState::Idle);

    // Clarification exhaustion aborts cleanly.
    DialogueCore exhaust;
    CHECK(exhaust.submit_utterance("intent:recall_cue"));
    CHECK(exhaust.clarification().missing_slot == SlotKind::Cue);
    CHECK(!exhaust.answer_clarification(""));
    CHECK(!exhaust.answer_clarification(""));
    CHECK(!exhaust.answer_clarification(""));
    CHECK(exhaust.state() == DialogueState::Idle);
    CHECK(exhaust.last_error() == "clarification_exhausted");
    CHECK(!exhaust.clarification().active());

    // Ambiguous target clarification with options.
    DialogueCore amb;
    CHECK(amb.submit_utterance("intent:set_intensity target:wash1|wash2 value:40"));
    CHECK(amb.clarification().reason == ClarificationReason::AmbiguousTarget);
    CHECK(amb.clarification().options.size() == 2);
    CHECK(!amb.answer_clarification("beam9"));  // not an option
    CHECK(amb.answer_clarification("wash2"));
    CHECK(amb.evaluate() && amb.state() == DialogueState::Confirming);
    CHECK(amb.pending_intent().find(SlotKind::Target)->value == "wash2");

    // Low confidence clarification: yes proceeds, no aborts.
    DialogueCore low;
    CHECK(low.submit_utterance(
        "intent:set_intensity target:wash1 value:10 conf:0.4"));
    CHECK(low.clarification().reason == ClarificationReason::LowConfidence);
    CHECK(low.answer_clarification("yes"));
    CHECK(low.evaluate() && low.state() == DialogueState::Confirming);
    DialogueCore low_no;
    CHECK(low_no.submit_utterance("intent:blackout conf:0.2"));
    CHECK(low_no.answer_clarification("no"));
    CHECK(low_no.state() == DialogueState::Idle);

    // Unknown intent clarification picks an intent, then asks for slots.
    DialogueCore unk;
    CHECK(unk.submit_utterance("blah blah"));
    CHECK(unk.clarification().reason == ClarificationReason::UnknownIntent);
    CHECK(unk.answer_clarification("blackout"));
    CHECK(unk.evaluate() && unk.state() == DialogueState::Confirming);
    CHECK(unk.pending_intent().kind == IntentKind::Blackout);

    // Listening timeout + settings validation.
    DialogueCore timed;
    CHECK(timed.set_listening_timeout_s(5.0));
    CHECK(!timed.set_listening_timeout_s(0.0));
    CHECK(!timed.set_confidence_threshold(1.5));
    CHECK(timed.start_listening());
    CHECK(timed.tick(3.0) && timed.state() == DialogueState::Listening);
    CHECK(timed.tick(3.0) && timed.state() == DialogueState::Idle);
    CHECK(timed.last_error() == "listening_timeout");
    CHECK(!timed.tick(-1.0));

    // Handoff to Director mode (direct) + acknowledge + return.
    DialogueCore hand;
    CHECK(hand.submit_utterance(
        "intent:set_intensity target:front value:70 situation:verse"));
    CHECK(hand.confirm() && hand.apply_done());
    CHECK(hand.request_handoff("operator_request"));
    CHECK(hand.mode() == Mode::Director && hand.handoff().pending);
    CHECK(hand.handoff().carried.find(SlotKind::Selection)->value == "front");
    CHECK(hand.handoff().carried.find(SlotKind::Situation)->value == "verse");
    CHECK(!hand.start_listening());  // not conversational anymore
    CHECK(hand.acknowledge_handoff() && hand.handoff().acknowledged);
    CHECK(hand.return_to_conversational());
    CHECK(hand.mode() == Mode::Conversational);
    CHECK(hand.start_listening() && hand.cancel());

    // Handoff via intent apply.
    DialogueCore hand2;
    CHECK(hand2.submit_utterance("intent:handoff_director"));
    CHECK(hand2.confirm() && hand2.apply_done());
    CHECK(hand2.mode() == Mode::Director && hand2.handoff().pending);

    // Apply failure keeps context untouched.
    DialogueCore fail;
    CHECK(fail.submit_utterance("intent:set_intensity target:x value:1"));
    CHECK(fail.confirm() && fail.apply_done(false));
    CHECK(fail.context().applied_count == 0);
    CHECK(fail.last_error() == "apply_failed");

    // Encode/decode round-trip mid-clarification, escaping included.
    DialogueCore session;
    CHECK(session.submit_utterance(
        "intent:set_intensity target:wash|beam value:33 situation:pre|chorus"));
    CHECK(session.clarification().active());
    DialogueCore restored;
    CHECK(DialogueCore::decode(session.encode(), restored));
    CHECK(restored.state() == session.state());
    CHECK(restored.clarification() == session.clarification());
    CHECK(restored.pending_intent() == session.pending_intent());
    CHECK(restored.history() == session.history());
    CHECK(restored.encode() == session.encode());
    CHECK(restored.answer_clarification("beam"));
    CHECK(restored.evaluate() && restored.state() == DialogueState::Confirming);

    // Decode rejects garbage / tampered values, leaves output untouched.
    DialogueCore guard;
    CHECK(guard.submit_utterance("intent:blackout"));
    const std::string before = guard.encode();
    CHECK(!DialogueCore::decode("nope", guard));
    CHECK(!DialogueCore::decode("LUMEN-CONVCORE-1\nstate=99\n", guard));
    std::string tampered = before;
    const std::size_t pos = tampered.find("threshold=");
    tampered.replace(pos, std::string("threshold=0.59999999999999998").size(),
                     "threshold=7");
    CHECK(!DialogueCore::decode(tampered, guard));
    CHECK(guard.encode() == before);

    // Reset keeps settings, clears session.
    DialogueCore rst;
    CHECK(rst.set_confidence_threshold(0.8));
    CHECK(rst.submit_utterance("intent:blackout conf:0.9"));
    rst.reset();
    CHECK(rst.state() == DialogueState::Idle && rst.history().empty());
    CHECK(std::abs(rst.confidence_threshold() - 0.8) < 1e-12);

    std::cout << (passed == checks ? "CHECK PASS " : "CHECK FAIL ") << passed
              << '/' << checks << '\n';
    return passed == checks ? 0 : 1;
}
