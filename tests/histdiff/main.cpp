#include "lumen/histdiff/histdiff.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                  \
    do {                                                                   \
        ++checks;                                                          \
        if (static_cast<bool>(expression)) {                               \
            ++passed;                                                      \
        } else {                                                           \
            std::cerr << "CHECK failed: " << #expression << '\n';          \
        }                                                                  \
    } while (false)

} // namespace

int main()
{
    using lumen::histdiff::History;
    using lumen::histdiff::State;
    using lumen::histdiff::decode;

    State root_state{
        {"change", "one"},
        {"gone", "old"},
        {"same", "x"},
    };

    History history;
    const std::string root_id = history.add("root", root_state);
    CHECK(root_id == "s1");
    CHECK(history.current() != nullptr);
    CHECK(!history.undo());

    State child_state = root_state;
    child_state["change"] = "two";
    child_state["add"] = "new";
    const std::string child_id = history.add("child", child_state);
    CHECK(child_id == "s2");
    CHECK(history.undo());
    CHECK(history.current() != nullptr);
    CHECK(history.current()->id == root_id);

    State fork_state = root_state;
    fork_state["change"] = "three";
    fork_state["fork"] = "value";
    const std::string fork_id = history.add("fork", fork_state);
    CHECK(fork_id == "s3");
    CHECK(history.last_add_was_branch());
    CHECK(history.is_branch(child_id));
    CHECK(history.is_branch(fork_id));
    CHECK(!history.is_branch(root_id));

    CHECK(!history.redo());
    CHECK(history.undo());
    CHECK(history.redo());
    CHECK(history.current() != nullptr);
    CHECK(history.current()->id == fork_id);
    CHECK(history.undo());
    CHECK(history.redo(child_id));
    CHECK(history.current() != nullptr);
    CHECK(history.current()->id == child_id);

    const auto forward_diff = history.diff(root_id, child_id);
    CHECK(forward_diff.has_value());
    if (forward_diff) {
        CHECK(forward_diff->added.size() == 1U);
        CHECK(forward_diff->added.at("add") == "new");
        CHECK(forward_diff->removed.empty());
        CHECK(forward_diff->changed.size() == 1U);
        CHECK(forward_diff->changed.at("change").before == "one");
        CHECK(forward_diff->changed.at("change").after == "two");
    }

    const auto reverse_diff = history.diff(child_id, root_id);
    CHECK(reverse_diff.has_value());
    if (reverse_diff) {
        CHECK(reverse_diff->added.empty());
        CHECK(reverse_diff->removed.size() == 1U);
        CHECK(reverse_diff->removed.at("add") == "new");
        CHECK(reverse_diff->changed.size() == 1U);
        CHECK(reverse_diff->changed.at("change").before == "two");
        CHECK(reverse_diff->changed.at("change").after == "one");
    }

    const auto same_diff = history.diff(root_id, root_id);
    CHECK(same_diff.has_value());
    if (same_diff) {
        CHECK(same_diff->added.empty());
        CHECK(same_diff->removed.empty());
        CHECK(same_diff->changed.empty());
    }
    CHECK(!history.diff(root_id, "unknown"));

    const std::vector<std::string> selected{
        "add", "change", "missing", "add"};
    const auto plan = history.plan_restore(child_id, root_id, selected);
    CHECK(plan.has_value());
    if (plan) {
        CHECK(plan->source_id == child_id);
        CHECK(plan->target_id == root_id);
        CHECK(plan->changes.size() == 2U);

        State restored = child_state;
        CHECK(history.apply_restore(*plan, restored));
        CHECK(restored.find("add") == restored.end());
        CHECK(restored.at("change") == "one");
        CHECK(restored.at("same") == "x");

        State stale = child_state;
        stale["change"] = "stale";
        const State stale_before = stale;
        CHECK(!history.apply_restore(*plan, stale));
        CHECK(stale == stale_before);
    }

    const auto empty_plan = history.plan_restore(child_id, root_id, {});
    CHECK(empty_plan.has_value());
    if (empty_plan) {
        CHECK(empty_plan->changes.empty());
    }
    CHECK(!history.plan_restore("unknown", root_id, selected));

    const std::string encoded = history.encode();
    CHECK(encoded == history.encode());

    std::string decode_error;
    const auto decoded = decode(encoded, &decode_error);
    CHECK(decoded.has_value());
    CHECK(decode_error.empty());
    if (decoded) {
        CHECK(decoded->encode() == encoded);
        CHECK(decoded->snapshots().size() == 3U);
        CHECK(decoded->is_branch(child_id));
        CHECK(decoded->is_branch(fork_id));
        CHECK(decoded->current() != nullptr);
        if (decoded->current() != nullptr) {
            CHECK(decoded->current()->id == child_id);
        }
    }

    std::string corrupted = encoded;
    corrupted[0] = 'X';
    CHECK(!decode(corrupted, &decode_error).has_value());
    CHECK(!decode_error.empty());

    History binary_history;
    State binary_state;
    binary_state.emplace(std::string("k\0x", 3), std::string("v\0z", 3));
    binary_history.add(std::string("n\0m", 3), binary_state);
    const auto binary_decoded = decode(binary_history.encode());
    CHECK(binary_decoded.has_value());
    if (binary_decoded && binary_decoded->current() != nullptr) {
        CHECK(binary_decoded->current()->name == std::string("n\0m", 3));
        CHECK(binary_decoded->current()->state.at(
                  std::string("k\0x", 3)) == std::string("v\0z", 3));
    } else {
        CHECK(false);
        CHECK(false);
    }

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << passed << '/' << checks << '\n';
    return 1;
}
