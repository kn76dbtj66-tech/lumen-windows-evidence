#include "lumen/convui/convui.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, std::string_view expression, int line) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void test_history_and_clock() {
    lumen::convui::Session session(2);
    CHECK(session.add_message(lumen::convui::Role::User, "one"));
    session.advance_clock(5);
    CHECK(session.add_message(lumen::convui::Role::Assistant, "two"));
    session.advance_clock(3);
    CHECK(session.add_message(lumen::convui::Role::User, "three"));
    CHECK(session.messages().size() == 2U);
    CHECK(session.messages()[0].text == "two");
    CHECK(session.messages()[0].time_ms == 5U);
    CHECK(session.messages()[1].text == "three");
    CHECK(session.messages()[1].time_ms == 8U);
}

void test_streaming_virtual_clock() {
    lumen::convui::Session session;
    session.advance_clock(100);
    CHECK(session.begin_streaming());
    CHECK(session.queue_stream_token("Hel", 10));
    CHECK(session.queue_stream_token("lo", 20));
    CHECK(session.stream_buffer().empty());
    session.advance_clock(10);
    CHECK(session.stream_buffer() == "Hel");
    session.advance_clock(9);
    CHECK(session.stream_buffer() == "Hel");
    session.advance_clock(1);
    CHECK(session.stream_buffer() == "Hello");
    CHECK(session.finish_streaming());
    CHECK(session.state() == lumen::convui::SessionState::Ready);
    CHECK(session.messages().size() == 1U);
    CHECK(session.messages().back().text == "Hello");
    CHECK(session.messages().back().time_ms == 120U);
    CHECK(!session.queue_stream_token("late"));
}

void test_suggestions_and_diff_cards() {
    lumen::convui::Session session;
    CHECK(session.add_message(lumen::convui::Role::User, "Inspect fixture 4"));
    const auto suggestions = session.generate_suggestions();
    CHECK(suggestions.size() == 3U);
    CHECK(suggestions[0].label == "Review fixture status");
    CHECK(suggestions[1].prompt == "Check fixture assignments for conflicts");

    lumen::convui::DiffCard card;
    card.id = "patch-1";
    card.title = "Fixture address";
    card.summary = "Move fixture to the next address";
    card.before = "Address 10";
    card.after = "Address 11";
    CHECK(session.add_diff(card));
    CHECK(!session.add_diff(card));
    CHECK(session.resolve_diff("patch-1", true));
    CHECK(session.diffs()[0].state == lumen::convui::DiffState::Accepted);
    CHECK(!session.resolve_diff("patch-1", false));
    CHECK(!session.resolve_diff("missing", false));
}

void test_accessibility_focus() {
    lumen::convui::Session session;
    CHECK(session.add_message(lumen::convui::Role::User, "Review cue timing"));
    lumen::convui::DiffCard card;
    card.id = "cue-change";
    card.title = "Cue timing";
    CHECK(session.add_diff(card));

    const auto nodes = session.accessibility_nodes();
    CHECK(nodes.size() == 7U); // coordinator fix: 1 msg + 3 chips + diff card/accept/reject
    CHECK(nodes[0].label == "user: Review cue timing");
    const auto order = session.focus_order();
    CHECK(order.size() == 5U);
    CHECK(order[0] == "suggestion-0");
    CHECK(order[3] == "diff-cue-change-accept");
    CHECK(session.move_focus(1));
    CHECK(session.focused_id() == "suggestion-0");
    CHECK(session.move_focus(1));
    CHECK(session.focused_id() == "suggestion-1");
    CHECK(session.set_focus("diff-cue-change-reject"));
    CHECK(!session.set_focus("message-0"));
    CHECK(session.move_focus(1));
    CHECK(session.focused_id() == "suggestion-0");
}

void test_error_and_degraded_states() {
    lumen::convui::Session session;
    CHECK(session.begin_streaming());
    CHECK(session.queue_stream_token("partial"));
    session.set_error("local model unavailable");
    CHECK(session.state() == lumen::convui::SessionState::Error);
    CHECK(session.stream_buffer() == "partial");
    CHECK(session.pending_token_count() == 0U);
    CHECK(!session.begin_streaming());
    CHECK(session.recover());
    CHECK(session.state() == lumen::convui::SessionState::Ready);
    CHECK(session.stream_buffer().empty());

    session.set_degraded("using deterministic suggestions");
    CHECK(session.state() == lumen::convui::SessionState::Degraded);
    CHECK(session.error_message() == "using deterministic suggestions");
    CHECK(session.accessibility_nodes()[0].label ==
          "Degraded: using deterministic suggestions");
    CHECK(session.recover());
}

void test_persistence_round_trip() {
    lumen::convui::Session original(2);
    CHECK(original.add_message(lumen::convui::Role::User,
                               "Fixture said \"hello\"\nnext line"));
    CHECK(original.add_message(lumen::convui::Role::Assistant, "Noted"));
    lumen::convui::DiffCard card;
    card.id = "quote";
    card.title = "Quoted text";
    card.summary = "Keep \"quoted\" text";
    card.before = "old\nvalue";
    card.after = "new value";
    CHECK(original.add_diff(card));
    CHECK(original.set_focus("suggestion-1"));

    const std::string encoded = original.serialize();
    lumen::convui::Session restored;
    CHECK(restored.deserialize(encoded));
    CHECK(restored.history_cap() == 2U);
    CHECK(restored.messages().size() == 2U);
    CHECK(restored.messages()[0].text == "Fixture said \"hello\"\nnext line");
    CHECK(restored.diffs().size() == 1U);
    CHECK(restored.diffs()[0].summary == "Keep \"quoted\" text");
    CHECK(restored.focused_id() == "suggestion-1");

    const std::string before_bad_load = restored.serialize();
    CHECK(!restored.deserialize("{broken"));
    CHECK(restored.serialize() == before_bad_load);
}

void test_streaming_persistence() {
    lumen::convui::Session original;
    CHECK(original.begin_streaming());
    CHECK(original.queue_stream_token("A", 5));
    CHECK(original.queue_stream_token("B", 10));
    original.advance_clock(5);
    CHECK(original.stream_buffer() == "A");

    lumen::convui::Session restored;
    CHECK(restored.deserialize(original.serialize()));
    CHECK(restored.state() == lumen::convui::SessionState::Streaming);
    CHECK(restored.stream_buffer() == "A");
    CHECK(restored.pending_token_count() == 1U);
    restored.advance_clock(5);
    CHECK(restored.stream_buffer() == "AB");
    CHECK(restored.finish_streaming());
    CHECK(restored.messages().back().text == "AB");
}

}  // namespace

int main() {
    test_history_and_clock();
    test_streaming_virtual_clock();
    test_suggestions_and_diff_cards();
    test_accessibility_focus();
    test_error_and_degraded_states();
    test_persistence_round_trip();
    test_streaming_persistence();

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}
