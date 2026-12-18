#include <algorithm>
#include "lumen/portdata/portdata.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(condition)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (condition) {                                                      \
            ++passed;                                                         \
        } else {                                                              \
            std::cerr << "CHECK FAIL " << __LINE__ << ": " #condition "\n";  \
        }                                                                     \
    } while (false)

using namespace lumen::portdata;

Profile fixture() {
    Profile profile;
    profile.id = "studio";
    profile.name = "Main | Desk";
    profile.platform = Platform::Linux;
    profile.settings.emplace("zeta", "last");
    profile.settings.emplace("owner", "Ana");

    Port first;
    first.id = "a";
    first.name = "Alpha";
    first.protocol = "virtual";
    first.endpoint = "demo-a";
    first.universe = 1;
    first.notes = "line1\nline2";
    first.tags = {"a", "z"};
    first.settings.emplace("mode", "safe");

    Port second;
    second.id = "b";
    second.name = "Beta";
    second.protocol = "serial";
    second.endpoint = "COM3";
    second.universe = 2;
    second.enabled = true;
    second.notes = "ready";

    profile.ports = {first, second};
    return profile;
}

void codecChecks() {
    const Profile original = fixture();
    const std::string expected =
        "LUMEN-PORTDATA\t1\n"
        "profile\tstudio\tMain %7C Desk\tlinux\n"
        "profile-setting\towner\tAna\n"
        "profile-setting\tzeta\tlast\n"
        "port\ta\tAlpha\tvirtual\tdemo-a\t1\t0\tline1%0Aline2\n"
        "port-setting\ta\tmode\tsafe\n"
        "tag\ta\ta\n"
        "tag\ta\tz\n"
        "port\tb\tBeta\tserial\tCOM3\t2\t1\tready\n";

    CHECK(encodeProfile(original) == expected);
    CHECK(decodeProfile(expected));
    const DecodeResult decoded = decodeProfile(expected);
    CHECK(decoded.profile == original);
    CHECK(encodeProfile(decoded.profile) == expected);

    Profile reversed = original;
    std::reverse(reversed.ports.begin(), reversed.ports.end());
    CHECK(encodeProfile(reversed) == expected);

    std::string malformed = expected;
    const std::size_t escapedPipe = malformed.find("%7C");
    malformed.replace(escapedPipe, 3, "%QZ");
    CHECK(!decodeProfile(malformed));
}

void registryAndMergeChecks() {
    ProfileRegistry registry;
    const Profile original = fixture();
    CHECK(registry.upsert(original));
    const std::string_view id = "studio";
    CHECK(registry.find(id) != nullptr);
    CHECK(registry.find(id)->name == original.name);
    CHECK((registry.ids() == std::vector<std::string>{"studio"}));
    CHECK(registry.erase(id));
    CHECK(registry.find(id) == nullptr);

    Profile destination = original;
    Profile patch;
    patch.id = original.id;
    patch.ports.push_back(original.ports.front());
    patch.ports.front().name = "Alpha patched";
    CHECK(mergeProfile(destination, patch));
    CHECK(destination.name == original.name);
    CHECK(destination.ports.size() == 2);
    CHECK(destination.ports[0].name == "Alpha patched");
    CHECK(destination.ports[0].notes == original.ports[0].notes);
    CHECK(destination.ports[1] == original.ports[1]);

    Profile mismatched;
    mismatched.id = "other";
    const Profile before = destination;
    CHECK(!mergeProfile(destination, mismatched));
    CHECK(destination == before);
}

void catalogAndSearchChecks() {
    const Profile original = fixture();
    PresetCatalog presets;
    Preset preset;
    preset.id = "basic";
    preset.name = "Basic";
    preset.profile.id = "preset-profile";
    preset.profile.name = "Preset name";
    preset.profile.ports.push_back(original.ports.front());
    preset.profile.ports.front().name = "Preset Alpha";
    CHECK(presets.upsert(preset));
    CHECK(presets.find("basic") != nullptr);
    CHECK(presets.find("missing") == nullptr);

    Profile destination = original;
    CHECK(applyPreset(destination, *presets.find("basic")));
    CHECK(destination.id == original.id);
    CHECK(destination.name == "Preset name");
    CHECK(destination.ports.size() == 2);
    CHECK(destination.ports.front().name == "Preset Alpha");
    CHECK(destination.ports.back() == original.ports.back());

    PortTemplate portTemplate;
    portTemplate.id = "gamma-template";
    portTemplate.name = "Gamma";
    portTemplate.port = original.ports.back();
    portTemplate.port.id = "c";
    portTemplate.port.name = "Gamma";
    TemplateCatalog templates;
    CHECK(templates.upsert(portTemplate));
    CHECK(templates.find("gamma-template") != nullptr);
    CHECK(applyTemplate(destination, *templates.find("gamma-template")));
    CHECK(destination.ports.size() == 3);
    CHECK(destination.ports.back().id == "c");

    PortFilter profileSearch;
    profileSearch.text = "main";
    CHECK(searchPorts(original, profileSearch).size() == 2);

    PortFilter notesSearch;
    notesSearch.text = "LINE1";
    const auto noteMatches = searchPorts(original, notesSearch);
    CHECK(noteMatches.size() == 1);
    CHECK(noteMatches.front().id == "a");

    PortFilter settingsSearch;
    settingsSearch.text = "SAFE";
    CHECK(searchPorts(original, settingsSearch).size() == 1);

    PortFilter filtered;
    filtered.protocol = "SERIAL";
    filtered.enabled = true;
    CHECK(searchPorts(original, filtered).size() == 1);
    CHECK(searchPorts(original).size() == 2);
}

void sortAndRenderChecks() {
    Profile profile = fixture();
    sortPorts(profile, SortKey::Name, false);
    CHECK(profile.ports.front().id == "b");
    CHECK(profile.ports.back().id == "a");
    sortPorts(profile, SortKey::Universe);
    CHECK(profile.ports.front().universe == 1);

    const std::string expected =
        "LUMEN PORTDATA REPORT\n"
        "Profile: studio | Main %7C Desk | linux\n"
        "Ports: 2\n"
        "Profile settings:\n"
        "  owner=Ana\n"
        "  zeta=last\n"
        "Ports:\n"
        "  ID | Name | Protocol | Endpoint | Universe | Enabled | Notes | Tags "
        "| Settings\n"
        "  a | Alpha | virtual | demo-a | 1 | no | line1%0Aline2 | a,z | "
        "mode=safe\n"
        "  b | Beta | serial | COM3 | 2 | yes | ready |  | \n";

    CHECK(renderReport(fixture()) == expected);
    CHECK(renderPrint(fixture()) == expected);
}

}  // namespace

int main() {
    codecChecks();
    registryAndMergeChecks();
    catalogAndSearchChecks();
    sortAndRenderChecks();

    std::cout << "CHECK PASS " << passed << "/" << checks << "\n";
    return passed == checks ? 0 : 1;
}
