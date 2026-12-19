#include "lumen/scripting/scripting.hpp"

#include <cstdlib>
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
            std::cerr << "CHECK failed at line " << __LINE__ << ": "            \
                      << #condition << '\n';                                    \
        }                                                                       \
    } while (false)

} // namespace

int main() {
    using namespace lumen::scripting;

    const LexResult lexical = lex("let x = 1; # comment\nintent(\"cue\", x);");
    CHECK(lexical.ok());
    CHECK(!lexical.tokens.empty());
    CHECK(lexical.tokens.front().kind == TokenKind::Let);
    CHECK(lexical.tokens.back().kind == TokenKind::End);

    const ParseResult parsed = parse_script(
        "let x = 2 + 3 * 4; "
        "repeat 2 { x = x + 1; } "
        "intent(\"level\", x);");
    CHECK(parsed.ok());

    const ExecutionResult executed = run(parsed.program);
    CHECK(executed.ok);
    CHECK(executed.steps > 0);
    const auto variable = executed.variables.find("x");
    CHECK(variable != executed.variables.end());
    CHECK(variable != executed.variables.end() &&
          std::get_if<std::int64_t>(&variable->second) != nullptr &&
          *std::get_if<std::int64_t>(&variable->second) == 16);
    CHECK(executed.intents.size() == 1);
    CHECK(executed.intents.size() == 1 &&
          executed.intents.front().kind == "level");
    CHECK(executed.intents.size() == 1 &&
          std::get_if<std::int64_t>(&executed.intents.front().payload) != nullptr &&
          *std::get_if<std::int64_t>(&executed.intents.front().payload) == 16);

    const std::string source = "intent(\"cue\", \"intro\");";
    const std::string encoded = encode_script(source);
    CHECK(encoded == encode_script(source));
    const CodecResult decoded = decode_script(encoded);
    CHECK(decoded.ok);
    CHECK(decoded.source == source);
    CHECK(!decode_script("not a script").ok);

    Permissions permissions = Permissions::demo_safe();
    CHECK(!permissions.grant(Capability::Transmit));
    CHECK(!permissions.permits(Capability::Transmit));
    CHECK(!permissions.grant(Capability::Laser));
    CHECK(!permissions.permits(Capability::Laser));
    CHECK(!permissions.grant(Capability::File));
    CHECK(!permissions.permits(Capability::File));
    CHECK(!permissions.grant(Capability::Network));
    CHECK(!permissions.permits(Capability::Network));

    const ParseResult blocked_intent = parse_script("intent(\"network\", 1);");
    CHECK(blocked_intent.ok());
    CHECK(!run(blocked_intent.program).ok);

    const ParseResult loop = parse_script("let n = 0; repeat 100 { n = n + 1; }");
    CHECK(loop.ok());
    RunOptions limited;
    limited.step_budget = 10;
    const ExecutionResult exhausted = run(loop.program, limited);
    CHECK(!exhausted.ok);
    CHECK(!exhausted.errors.empty());
    CHECK(exhausted.steps <= limited.step_budget);

    RunOptions no_intents;
    no_intents.permissions = Permissions{};
    const ExecutionResult denied = run(parsed.program, no_intents);
    CHECK(!denied.ok);
    CHECK(!denied.errors.empty());

    CHECK(!parse_script("let = 1;").ok() /* coordinator fix */);

    if (failures != 0) {
        std::cout << "CHECK FAIL " << failures << '/' << checks << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
    return EXIT_SUCCESS;
}
