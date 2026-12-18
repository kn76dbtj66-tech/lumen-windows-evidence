#include "lumen/voiceconv/voiceconv.hpp"

#include <iostream>
#include <string>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++checks;                                                               \
        if (!(condition)) {                                                     \
            ++failures;                                                         \
            std::cerr << "CHECK FAIL line " << __LINE__ << ": " #condition     \
                      << '\n';                                                  \
        }                                                                       \
    } while (false)

using lumen::voiceconv::Config;
using lumen::voiceconv::Outcome;
using lumen::voiceconv::Session;
using lumen::voiceconv::State;
using lumen::voiceconv::TickResult;

void test_push_to_talk_and_queue() {
    Session session;

    CHECK(session.state() == State::Idle);
    CHECK(!session.release_to_talk("ignored", false, 0));
    CHECK(session.press_to_talk(0));
    CHECK(!session.press_to_talk(1));
    CHECK(session.release_to_talk("set level to 25", false, 2));
    CHECK(session.state() == State::Queued);
    CHECK(session.queued().size() == 1);
    CHECK(session.press_to_talk(3));
    CHECK(session.release_to_talk("turn on fixture", true, 4));
    CHECK(session.queued().size() == 2);
    CHECK(session.begin_next(5));
    CHECK(session.state() == State::Processing);
    CHECK(session.current() != nullptr);
    CHECK(session.current()->transcript == "set level to 25");
    CHECK(session.complete_current());
    CHECK(session.state() == State::Queued);
    CHECK(session.begin_next(6));
    CHECK(session.state() == State::AwaitingConfirmation);
    CHECK(session.confirm(false, 7));
    CHECK(session.state() == State::Completed);
    CHECK(session.history().size() == 2);
    CHECK(session.history()[0].outcome == Outcome::Completed);
    CHECK(session.history()[1].outcome == Outcome::Rejected);
}

void test_confirmation_and_timeout_reprompt() {
    Session accepted(Config{20, 100, 0});
    CHECK(accepted.press_to_talk(0));
    CHECK(accepted.release_to_talk("apply risky intent", true, 1));
    CHECK(accepted.begin_next(2));
    CHECK(accepted.state() == State::AwaitingConfirmation);
    CHECK(accepted.confirm(true, 3));
    CHECK(accepted.state() == State::Processing);
    CHECK(accepted.current() != nullptr);
    CHECK(accepted.current()->confirmed);
    CHECK(accepted.complete_current());
    CHECK(accepted.history().back().outcome == Outcome::Completed);
    CHECK(accepted.history().back().utterance.confirmed);

    Session timed_out(Config{10, 100, 1});
    CHECK(timed_out.press_to_talk(0));
    CHECK(timed_out.release_to_talk("risky intent", true, 1));
    CHECK(timed_out.begin_next(2));
    CHECK(timed_out.tick(11) == TickResult::None);
    CHECK(timed_out.tick(12) == TickResult::ConfirmationReprompted);
    CHECK(timed_out.reprompt_count() == 1);
    CHECK(timed_out.tick(21) == TickResult::None);
    CHECK(timed_out.tick(22) == TickResult::ConfirmationTimedOut);
    CHECK(timed_out.state() == State::TimedOut);
    CHECK(timed_out.history().back().outcome == Outcome::TimedOut);
}

void test_barge_in_and_listening_timeout() {
    Session session(Config{50, 50, 0});
    CHECK(session.press_to_talk(0));
    CHECK(session.release_to_talk("pending risky intent", true, 1));
    CHECK(session.begin_next(2));
    CHECK(session.state() == State::AwaitingConfirmation);
    CHECK(session.press_to_talk(3));
    CHECK(session.state() == State::Listening);
    CHECK(session.history().size() == 1);
    CHECK(session.history().back().outcome == Outcome::Interrupted);
    CHECK(session.release_to_talk("new utterance", false, 4));
    CHECK(session.begin_next(5));
    CHECK(session.complete_current());
    CHECK(session.history().back().outcome == Outcome::Completed);

    Session listening(Config{10, 5, 1});
    CHECK(listening.press_to_talk(100));
    CHECK(listening.tick(104) == TickResult::None);
    CHECK(listening.tick(105) == TickResult::ListeningTimedOut);
    CHECK(listening.state() == State::TimedOut);
    CHECK(!listening.release_to_talk("too late", false, 106));
}

void test_encode_decode() {
    Session session(Config{20, 100, 1});
    CHECK(session.press_to_talk(0));
    CHECK(session.release_to_talk("first safe turn", false, 1));
    CHECK(session.press_to_talk(2));
    CHECK(session.release_to_talk("risky turn", true, 3));
    CHECK(session.press_to_talk(4));
    CHECK(session.release_to_talk("later turn", false, 5));
    CHECK(session.begin_next(6));
    CHECK(session.complete_current());
    CHECK(session.begin_next(7));
    CHECK(session.state() == State::AwaitingConfirmation);
    CHECK(session.queued().size() == 1);

    const std::string encoded = session.encode();
    auto decoded = Session::decode(encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->encode() == encoded);
    CHECK(decoded->confirm(false, 8));
    CHECK(decoded->state() == State::Queued);
    CHECK(decoded->begin_next(9));
    CHECK(decoded->current()->transcript == "later turn");
    CHECK(decoded->complete_current());

    CHECK(!Session::decode("not a session"));
    CHECK(!Session::decode(encoded + "extra\n"));
}

} // namespace

int main() {
    test_push_to_talk_and_queue();
    test_confirmation_and_timeout_reprompt();
    test_barge_in_and_listening_timeout();
    test_encode_decode();

    if (failures != 0) {
        std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
        return 1;
    }
    std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
    return 0;
}
