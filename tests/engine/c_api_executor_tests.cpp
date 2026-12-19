#include "lumen/engine/c_api.h"
#include <cmath>
#include <cstring>
#include <iostream>
#include <string>

namespace {
int checks = 0;
int failures = 0;

#define CHECK(expr) \
    do { \
        ++checks; \
        if (!(expr)) { \
            ++failures; std::cerr << "c_api_executor check failed line " << __LINE__ << ": " #expr "\n"; \
        } \
    } while (false)

std::string boundedString(const char* data, std::size_t size) {
    const auto* end = static_cast<const char*>(std::memchr(data, '\0', size));
    return end ? std::string(data, static_cast<std::size_t>(end - data))
               : std::string(data, size);
}

std::string listJson(LumenEngine* engine) {
    char buffer[65536]{};
    if (lumen_engine_executor_list_json(engine, buffer, sizeof(buffer)) < 0) {
        return {};
    }
    return boundedString(buffer, sizeof(buffer));
}

bool contains(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}

std::string lastError(LumenEngine* engine) {
    char buffer[4096]{};
    lumen_engine_last_error(engine, buffer, sizeof(buffer));
    return boundedString(buffer, sizeof(buffer));
}

LumenEngine* makeImportedDemo() {
    LumenEngine* engine = lumen_engine_create_demo();
    if (engine != nullptr) {
        lumen_engine_executor_import_project(engine);
    }
    return engine;
}
}

int runCApiExecutorTests() {
    checks = 0;
    failures = 0;

    {
        LumenEngine* engine = lumen_engine_create_demo();
        CHECK(engine != nullptr);
        if (engine != nullptr) {
            const int imported = lumen_engine_executor_import_project(engine);
            CHECK(imported >= 2);
            CHECK(lumen_engine_executor_import_project(engine) == imported);
            CHECK(lumen_engine_executor_count(engine) >= 2);
            CHECK(lumen_engine_executor_current_page(engine) == 1);
            const std::string json = listJson(engine);
            CHECK(!json.empty());
            CHECK(contains(json, "Main"));
            CHECK(contains(json, "House"));
            CHECK(contains(json, "\"currentPage\":1"));
            lumen_engine_destroy(engine);
        }
    }

    {
        LumenEngine* engine = makeImportedDemo();
        CHECK(engine != nullptr);
        if (engine != nullptr) {
            CHECK(lumen_engine_executor_count(engine) >= 2);
            CHECK(lumen_engine_executor_active_count(engine) >= 1);  // Main fader 1 autoStart
            CHECK(lumen_engine_executor_go(engine, 1, 1) != 0);
            CHECK(lumen_engine_executor_active_count(engine) >= 1);
            CHECK(lumen_engine_advance(engine, 0.3) != 0);
            CHECK(lumen_engine_executor_goto_cue(engine, 1, 1, 2.0) != 0);
            CHECK(lumen_engine_advance(engine, 0.3) != 0);
            CHECK(lumen_engine_executor_go_back(engine, 1, 1) != 0);
            CHECK(lumen_engine_executor_assert(engine, 1, 1) != 0);
            CHECK(lumen_engine_executor_tap(engine, 1, 1) != 0);
            CHECK(lumen_engine_executor_button(engine, 1, 2, 1) != 0);
            CHECK(lumen_engine_executor_button(engine, 1, 2, 0) != 0);
            CHECK(lumen_engine_executor_set_fader(engine, 1, 2, 0.5) != 0);
            CHECK(lumen_engine_executor_set_fader_physical(engine, 1, 2, 0.5) != 0);
            CHECK(lumen_engine_executor_set_flash(engine, 1, 2, 1) != 0);
            CHECK(lumen_engine_executor_set_flash(engine, 1, 2, 0) != 0);
            CHECK(lumen_engine_executor_set_swap(engine, 1, 1, 1) != 0);
            CHECK(lumen_engine_executor_set_swap(engine, 1, 1, 0) != 0);
            CHECK(lumen_engine_executor_set_temp(engine, 1, 1, 1) != 0);
            CHECK(lumen_engine_executor_set_temp(engine, 1, 1, 0) != 0);
            CHECK(lumen_engine_executor_pause(engine, 1, 1, 1) != 0);
            CHECK(lumen_engine_executor_pause(engine, 1, 1, 0) != 0);
            CHECK(lumen_engine_executor_set_chase_running(engine, 1, 1, 1) == 0);  // no chase on Main seq: honest reject
            CHECK(!lastError(engine).empty());
            CHECK(lumen_engine_executor_chase_step(engine, 1, 1) != 0);
            CHECK(lumen_engine_executor_set_chase_running(engine, 1, 1, 0) != 0);
            CHECK(lumen_engine_executor_set_chase_bpm(engine, 1, 1, 120.0) != 0);
            CHECK(lumen_engine_executor_go(engine, 1, 2) != 0);
            CHECK(lumen_engine_executor_kill_others(engine, 1, 1) != 0);
            const int activeBeforeRelease = lumen_engine_executor_active_count(engine);
            CHECK(lumen_engine_executor_release(engine, 1, 1) != 0);
            CHECK(lumen_engine_advance(engine, 1.5) != 0);
            CHECK(lumen_engine_executor_active_count(engine) <= activeBeforeRelease);
            lumen_engine_destroy(engine);
        }
    }

    {
        LumenEngine* engine = makeImportedDemo();
        CHECK(engine != nullptr);
        if (engine != nullptr) {
            CHECK(lumen_engine_executor_add_page(engine, 2, "B") != 0);
            CHECK(lumen_engine_executor_copy_page(engine, 1, 3, 0) != 0);
            CHECK(lumen_engine_executor_set_page(engine, 2, 0) != 0);
            CHECK(lumen_engine_executor_current_page(engine) == 2);
            CHECK(lumen_engine_executor_next_page(engine, 0) != 0);
            CHECK(lumen_engine_executor_current_page(engine) == 3);
            CHECK(lumen_engine_executor_prev_page(engine, 0) != 0);
            CHECK(lumen_engine_executor_current_page(engine) == 2);
            CHECK(lumen_engine_executor_set_page(engine, 1, 0) != 0);
            CHECK(lumen_engine_executor_current_page(engine) == 1);
            CHECK(lumen_engine_executor_add_page(engine, 4, "Temporary") != 0);
            CHECK(lumen_engine_executor_remove_page(engine, 4) != 0);
            CHECK(lumen_engine_executor_set_page(engine, 2, 7) == 0);
            CHECK(!lastError(engine).empty());
            lumen_engine_destroy(engine);
        }
    }

    {
        LumenEngine* engine = makeImportedDemo();
        CHECK(engine != nullptr);
        if (engine != nullptr) {
            CHECK(lumen_engine_executor_add_page(engine, 2, "Custom") != 0);
            CHECK(lumen_engine_executor_store_cue(
                      engine, 90, 1.0, "Custom cue", 0.2,
                      "11:DIMMER=0.9;11:RED=1") != 0);
            CHECK(lumen_engine_executor_store_cue(
                      engine, 90, 2.0, "Bad CSV", 0.2,
                      "11DIMMER") == 0);
            CHECK(!lastError(engine).empty());
            CHECK(lumen_engine_executor_store_cue(
                      engine, 90, 3.0, "Unknown attribute", 0.2,
                      "11:NOPE=1") == 0);
            CHECK(!lastError(engine).empty());
            CHECK(lumen_engine_executor_assign(engine, 2, 1, 90, "Custom", 20) != 0);
            CHECK(lumen_engine_executor_go(engine, 2, 1) != 0);
            CHECK(lumen_engine_advance(engine, 0.2) != 0);

            char explainBuffer[8192]{};
            const int explainResult =
                lumen_engine_executor_explain(engine, 11, "DIMMER",
                                              explainBuffer, sizeof(explainBuffer));
            const std::string explanation =
                boundedString(explainBuffer, sizeof(explainBuffer));
            CHECK(explainResult >= 0);
            CHECK(!explanation.empty());
            CHECK(explanation.size() > 10);
            CHECK(contains(explanation, "executor") ||
                  contains(explanation, "Executor") ||
                  contains(explanation, "90") ||
                  contains(explanation, "20") ||
                  contains(explanation, "priority"));

            CHECK(lumen_engine_executor_set_group_master(engine, 1, 0.5) != 0);
            CHECK(std::abs(lumen_engine_executor_group_master(engine, 1) - 0.5) < 0.01);
            CHECK(lumen_engine_executor_set_group_position_master(engine, 1, 0.5) != 0);
            CHECK(std::abs(lumen_engine_executor_group_position_master(engine, 1) - 0.5) < 0.01);

            char mastersBuffer[8192]{};
            CHECK(lumen_engine_group_masters_json(
                      engine, mastersBuffer, sizeof(mastersBuffer)) >= 0);
            const std::string masters =
                boundedString(mastersBuffer, sizeof(mastersBuffer));
            CHECK(!masters.empty());
            CHECK(contains(masters, "1"));

            CHECK(lumen_engine_executor_import_sequence(engine, 1, 2, 2, 10) != 0);
            CHECK(lumen_engine_executor_move(engine, 2, 1, 2, 3, 0) != 0);
            CHECK(lumen_engine_executor_swap(engine, 2, 2, 2, 3) != 0);
            CHECK(lumen_engine_executor_unassign(engine, 2, 2) != 0);
            CHECK(lumen_engine_executor_unassign(engine, 2, 3) != 0);

            CHECK(lumen_engine_executor_release_all(engine) >= 1);
            CHECK(lumen_engine_advance(engine, 1.5) != 0);
            CHECK(lumen_engine_executor_remove_cue(engine, 90, 1.0) != 0);
            CHECK(lumen_engine_executor_remove_sequence(engine, 90) != 0);
            lumen_engine_destroy(engine);
        }
    }

    {
        LumenEngine* engine = makeImportedDemo();
        CHECK(engine != nullptr);
        if (engine != nullptr) {
            CHECK(lumen_engine_executor_tap_global(engine) != 0);
            CHECK(lumen_engine_advance(engine, 0.5) != 0);
            CHECK(lumen_engine_executor_tap_global(engine) != 0);
            CHECK(lumen_engine_executor_global_bpm(engine) > 0.0);
            CHECK(lumen_engine_executor_sync_beat(engine, 128.0) != 0);
            CHECK(lumen_engine_executor_global_bpm(engine) > 0.0);  // syncBeat drives chase overrides, tap owns global BPM
            CHECK(lumen_engine_executor_set_global_rate(engine, 1.5) != 0);
            CHECK(std::abs(lumen_engine_executor_global_rate(engine) - 1.5) < 0.01);
            CHECK(lumen_engine_executor_go(engine, 1, 1) != 0);
            CHECK(lumen_engine_executor_release_all(engine) >= 1);
            CHECK(lumen_engine_advance(engine, 1.5) != 0);
            lumen_engine_destroy(engine);
        }
    }

    {
        LumenEngine* engine = makeImportedDemo();
        CHECK(engine != nullptr);
        if (engine != nullptr) {
            CHECK(lumen_engine_executor_go(engine, 9, 9) == 0);
            CHECK(!lastError(engine).empty());
            char explainBuffer[256]{};
            CHECK(lumen_engine_executor_explain(
                      engine, 11, nullptr, explainBuffer, sizeof(explainBuffer)) == -1);
            lumen_engine_destroy(engine);
        }
    }

    {
        char buffer[65536]{};
        lumen_engine_last_error(nullptr, buffer, sizeof(buffer));
        lumen_engine_destroy(nullptr);

        CHECK(lumen_engine_advance(nullptr, 0.1) == 0);
        CHECK(lumen_engine_executor_import_project(nullptr) == 0);
        CHECK(lumen_engine_executor_count(nullptr) == 0);
        CHECK(lumen_engine_executor_active_count(nullptr) == 0);
        CHECK(lumen_engine_executor_current_page(nullptr) == 0);
        CHECK(lumen_engine_executor_list_json(nullptr, buffer, sizeof(buffer)) == -1);
        CHECK(lumen_engine_executor_go(nullptr, 1, 1) == 0);
        CHECK(lumen_engine_executor_go_back(nullptr, 1, 1) == 0);
        CHECK(lumen_engine_executor_assert(nullptr, 1, 1) == 0);
        CHECK(lumen_engine_executor_release(nullptr, 1, 1) == 0);
        CHECK(lumen_engine_executor_kill_others(nullptr, 1, 1) == 0);
        CHECK(lumen_engine_executor_chase_step(nullptr, 1, 1) == 0);
        CHECK(lumen_engine_executor_tap(nullptr, 1, 1) == 0);
        CHECK(lumen_engine_executor_goto_cue(nullptr, 1, 1, 1.0) == 0);
        CHECK(lumen_engine_executor_pause(nullptr, 1, 1, 1) == 0);
        CHECK(lumen_engine_executor_button(nullptr, 1, 1, 1) == 0);
        CHECK(lumen_engine_executor_set_flash(nullptr, 1, 1, 1) == 0);
        CHECK(lumen_engine_executor_set_swap(nullptr, 1, 1, 1) == 0);
        CHECK(lumen_engine_executor_set_temp(nullptr, 1, 1, 1) == 0);
        CHECK(lumen_engine_executor_set_chase_running(nullptr, 1, 1, 1) == 0);
        CHECK(lumen_engine_executor_set_fader(nullptr, 1, 1, 0.5) == 0);
        CHECK(lumen_engine_executor_set_fader_physical(nullptr, 1, 1, 0.5) == 0);
        CHECK(lumen_engine_executor_set_chase_bpm(nullptr, 1, 1, 120.0) == 0);
        CHECK(lumen_engine_executor_release_all(nullptr) == 0);
        CHECK(lumen_engine_executor_set_page(nullptr, 1, 0) == 0);
        CHECK(lumen_engine_executor_next_page(nullptr, 0) == 0);
        CHECK(lumen_engine_executor_prev_page(nullptr, 0) == 0);
        CHECK(lumen_engine_executor_add_page(nullptr, 2, "B") == 0);
        CHECK(lumen_engine_executor_remove_page(nullptr, 2) == 0);
        CHECK(lumen_engine_executor_copy_page(nullptr, 1, 2, 0) == 0);
        CHECK(lumen_engine_executor_assign(nullptr, 1, 1, 90, "Null", 20) == 0);
        CHECK(lumen_engine_executor_unassign(nullptr, 1, 1) == 0);
        CHECK(lumen_engine_executor_move(nullptr, 1, 1, 2, 2, 0) == 0);
        CHECK(lumen_engine_executor_swap(nullptr, 1, 1, 2, 2) == 0);
        CHECK(lumen_engine_executor_import_sequence(nullptr, 90, 1, 1, 20) == 0);
        CHECK(lumen_engine_executor_remove_sequence(nullptr, 90) == 0);
        CHECK(lumen_engine_executor_remove_cue(nullptr, 90, 1.0) == 0);
        CHECK(lumen_engine_executor_store_cue(
                  nullptr, 90, 1.0, "Null", 0.1, "11:DIMMER=0.9") == 0);
        CHECK(lumen_engine_executor_set_group_master(nullptr, 1, 0.5) == 0);
        CHECK(lumen_engine_executor_set_group_position_master(nullptr, 1, 0.5) == 0);
        CHECK(lumen_engine_executor_group_master(nullptr, 1) == 0.0);
        CHECK(lumen_engine_executor_group_position_master(nullptr, 1) == 0.0);
        CHECK(lumen_engine_group_masters_json(nullptr, buffer, sizeof(buffer)) == -1);
        CHECK(lumen_engine_executor_explain(nullptr, 11, "DIMMER", buffer, sizeof(buffer)) == -1);
        CHECK(lumen_engine_executor_tap_global(nullptr) == 0);
        CHECK(lumen_engine_executor_global_bpm(nullptr) == 0.0);
        CHECK(lumen_engine_executor_sync_beat(nullptr, 128.0) == 0);
        CHECK(lumen_engine_executor_set_global_rate(nullptr, 1.5) == 0);
        CHECK(lumen_engine_executor_global_rate(nullptr) == 0.0);
        CHECK(lumen_engine_dmx_channel(nullptr, 1, 1) == 0);
        CHECK(lumen_engine_executor_state_export(nullptr, buffer,
                                                 sizeof(buffer)) == -1);
        CHECK(lumen_engine_executor_state_import(nullptr, "x") == 0);
        CHECK(lumen_engine_executor_state_last_dropped(nullptr) == 0);
        CHECK(lumen_engine_show_save(nullptr, "x.lumen") == 0);
        CHECK(lumen_engine_show_load(nullptr, "x.lumen") == 0);
    }

    // Persistence: state export/import + whole-show save/load.
    {
        LumenEngine* a = lumen_engine_create_demo();
        CHECK(a != nullptr);
        CHECK(lumen_engine_executor_import_project(a) > 0);
        CHECK(lumen_engine_executor_add_page(a, 2, "Extra") == 1);
        CHECK(lumen_engine_executor_store_cue(
                  a, 90, 1.0, "Persist", 0.0, "11:DIMMER=0.9;11:RED=1") == 1);
        CHECK(lumen_engine_executor_assign(a, 2, 1, 90, "Persisted", 20) == 1);
        CHECK(lumen_engine_executor_go(a, 2, 1) == 1);
        CHECK(lumen_engine_executor_set_fader(a, 2, 1, 0.7) == 1);
        CHECK(lumen_engine_executor_set_group_master(a, 2, 0.6) == 1);
        CHECK(lumen_engine_executor_set_page(a, 2, 0) == 1);

        const int needed = lumen_engine_executor_state_export(a, nullptr, 0);
        CHECK(needed > 0);
        std::string state(static_cast<std::size_t>(needed) + 1, '\0');
        CHECK(lumen_engine_executor_state_export(
                  a, state.data(), static_cast<int>(state.size())) == needed);
        state.resize(static_cast<std::size_t>(needed));
        CHECK(state.find("LUMEN-SHOWEXEC 1") == 0);

        LumenEngine* b = lumen_engine_create_demo();
        CHECK(b != nullptr);
        CHECK(lumen_engine_executor_state_import(b, state.c_str()) == 1);
        CHECK(lumen_engine_executor_state_last_dropped(b) == 0);
        CHECK(lumen_engine_executor_current_page(b) == 2);
        CHECK(std::abs(lumen_engine_executor_group_master(b, 2) - 0.6) < 1e-9);
        CHECK(listJson(b).find("Persisted") != std::string::npos);
        CHECK(lumen_engine_executor_state_import(b, "garbage") == 0);
        CHECK(lumen_engine_executor_state_import(b, nullptr) == 0);
        CHECK(lumen_engine_executor_current_page(b) == 2);  // atomic

        const char* path = "/tmp/lumen-capi-exec-persist.lumen";
        CHECK(lumen_engine_show_save(a, path) == 1);
        CHECK(lumen_engine_show_save(a, nullptr) == 0);
        LumenEngine* c = lumen_engine_create_demo();
        CHECK(c != nullptr);
        CHECK(lumen_engine_show_load(c, path) == 1);
        CHECK(lumen_engine_executor_current_page(c) == 2);
        CHECK(std::abs(lumen_engine_executor_group_master(c, 2) - 0.6) < 1e-9);
        CHECK(lumen_engine_show_load(c, "/tmp/lumen-no-such-show.lumen") == 0);
        CHECK(lumen_engine_executor_current_page(c) == 2);  // untouched
        lumen_engine_destroy(a);
        lumen_engine_destroy(b);
        lumen_engine_destroy(c);
    }

    std::cout << "c_api_executor: " << checks << " checks, "
              << failures << " failures\n";
    return failures;
}
