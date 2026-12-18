#include "lumen/kioskhead/kioskhead.hpp"

#include <iostream>
#include <string>

using namespace lumen::kioskhead;

namespace {
int checks = 0;
int passed = 0;

#define CHECK(expression)                                      \
    do {                                                       \
        ++checks;                                              \
        if (expression) {                                      \
            ++passed;                                          \
        } else {                                               \
            std::cerr << "FAIL line " << __LINE__ << ": "     \
                      << #expression << '\n';                  \
        }                                                      \
    } while (false)
}  // namespace

int main() {
    AccessPolicy policy;
    CHECK(policy.allows(Role::Viewer, Capability::Read));
    CHECK(!policy.allows(Role::Viewer, Capability::Control));
    CHECK(policy.allows(Role::Operator, Capability::Control));
    CHECK(policy.allows(Role::Admin, Capability::Recover));

    Profile profile;
    profile.id = "prof-1";
    profile.name = "Desk";
    profile.template_id = "basic";
    profile.settings = {{"color", "cyan"},
                        {"line\nkey", "slash\\quote\""}};
    profile.presets.push_back({"p-1", "Quote \"Soft\"", {{"level", "20"}}});
    const std::string encoded = encode_profile(profile);
    const std::string expected =
        "{\"access\":{\"configure\":2,\"control\":1,\"read\":0,\"recover\":2},"
        "\"auto_recover\":true,\"enabled\":true,\"id\":\"prof-1\",\"name\":\"Desk\","
        "\"presets\":[{\"id\":\"p-1\",\"name\":\"Quote \\\"Soft\\\"\","
        "\"values\":{\"level\":\"20\"}}],"
        "\"settings\":{\"color\":\"cyan\",\"line\\nkey\":\"slash\\\\quote\\\"\"},"
        "\"template_id\":\"basic\",\"watchdog_timeout_ms\":5000}";
    CHECK(encoded == expected);

    Profile decoded;
    std::string error;
    CHECK(decode_profile(encoded, decoded, &error));
    CHECK(decoded == profile);
    Profile unchanged = decoded;
    CHECK(!decode_profile("{bad", decoded, &error));
    CHECK(decoded == unchanged);

    Profile copied = decoded;
    copied.settings["color"] = "magenta";
    CHECK(decoded.settings.at("color") == "cyan");
    CHECK(copied.settings.at("color") == "magenta");

    ProfileTemplate profile_template{"basic", "Basic",
                                     {{"color", "blue"}, {"new", "yes"}}};
    ProfileTemplate template_copy;
    CHECK(decode_template(encode_template(profile_template), template_copy));
    CHECK(template_copy == profile_template);
    Preset preset_copy;
    CHECK(decode_preset(encode_preset(profile.presets.front()), preset_copy));
    CHECK(preset_copy == profile.presets.front());

    ProfileLibrary library;
    Profile first = profile;
    first.settings["retain"] = "stays";
    first.settings["searchable"] = "Needle Light";
    CHECK(library.add_profile(first));
    Profile second = first;
    second.id = "prof-2";
    second.name = "Alpha";
    second.enabled = false;
    CHECK(library.add_profile(second));
    CHECK(!library.add_profile(second));
    CHECK(library.add_template(profile_template));
    CHECK(library.apply_template("prof-1", "basic"));
    const auto* merged = library.find_profile("prof-1");
    CHECK(merged != nullptr);
    CHECK(merged->settings.at("retain") == "stays");
    CHECK(merged->settings.at("color") == "blue");
    CHECK(merged->settings.at("new") == "yes");
    CHECK(library.apply_preset("prof-1", "p-1"));
    CHECK(library.find_profile("prof-1")->settings.at("level") == "20");
    CHECK(library.export_profile("prof-1").has_value());
    CHECK(library.export_template("basic").has_value());

    ProfileFilter profile_filter;
    profile_filter.text = "needle";
    auto found_profiles = library.search(profile_filter);
    CHECK(found_profiles.size() == 2);
    profile_filter.enabled = false;
    found_profiles = library.search(profile_filter);
    CHECK(found_profiles.size() == 1);
    CHECK(found_profiles.front().id == "prof-2");
    profile_filter = {};
    found_profiles = library.search(profile_filter);
    CHECK(found_profiles.size() == 2);
    CHECK(found_profiles.front().id == "prof-2");

    SessionRegistry registry;
    Session active;
    active.id = "s1";
    active.label = "Studio";
    active.profile_id = "prof-1";
    active.last_heartbeat_ms = 100;
    active.watchdog_timeout_ms = 10;
    active.settings["mode"] = "secret";
    CHECK(registry.add(active));
    Session manual = active;
    manual.id = "s2";
    manual.label = "Manual";
    manual.auto_recover = false;
    CHECK(registry.add(manual));
    CHECK(!registry.add(manual));
    CHECK(registry.all().size() == 2);

    SessionFilter session_filter;
    session_filter.text = "SECRET";
    auto found_sessions = registry.search(session_filter);
    CHECK(found_sessions.size() == 2);
    session_filter.auto_recover = false;
    found_sessions = registry.search(session_filter);
    CHECK(found_sessions.size() == 1);
    CHECK(found_sessions.front().id == "s2");

    Watchdog watchdog;
    CHECK(watchdog.poll(registry, 109).empty());
    const auto events = watchdog.poll(registry, 110);
    CHECK(events.size() == 2);
    CHECK(registry.find("s1")->state == SessionState::Recovering);
    CHECK(registry.find("s2")->state == SessionState::Unresponsive);
    CHECK(watchdog.complete_recovery(registry, "s1", false, 110));
    const auto retry = watchdog.poll(registry, 120);
    CHECK(retry.size() == 1);
    CHECK(retry.front().attempt == 2);
    CHECK(watchdog.complete_recovery(registry, "s1", true, 120));
    CHECK(registry.find("s1")->state == SessionState::Active);
    CHECK(registry.find("s1")->recoveries == 1);

    RemoteController controller;
    RemoteCommand command{"req-1", "s1", Role::Viewer, CommandType::SetSetting,
                          "brightness", "42", 130};
    CHECK(controller.dispatch(registry, policy, command).code == ResultCode::Denied);
    command.request_id = "req-2";
    command.actor = Role::Operator;
    const auto set_result = controller.dispatch(registry, policy, command);
    CHECK(set_result.code == ResultCode::Ok);
    CHECK(set_result.session.settings.at("brightness") == "42");
    command.request_id = "req-3";
    command.type = CommandType::Inspect;
    CHECK(controller.dispatch(registry, policy, command).has_session);
    command.request_id = "req-4";
    command.type = CommandType::Stop;
    CHECK(controller.dispatch(registry, policy, command).session.state ==
          SessionState::Stopped);
    command.request_id = "req-5";
    command.type = CommandType::SetSetting;
    CHECK(controller.dispatch(registry, policy, command).code == ResultCode::Conflict);
    command.request_id = "req-6";
    command.actor = Role::Admin;
    command.type = CommandType::Recover;
    CHECK(controller.dispatch(registry, policy, command).code == ResultCode::Ok);
    CHECK(registry.find("s1")->state == SessionState::Active);

    CHECK(registry.heartbeat("s1", 140));
    CHECK(registry.erase("s2"));
    CHECK(registry.find("s2") == nullptr);

    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return passed == checks ? 0 : 1;
}
