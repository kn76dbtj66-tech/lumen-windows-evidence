#include "lumen/kioskpi/kioskpi.hpp"

#include <iostream>
#include <string>
#include <string_view>

using namespace lumen::kioskpi;

namespace {

int checks = 0;
int passed = 0;

void check(bool condition, std::string_view label) {
    ++checks;
    if (condition) {
        ++passed;
    } else {
        std::cerr << "FAIL: " << label << '\n';
    }
}

std::string replace_once(std::string value, std::string_view from,
                         std::string_view to) {
    const std::size_t position = value.find(from);
    if (position != std::string::npos) {
        value.replace(position, from.size(), to);
    }
    return value;
}

}  // namespace

int main() {
    DisplayProfile wall;
    wall.id = "wall";
    wall.name = "Wall \"A\"\\B";
    wall.description = "line\nnext";

    const std::string expected =
        "{\"description\":\"line\\u000anext\",\"exit_code\":\"\","
        "\"exit_policy\":\"blocked\",\"fullscreen\":true,\"height\":720,"
        "\"id\":\"wall\",\"lock_on_start\":false,\"max_recoveries\":2,"
        "\"name\":\"Wall \\\"A\\\"\\\\B\",\"refresh_hz\":60,"
        "\"rotation\":0,\"scale_percent\":100,\"tags\":[],"
        "\"unlock_code\":\"\",\"watchdog_timeout_ms\":5000,\"width\":1280}";
    const std::string encoded = KioskPi::encode_profile(wall);
    check(encoded == expected, "canonical profile encoding and escaping");

    const auto decoded = KioskPi::decode_profile(encoded);
    check(decoded.has_value() && decoded->name == wall.name &&
          decoded->description == wall.description,
          "profile decode round trip");
    check(!KioskPi::decode_profile("{\"id\":\"wall\"}").has_value(),
          "profile decoder rejects incomplete data");

    KioskPi registry;
    check(registry.add_profile(wall), "add valid profile");
    check(!registry.add_profile(wall), "reject duplicate without replace");
    DisplayProfile invalid = wall;
    invalid.rotation = 45;
    check(!registry.add_profile(invalid), "reject invalid rotation");
    check(registry.add_preset(Preset::ticketing), "register preset");
    check(registry.find_profile("preset-ticketing") != nullptr,
          "preset is discoverable");

    DisplayProfile desk = wall;
    desk.id = "desk";
    desk.name = "Reception";
    desk.width = 1920;
    check(registry.add_profile(desk), "add copied profile");
    SearchOptions by_id;
    by_id.query = "DESK";
    check(registry.search_profiles(by_id).size() == 1,
          "default search includes ID case insensitively");
    SearchOptions by_name;
    by_name.query = "reception";
    check(registry.search_profiles(by_name).size() == 1,
          "default search includes name");
    SearchOptions no_scopes;
    no_scopes.query = "wall";
    no_scopes.search_id = false;
    no_scopes.search_name = false;
    check(registry.search_profiles(no_scopes).empty(),
          "search scopes can be disabled");
    SearchOptions filtered;
    filtered.min_width = 1500;
    filtered.fullscreen_only = true;
    filtered.sort_by = SortBy::width;
    filtered.descending = true;
    const auto wide = registry.search_profiles(filtered);
    check(wide.size() == 1 && wide.front().id == "desk",
          "filter and sort profiles");

    KioskPi ordered;
    check(ordered.add_profile(wall) && ordered.add_profile(desk),
          "prepare canonical export");
    const std::string expected_export =
        "[" + KioskPi::encode_profile(desk) + "," +
        KioskPi::encode_profile(wall) + "]";
    check(ordered.export_profiles() == expected_export,
          "export profiles in ID order");

    KioskPi imported;
    DisplayProfile keep = wall;
    keep.id = "keep";
    keep.name = "Keep";
    DisplayProfile old_wall = wall;
    old_wall.width = 640;
    check(imported.add_profile(keep) && imported.add_profile(old_wall),
          "prepare merge targets");
    check(imported.import_profiles(ordered.export_profiles(), ImportMode::merge),
          "merge import succeeds");
    const DisplayProfile* merged_wall = imported.find_profile("wall");
    check(imported.profile_count() == 3 && merged_wall != nullptr &&
          merged_wall->width == 1280 && imported.find_profile("keep") != nullptr,
          "merge overwrites matching IDs and preserves unrelated profiles");

    const std::string broken = replace_once(
        KioskPi::encode_profile(wall), "\"width\":1280", "\"width\":100");
    check(!imported.import_profiles("[" + broken + "]", ImportMode::merge),
          "invalid import is rejected");
    check(imported.profile_count() == 3 &&
          imported.find_profile("wall")->width == 1280,
          "invalid import leaves registry unchanged");
    check(imported.import_profiles(ordered.export_profiles(), ImportMode::replace),
          "replace import succeeds");
    check(imported.profile_count() == 2 &&
          imported.find_profile("keep") == nullptr,
          "replace removes profiles absent from import");

    DisplayProfile kiosk = KioskPi::make_preset(Preset::ticketing);
    kiosk.id = "session";
    kiosk.watchdog_timeout_ms = 100;
    kiosk.max_recoveries = 1;
    KioskPi session;
    check(session.add_profile(kiosk), "add session profile");
    check(session.start("session", 0) &&
          session.state() == SessionState::locked,
          "start honors lock-on-start policy");
    check(!session.unlock("wrong") && session.unlock("unlock"),
          "unlock code policy");
    check(session.lock() && !session.lock(), "lock transition");
    check(!session.request_exit("wrong"), "exit code is enforced");
    check(session.request_exit("exit") &&
          session.state() == SessionState::stopped,
          "authorized exit stops session");

    check(session.start("session", 0) && session.unlock("unlock"),
          "restart session");
    check(session.heartbeat(20), "heartbeat advances session clock");
    check(session.watchdog_check(120) == WatchdogResult::healthy,
          "watchdog accepts timeout boundary");
    check(session.watchdog_check(121) == WatchdogResult::recovery_required &&
          session.state() == SessionState::recovering,
          "watchdog requests recovery after timeout");
    check(session.recover(121) && session.state() == SessionState::running,
          "recovery restores prior session state");
    check(session.watchdog_check(222) == WatchdogResult::failed &&
          session.state() == SessionState::failed,
          "watchdog fails after recovery budget is exhausted");
    check(!session.remove_profile("session"),
          "cannot remove active profile");
    check(!session.request_exit("wrong") && session.request_exit("exit"),
          "exit policy remains enforced after watchdog failure");
    check(session.start("session", 300), "restart after authorized exit");
    check(session.watchdog_check(299) == WatchdogResult::clock_regression,
          "watchdog detects clock regression");
    check(session.stop(), "stop active session");

    KioskPi blocked_exit;
    DisplayProfile blocked = wall;
    blocked.id = "blocked";
    check(blocked_exit.add_profile(blocked) &&
          blocked_exit.start("blocked", 1),
          "start default blocked-exit profile");
    check(!blocked_exit.request_exit() && blocked_exit.stop(),
          "blocked exit requires explicit stop");

    if (checks == passed) {
        std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << '/' << checks << '\n';
    return 1;
}
