#include "lumen/cmddata/cmddata.hpp"

#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

int passed = 0;
int failed = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        if (expression) {                                                     \
            ++passed;                                                         \
        } else {                                                              \
            ++failed;                                                         \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

template <typename Function>
bool throws_any(Function&& function) {
    try {
        std::forward<Function>(function)();
    } catch (...) {
        return true;
    }
    return false;
}

} // namespace

int main() {
    using namespace lumen::cmddata;

    const auto parsed = parse_command_line("set \"two words\" '' escaped\\ value");
    CHECK(parsed.command == "set");
    CHECK(parsed.arguments.size() == 3);
    CHECK(parsed.arguments[0] == "two words");
    CHECK(parsed.arguments[1].empty());
    CHECK(parsed.arguments[2] == "escaped value");
    CHECK(parse_command_line("  # comment").empty());
    CHECK(parse_script("echo one\n\n# note\necho two").size() == 2);
    CHECK(throws_any([] { (void)parse_command_line("echo \"unfinished"); }));

    Registry registry;
    registry.add_command({"echo", "write text"});
    registry.add_command({"set", "set a value"});
    registry.add_macro({"inner", "one step", {"set $1"}});
    registry.add_macro({"outer", "nested steps", {"inner $1", "echo done"}});

    const auto expanded = registry.expand_script("outer \"two words\"");
    CHECK(expanded.size() == 2);
    CHECK(expanded[0].command == "set");
    CHECK(expanded[0].arguments[0] == "two words");
    CHECK(expanded[1].command == "echo");
    CHECK(expanded[1].arguments[0] == "done");
    CHECK(registry.find_command("echo") != nullptr);
    CHECK(registry.find_macro("outer") != nullptr);
    CHECK(throws_any([&registry] {
        (void)registry.expand_script("unknown");
    }));
    registry.add_macro({"loop", "recursive", {"loop"}});
    CHECK(throws_any([&registry] { (void)registry.expand_script("loop"); }));
    CHECK(throws_any([&registry] {
        (void)registry.expand_script("outer", 1);
    }));

    Profile profile;
    profile.name = "demo";
    profile.commands = {{"zeta", "last"}, {"echo", "say\ttext\n%"}};
    profile.macros = {{"run", "example", {"echo $1"}}};
    profile.presets = {{"starter", "basic", {"echo hello", ""}}};
    profile.templates = {{"greeting", "personalized", "echo ${who}"}};

    const auto encoded = export_profile(profile);
    const auto decoded = import_profile(encoded);
    CHECK(export_profile(decoded) == encoded);
    CHECK(decoded.commands.front().name == "echo");
    CHECK(decoded.commands.front().description == "say\ttext\n%");
    CHECK(find_preset(decoded, "starter").lines.size() == 2);
    CHECK(preset_script(decoded, "starter") == "echo hello\n");
    CHECK(throws_any([] {
        (void)decode_profile("LUMEN-CMD-PROFILE\t1\nprofile\tdemo\ncommand\tbad%Q0\tx\n");
    }));

    const auto rendered = render_template(
        decoded.templates.front(), std::map<std::string, std::string, std::less<>>{
                                       {"who", "Ada"}});
    CHECK(rendered == "echo Ada");
    CHECK(throws_any([&decoded] {
        (void)render_template(
            decoded.templates.front(),
            std::map<std::string, std::string, std::less<>>{});
    }));

    const auto matches =
        search_entries(decoded, "ECH", EntryKind::Command);
    CHECK(matches.size() == 1);
    CHECK(matches.front().name == "echo");
    const auto sorted =
        search_entries(decoded, {}, std::nullopt, SortOrder::NameDescending);
    CHECK(sorted.front().name == "zeta");
    CHECK(sorted.back().name == "echo");

    std::cout << "CHECK PASS " << passed << "/" << (passed + failed) << '\n';
    return failed == 0 ? 0 : 1;
}
