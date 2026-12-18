#include "lumen/logview/logview.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <utility>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(expression)) {                                                \
            ++failures;                                                     \
            std::cout << "FAIL line " << __LINE__ << ": " #expression "\n"; \
        }                                                                   \
    } while (false)

bool has(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}

} // namespace

int main() {
    using namespace lumen::logview;

    Store clock_store(4);
    clock_store.set_clock(100);
    clock_store.log(Level::Info, "core", "started");
    CHECK(clock_store.snapshot()[0].timestamp_ms == 100);
    CHECK(clock_store.advance_clock(5));
    CHECK(clock_store.now_ms() == 105);
    CHECK(!clock_store.advance_clock(-1));
    clock_store.set_clock(std::numeric_limits<std::int64_t>::max());
    CHECK(!clock_store.advance_clock(1));

    Store ring(2);
    ring.log(Level::Info, "ui", "one");
    ring.log(Level::Warning, "ui", "two");
    ring.log(Level::Error, "ui", "three");
    const auto ring_entries = ring.snapshot();
    CHECK(ring.size() == 2);
    CHECK(ring.dropped_count() == 1);
    CHECK(ring_entries[0].sequence == 2);
    CHECK(ring_entries[1].sequence == 3);

    Store filtered(4);
    filtered.log(Level::Info, "scene", "loaded", {{"path", "/show"}});
    filtered.log(Level::Warning, "network", "retry", {{"endpoint", "local"}});
    filtered.log(Level::Debug, "scene", "verbose");
    Filter warning_filter;
    warning_filter.at_least = Level::Warning;
    warning_filter.module_contains = "NET";
    CHECK(filtered.snapshot(warning_filter).size() == 1);
    Filter search_filter;
    search_filter.search = "/SHOW";
    CHECK(filtered.snapshot(search_filter).size() == 1);
    Filter time_filter;
    time_filter.since_ms = 1;
    CHECK(filtered.snapshot(time_filter).empty());

    Store redacted(3);
    redacted.log(Level::Info, "network",
                 "password=hunter2 api_key: \"xyz\"",
                 {{"access_token", "abc123"}, {"mode", "demo"}});
    const auto secret_entry = redacted.snapshot()[0];
    CHECK(!has(secret_entry.message, "hunter2"));
    CHECK(!has(secret_entry.message, "xyz"));
    CHECK(secret_entry.fields.at("access_token") == "[REDACTED]");
    CHECK(secret_entry.fields.at("mode") == "demo");

    StringMap versions{{"app", "1.0"}, {"build", "local"}};
    StringMap config{{"password", "config-secret"}, {"mode", "demo"}};
    const auto bundle_a = make_support_bundle(redacted, versions, config);
    const auto bundle_b = make_support_bundle(redacted, versions, config);
    CHECK(bundle_a.manifest.logs_checksum == bundle_b.manifest.logs_checksum);
    CHECK(bundle_a.manifest.manifest_checksum ==
          bundle_b.manifest.manifest_checksum);
    CHECK(bundle_a.manifest.config_summary.at("password") == "[REDACTED]");

    const std::string json = export_json(bundle_a);
    const std::string text = export_text(bundle_a);
    CHECK(has(json, "\"logs_checksum\""));
    CHECK(has(json, "[REDACTED]"));
    CHECK(!has(json, "config-secret"));
    CHECK(has(text, "app=1.0"));
    CHECK(!has(text, "abc123"));

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << "\n";
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks
              << "\n";
    return 1;
}
