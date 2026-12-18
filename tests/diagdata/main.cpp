#include "lumen/diagdata/diagdata.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

using namespace lumen::diagdata;

int main() {
    int total = 0;
    int passed = 0;
#define CHECK(expression)                                                \
    do {                                                                 \
        ++total;                                                         \
        if (expression) {                                                \
            ++passed;                                                    \
        } else {                                                         \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression   \
                      << '\n';                                           \
        }                                                                \
    } while (false)

    Snapshot boot;
    boot.id = "boot";
    boot.captured_at_ms = 20;
    boot.metrics = {{"frame", 16, "ms"}, {"fps", 60, "fps"}};
    boot.tags = {"ui", "gpu", "ui"};

    Snapshot launch;
    launch.id = "launch";
    launch.captured_at_ms = 10;
    launch.metrics = {{"startup", 900, "ms"}};
    launch.tags = {"cold"};

    Preset recent;
    recent.name = "recent";
    recent.filter.tag = "gpu";
    recent.filter.since_ms = 10;
    recent.filter.until_ms = 20;
    recent.filter.sort_by = SortKey::captured_at;
    recent.filter.descending = true;

    Preset by_id;
    by_id.name = "by-id";
    by_id.filter.query = "frame";

    Profile profile;
    profile.name = "Nightly";
    profile.snapshots = {launch, boot};
    profile.presets = {recent, by_id};

    std::string error;
    const std::string encoded = encode_profile(profile, &error);
    const std::string expected =
        "LUMEN-DIAGDATA\t1\n"
        "PROFILE\tNightly\n"
        "SNAPSHOT\tboot\t20\n"
        "METRIC\tboot\tfps\t60\tfps\n"
        "METRIC\tboot\tframe\t16\tms\n"
        "TAG\tboot\tgpu\n"
        "TAG\tboot\tui\n"
        "SNAPSHOT\tlaunch\t10\n"
        "METRIC\tlaunch\tstartup\t900\tms\n"
        "TAG\tlaunch\tcold\n"
        "PRESET\tby-id\tframe\t\t-\t-\tid\t0\n"
        "PRESET\trecent\t\tgpu\t10\t20\ttime\t1\n";
    CHECK(error.empty());
    CHECK(encoded == expected);

    Profile decoded;
    CHECK(decode_profile(encoded, decoded, &error));
    CHECK(error.empty());
    CHECK(decoded.name == "Nightly");
    CHECK(decoded.snapshots.size() == 2);
    CHECK(!decoded.snapshots.empty() && decoded.snapshots[0].id == "boot");
    CHECK(decoded.snapshots.size() > 0 &&
          decoded.snapshots[0].metrics.size() == 2 &&
          decoded.snapshots[0].metrics[0].name == "fps");
    CHECK(encode_profile(decoded) == encoded);

    SnapshotRegistry registry;
    for (const auto& snapshot : decoded.snapshots) {
        CHECK(registry.upsert(snapshot, &error));
    }
    CHECK(registry.size() == 2);
    CHECK(registry.find(std::string_view{"boot"}) != nullptr);

    Filter search;
    search.query = "FPS";
    auto results = registry.query(search);
    CHECK(results.size() == 1 && results[0].id == "boot");

    Filter tag_filter;
    tag_filter.tag = "gpu";
    tag_filter.since_ms = 20;
    tag_filter.until_ms = 20;
    results = registry.query(tag_filter);
    CHECK(results.size() == 1 && results[0].id == "boot");

    Filter chronology;
    chronology.sort_by = SortKey::captured_at;
    results = registry.query(chronology);
    CHECK(results.size() == 2 && results[0].id == "launch");
    chronology.descending = true;
    results = registry.query(chronology);
    CHECK(results.size() == 2 && results[0].id == "boot");

    Filter text_search;
    text_search.query = "cold";
    results = registry.query(text_search);
    CHECK(results.size() == 1 && results[0].id == "launch");

    const Preset* saved = find_preset(decoded, "by-id");
    results = saved == nullptr ? std::vector<Snapshot>{}
                               : apply_preset(registry, *saved);
    CHECK(saved != nullptr && results.size() == 1 &&
          results[0].id == "boot");

    CHECK(registry.erase(std::string_view{"boot"}));
    CHECK(registry.find("boot") == nullptr);
    CHECK(!registry.erase("missing"));
    CHECK(registry.upsert(boot, &error));
    CHECK(registry.size() == 2);

    Snapshot invalid;
    invalid.id = "bad";
    invalid.metrics = {{"same", 1, "ms"}, {"same", 2, "ms"}};
    CHECK(!registry.upsert(invalid, &error));
    CHECK(registry.find("bad") == nullptr);

    Preset replacement = by_id;
    replacement.filter.query = "fps";
    CHECK(upsert_preset(profile, replacement, &error));
    const Preset* updated = find_preset(profile, "by-id");
    CHECK(updated != nullptr && updated->filter.query == "fps");

    Profile escaped;
    escaped.name = "A%\tB";
    Preset special;
    special.name = "special";
    special.filter.query = "x%\ny";
    escaped.presets.push_back(special);
    const std::string escaped_text = encode_profile(escaped, &error);
    CHECK(escaped_text.find("PROFILE\tA%25%09B\n") != std::string::npos);
    CHECK(escaped_text.find("x%25%0Ay") != std::string::npos);
    Profile escaped_roundtrip;
    CHECK(decode_profile(escaped_text, escaped_roundtrip, &error));
    CHECK(escaped_roundtrip == escaped);

    Profile unchanged;
    unchanged.name = "keep";
    CHECK(!decode_profile("LUMEN-DIAGDATA\t1\nPROFILE\tbad%Q0\n",
                          unchanged, &error));
    CHECK(unchanged.name == "keep");
    CHECK(!error.empty());

    if (passed != total) {
        std::cout << "CHECK FAIL " << passed << "/" << total << '\n';
        return 1;
    }
    std::cout << "CHECK PASS " << passed << "/" << total << '\n';
    return 0;
#undef CHECK
}
