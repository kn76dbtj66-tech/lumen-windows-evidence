#include "lumen/convsafety/convsafety.hpp"

#include <algorithm> // coordinator fix
#include <iostream>
#include <string>

using namespace lumen::convsafety;

int main() {
    int passed = 0;
    int total = 0;

#define CHECK(condition)                                                   \
    do {                                                                   \
        ++total;                                                           \
        if (condition) {                                                   \
            ++passed;                                                      \
        } else {                                                           \
            std::cerr << "CHECK FAIL line " << __LINE__ << ": "           \
                      << #condition << '\n';                               \
        }                                                                  \
    } while (false)

    CHECK(classify({Action::read, "show the current cue"}) == Risk::safe);
    CHECK(classify({Action::apply, "change fixture values"}) == Risk::caution);
    CHECK(classify({Action::apply, "transmit DMX output"}) ==
          Risk::dangerous);
    CHECK(classify({Action::laser, "enable"}) == Risk::dangerous);

    Guard guard;
    Request apply;
    apply.intent = {Action::apply, "change fixture values"};
    Decision decision = guard.authorize(apply, 100);
    CHECK(decision.outcome == Outcome::confirmation_required);
    CHECK(!decision.authorized);

    apply.confirmed = true;
    decision = guard.authorize(apply, 101);
    CHECK(decision.outcome == Outcome::allowed);
    CHECK(decision.authorized);

    Request read;
    read.intent = {Action::read, "show cue status"};
    decision = guard.authorize(read, 102);
    CHECK(decision.outcome == Outcome::allowed);
    CHECK(decision.risk == Risk::safe);

    Request disguised_tx;
    disguised_tx.intent = {Action::apply, "transmit DMX output"};
    disguised_tx.confirmed = true;
    decision = guard.authorize(disguised_tx, 103);
    CHECK(decision.outcome == Outcome::denied_forbidden);
    CHECK(!decision.authorized);

    Request laser;
    laser.intent = {Action::laser, "enable laser"};
    laser.confirmed = true;
    CHECK(guard.authorize(laser, 104).outcome == Outcome::denied_forbidden);

    Request blackout;
    blackout.intent = {Action::blackout, "trigger blackout"};
    blackout.confirmed = true;
    CHECK(guard.authorize(blackout, 105).outcome ==
          Outcome::denied_forbidden);

    Policy strict = guard.policy();
    strict.confirmation = ConfirmationPolicy::every_action;
    strict.max_ai_actions_per_minute = 2;
    strict.forbidden.push_back(Action::apply);
    CHECK(guard.tighten_policy(strict));

    Policy loose = guard.policy();
    loose.confirmation = ConfirmationPolicy::caution_or_higher;
    loose.max_ai_actions_per_minute = 3;
    loose.forbidden.erase(
        loose.forbidden.begin() +
        static_cast<std::vector<Action>::difference_type>(
            std::find(loose.forbidden.begin(), loose.forbidden.end(),
                      Action::apply) - loose.forbidden.begin()));
    CHECK(!guard.tighten_policy(loose));
    CHECK(guard.policy().max_ai_actions_per_minute == 2);
    CHECK(guard.policy().confirmation == ConfirmationPolicy::every_action);

    const std::string encoded = encode_policy(guard.policy());
    Policy decoded;
    CHECK(decode_policy(encoded, decoded));
    CHECK(encode_policy(decoded) == encoded);
    CHECK(!decode_policy("LCS-POLICY/1\nconfirmation=none\n"
                         "max_ai_actions_per_minute=10\nforbidden=laser,laser\n",
                         decoded));
    CHECK(encode_policy(decoded) == encoded);

    Guard loader;
    CHECK(loader.tighten_encoded_policy(encoded));

    Policy rate_policy;
    rate_policy.confirmation = ConfirmationPolicy::none;
    rate_policy.max_ai_actions_per_minute = 2;
    Guard limiter(rate_policy);
    Request ai_read;
    ai_read.intent = {Action::read, "read status"};
    CHECK(limiter.authorize(ai_read, 1'000).authorized);
    CHECK(limiter.authorize(ai_read, 1'001).authorized);
    CHECK(limiter.authorize(ai_read, 1'002).outcome ==
          Outcome::denied_rate_limited);
    CHECK(limiter.authorize(ai_read, 61'000).authorized);
    CHECK(limiter.authorize(ai_read, 61'001).authorized);
    CHECK(limiter.authorize(ai_read, 61'002).outcome ==
          Outcome::denied_rate_limited);

    Guard monotonic;
    CHECK(monotonic.authorize(read, 20).authorized);
    CHECK(monotonic.authorize(read, 19).outcome ==
          Outcome::denied_invalid_time);
    CHECK(monotonic.audit().size() == 2);
    CHECK(monotonic.audit()[0].sequence == 1);
    CHECK(monotonic.audit()[1].sequence == 2);
    CHECK(monotonic.audit()[1].timestamp_ms == 19);

    Guard no_ai(Policy{
        ConfirmationPolicy::none,
        0,
        {Action::physical_tx, Action::laser, Action::blackout}
    });
    Request human_read = read;
    human_read.ai_action = false;
    CHECK(no_ai.authorize(human_read, 1).authorized);
    CHECK(no_ai.authorize(read, 2).outcome == Outcome::denied_rate_limited);

#undef CHECK

    std::cout << "CHECK " << (passed == total ? "PASS " : "FAIL ")
              << passed << '/' << total << '\n';
    return passed == total ? 0 : 1;
}
