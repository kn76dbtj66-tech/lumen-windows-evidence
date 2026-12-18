#include "lumen/copmem/copmem.hpp"

#include <iostream>
#include <string>

using lumen::copmem::Kind;
using lumen::copmem::Store;

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                      \
    do {                                                        \
        ++checks;                                               \
        if (expression) {                                       \
            ++passed;                                           \
        } else {                                                \
            std::cerr << "FAIL line " << __LINE__ << ": "       \
                      << #expression << '\n';                   \
        }                                                       \
    } while (false)

} // namespace

int main() {
    Store store;
    const auto fact = store.remember(
        Kind::fact, "stage color", "The stage uses indigo",
        "user", 100, 0.9);
    CHECK(fact.has_value());
    CHECK(store.size() == 1);

    const auto recalled = store.recall("indigo", "", 100);
    CHECK(recalled.size() == 1);
    CHECK(recalled.front().memory.value == "The stage uses indigo");

    const auto preference = store.remember(
        Kind::preference, "interface", "Use cyan accents for lighting",
        "user", 100, 0.8);
    CHECK(preference.has_value());
    CHECK(store.recall("", "lighting accents", 100).size() == 1);

    const auto password = store.remember(
        Kind::fact, "wifi password", "hunter2", "user", 100, 0.9);
    CHECK(!password.has_value());

    const auto api_key = store.remember(
        Kind::fact, "integration", "api_key=abc", "user", 100, 0.9);
    CHECK(!api_key.has_value());

    const auto invalid_confidence = store.remember(
        Kind::fact, "invalid", "value", "user", 100, 1.1);
    CHECK(!invalid_confidence.has_value());

    const auto expiring = store.remember(
        Kind::decision, "temporary plan", "Run the demo",
        "user", 100, 0.7, 110);
    CHECK(expiring.has_value());
    CHECK(store.recall("demo", "", 109).size() == 1);
    CHECK(store.recall("demo", "", 110).empty());
    CHECK(store.expire(110) == 1);

    Store decay_store(10.0);
    const auto old_entry = decay_store.remember(
        Kind::fact, "color", "violet", "user", 0, 0.8);
    const auto new_entry = decay_store.remember(
        Kind::fact, "color", "violet", "user", 10, 0.8);
    CHECK(old_entry.has_value());
    CHECK(new_entry.has_value());
    const auto decayed = decay_store.recall("violet", "", 10);
    CHECK(decayed.size() == 2);
    CHECK(decayed.front().memory.id == *new_entry);
    CHECK(decayed.front().score > decayed.back().score);

    Store correction_store;
    const auto original = correction_store.remember(
        Kind::preference, "favorite color", "red", "user", 1, 0.8);
    const auto duplicate = correction_store.remember(
        Kind::preference, "favorite color", "blue", "user", 1, 0.8);
    CHECK(original.has_value());
    CHECK(duplicate.has_value());
    CHECK(correction_store.correct(
        *original, "green", "user correction", 2, 1.0));
    const auto corrected = correction_store.recall("favorite color", "", 2);
    CHECK(corrected.size() == 1);
    CHECK(corrected.front().memory.value == "green");
    CHECK(corrected.front().memory.corrected);
    CHECK(!correction_store.correct(
        9999, "unknown", "user", 3, 1.0));
    CHECK(!correction_store.correct(
        *original, "password=hunter2", "user", 3, 1.0));

    const std::string encoded = correction_store.encode();
    const auto decoded = Store::decode(encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->encode() == encoded);
    CHECK(decoded->recall("favorite color", "", 2).front().memory.value ==
          "green");
    CHECK(!Store::decode("not a store\n").has_value());
    CHECK(!Store::decode(
        "LUMEN_COPMEM_1\nH\t10\n"
        "M\t1\tF\t1\t0.9\t-\t0\t70617373776f7264\t"
        "68656c6c6f\t75736572\n").has_value());

    std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
    return passed == checks ? 0 : 1;
}
