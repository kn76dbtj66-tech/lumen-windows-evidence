#include "lumen/fxprev/fxprev.hpp"

#include <cmath>
#include <iostream>
#include <string>

using namespace lumen::fxprev;

namespace {

Attributes values(double intensity, double strobe, double red) {
    return {intensity, strobe, red, 0.2, 0.3, 0.0, 0.0};
}

Session sample_session() {
    Session session;
    session.duration_seconds = 4.0;
    session.fixtures = {
        {"left", {0.1, 0.2}, 0.0},
        {"right", {0.9, 0.8}, 0.25},
    };
    session.a.name = "Variant A";
    session.a.tracks = {
        {"left", {{0.0, values(0.2, 4.0, 0.0)},
                  {4.0, values(0.8, 8.0, 1.0)}}},
        {"right", {{0.0, values(0.4, 4.0, 0.2)},
                   {4.0, values(0.6, 8.0, 0.8)}}},
    };
    session.b.name = "Variant B";
    session.b.tracks = {
        {"left", {{0.0, values(0.9, 7.0, 1.0)},
                  {4.0, values(0.7, 5.0, 0.0)}}},
        {"right", {{0.0, values(0.3, 6.0, 0.8)},
                   {4.0, values(0.7, 2.0, 0.2)}}},
    };
    return session;
}

} // namespace

int main() {
    int passed = 0;
    int total = 0;
#define CHECK(expression)                                                     \
    do {                                                                      \
        ++total;                                                              \
        if (!(expression)) {                                                  \
            std::cerr << "CHECK FAIL " << passed << "/" << total << ": "     \
                      << #expression << '\n';                                 \
            return 1;                                                         \
        }                                                                     \
        ++passed;                                                             \
    } while (false)

    Session session = sample_session();
    std::string error;
    CHECK(validate(session, &error));
    CHECK(error.empty());

    CHECK(tighten_caps(session, {0.3, 3.0}, &error));
    CHECK(session.caps.max_intensity == 0.3);
    CHECK(session.caps.max_strobe_hz == 3.0);
    CHECK(tighten_caps(session, {0.8, 8.0}, &error));
    CHECK(session.caps.max_intensity == 0.3);
    CHECK(session.caps.max_strobe_hz == 3.0);
    CHECK(!tighten_caps(session, {1.1, 2.0}, &error));
    CHECK(!error.empty());

    const Frame frame = render(session, VariantSlot::a, 0.0);
    CHECK(frame.fixtures.size() == 2);
    CHECK(frame.fixtures[0].fixture_id == "left");
    CHECK(frame.fixtures[0].position.x == 0.1);
    CHECK(frame.fixtures[0].values.intensity == 0.2);
    CHECK(frame.fixtures[0].values.strobe_hz == 3.0);
    CHECK(std::abs(frame.fixtures[1].values.intensity - 0.3) < 1e-12); // coordinator fix: cap 0.3 applies (phase value 0.45 capped)
    CHECK(frame.fixtures[1].values.strobe_hz == 3.0);

    const Frame wrapped = render(session, VariantSlot::a, 4.0);
    CHECK(std::abs(wrapped.fixtures[1].values.intensity -
                   frame.fixtures[1].values.intensity) < 1e-12);

    const Comparison comparison = compare(session, 0.0);
    CHECK(comparison.fixtures.size() == 2);
    CHECK(comparison.fixtures[0].b.values.intensity == 0.3);
    CHECK(std::abs(comparison.fixtures[0].b_minus_a.intensity - 0.1) <
          1e-12);

    const std::string encoded = encode(session);
    const auto decoded = decode(encoded, &error);
    CHECK(decoded.has_value());
    CHECK(error.empty());
    CHECK(encode(*decoded) == encoded);
    CHECK(!decode(encoded + "junk", &error).has_value());
    CHECK(!error.empty());

    Session invalid = sample_session();
    invalid.a.tracks[0].keyframes[1].time_seconds = 3.0;
    CHECK(!validate(invalid, &error));

    std::cout << "CHECK PASS " << passed << "/" << total << '\n';
    return 0;
}
