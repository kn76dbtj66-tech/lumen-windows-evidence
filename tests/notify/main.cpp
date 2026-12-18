#include "lumen/notify/notify.hpp"

#include <iostream>
#include <string>

namespace {
int check_count = 0;
int failed_count = 0;
#define CHECK(condition)                                                    \
    do {                                                                    \
        ++check_count;                                                      \
        if (!(condition)) {                                                 \
            ++failed_count;                                                 \
            std::cerr << "FAIL line " << __LINE__ << ": " #condition "\n";  \
        }                                                                   \
    } while (false)

using namespace lumen::notify;

Action act(const char* id, bool enabled = true, bool keep = false) {
    return Action{id, id, ActionKind::primary, enabled, keep};
}

void test_names_ttl_validation() {
    CHECK(std::string(severity_name(Severity::critical)) == "critical");
    CHECK(std::string(action_kind_name(ActionKind::danger)) == "danger");
    CHECK(std::string(reject_name(Reject::queue_full)) == "queue_full");
    CHECK(default_ttl_ms(Severity::info) == 4000);
    CHECK(default_ttl_ms(Severity::warning) == 8000);
    CHECK(default_ttl_ms(Severity::critical) == 0);
    NotifyCenter c;
    CHECK(c.push_toast(Severity::info, "", "", "", 0).reject == Reject::empty_title);
    CHECK(c.push_toast(Severity::info, "x", "", "", 0, -2).reject == Reject::bad_ttl);
    CHECK(c.push_toast(Severity::info, "x", "", "", 0, -1,
                       {Action{"", "L", ActionKind::normal, true, false}})
              .reject == Reject::bad_action);
    CHECK(c.push_toast(Severity::info, "x", "", "", 0, -1, {act("a"), act("a")})
              .reject == Reject::duplicate_action);
    CHECK(c.push_modal(Severity::warning, "m", "", true, true, 0, {}).reject ==
          Reject::no_buttons);
    CHECK(c.toast_count() == 0 && c.modal_depth() == 0);
}

void test_dedup_coalescing() {
    NotifyCenter c(3, 64);
    auto a = c.push_toast(Severity::warning, "U2", "old", "u2", 100);
    auto b = c.push_toast(Severity::error, "U2 giu", "new", "u2", 200, -1, {act("retry")});
    CHECK(a.ok() && !a.coalesced);
    CHECK(b.ok() && b.coalesced && b.id == a.id);
    CHECK(c.toast_count() == 1);
    const Toast& t = c.toasts()[0];
    CHECK(t.count == 2 && t.severity == Severity::error);  // upgraded
    CHECK(t.title == "U2 giu" && t.body == "new" && t.actions.size() == 1);
    CHECK(t.expires_ms == 200 + 12000);  // refreshed with error TTL
    CHECK(c.stats().coalesced == 1 && c.stats().pushed == 1);
    // Empty key never coalesces; expired key starts a fresh toast.
    CHECK(c.push_toast(Severity::info, "i", "", "", 300).ok());
    CHECK(c.push_toast(Severity::info, "i", "", "", 300).ok());
    CHECK(c.toast_count() == 3);
    auto fresh = c.push_toast(Severity::warning, "U2", "", "u2", 99999);
    CHECK(fresh.ok() && !fresh.coalesced && fresh.id != a.id);
    CHECK(c.stats().expired == 3);  // error toast + 2 infos expired by then
}

void test_visible_order_expiry() {
    NotifyCenter c(2, 64);
    c.push_toast(Severity::info, "info", "", "", 0);          // exp 4000
    c.push_toast(Severity::critical, "crit", "", "", 10);     // persistent
    c.push_toast(Severity::warning, "warn", "", "", 20);      // exp 8020
    c.push_toast(Severity::error, "err", "", "", 30, 1000);   // exp 1030
    auto vis = c.visible(100);
    CHECK(vis.size() == 2 && vis[0].title == "crit" && vis[1].title == "err");
    CHECK(c.waiting_count(100) == 2);
    CHECK(c.max_toast_severity() == Severity::critical);
    CHECK(c.expire(1030) == 1);          // boundary: now >= expires
    CHECK(c.expire(4000) == 1);
    CHECK(c.visible(4000).size() == 2);  // crit + warn promoted
    CHECK(c.expire(100000000) == 1);     // warn only; critical persists
    CHECK(c.toast_count() == 1 && c.toasts()[0].severity == Severity::critical);
    CHECK(c.stats().expired == 3);
}

void test_overflow() {
    NotifyCenter c(3, 3);
    c.push_toast(Severity::info, "i1", "", "", 0, 0);
    c.push_toast(Severity::warning, "w", "", "", 1, 0);
    c.push_toast(Severity::info, "i2", "", "", 2, 0);
    CHECK(c.push_toast(Severity::error, "e", "", "", 3, 0).ok());
    CHECK(c.toast_count() == 3 && c.stats().dropped_overflow == 1);
    CHECK(c.toasts()[0].title == "w");  // lowest-severity oldest dropped
    NotifyCenter crit(3, 2);
    crit.push_toast(Severity::critical, "c1", "", "", 0);
    crit.push_toast(Severity::critical, "c2", "", "", 1);
    CHECK(crit.push_toast(Severity::info, "x", "", "", 2).reject ==
          Reject::queue_full);
    // Coalescing still works when full.
    NotifyCenter full(1, 1);
    full.push_toast(Severity::info, "a", "", "k", 0, 0);
    CHECK(full.push_toast(Severity::info, "a2", "", "k", 1, 0).coalesced);
}

void test_actions_dismiss_clear() {
    NotifyCenter c;
    auto t = c.push_toast(Severity::error, "nodo", "", "", 0, 0,
                          {act("retry", true, true), act("off", false), act("close")});
    CHECK(c.invoke_toast_action(999, "retry") == Reject::not_found);
    CHECK(c.invoke_toast_action(t.id, "nope") == Reject::action_not_found);
    CHECK(c.invoke_toast_action(t.id, "off") == Reject::action_disabled);
    CHECK(c.invoke_toast_action(t.id, "retry") == Reject::none);
    CHECK(c.toast_count() == 1);  // keep_open
    CHECK(c.invoke_toast_action(t.id, "close") == Reject::none);
    CHECK(c.toast_count() == 0 && c.stats().actions_invoked == 2);
    CHECK(c.stats().dismissed == 1);
    c.push_toast(Severity::info, "a", "", "", 0, 0);
    auto w = c.push_toast(Severity::warning, "b", "", "", 0, 0);
    CHECK(!c.dismiss_toast(12345));
    CHECK(c.dismiss_toast(w.id));
    c.clear_toasts(Severity::info);
    CHECK(c.toast_count() == 0);
    CHECK(c.max_toast_severity() == std::nullopt);
}

void test_modal_stack() {
    NotifyCenter c;
    CHECK(c.cancel_top_modal() == Reject::empty_stack);
    CHECK(c.resolve_modal(1, "ok") == Reject::empty_stack);
    auto m1 = c.push_modal(Severity::warning, "Sovrascrivere?", "", true, true, 0,
                           {act("cancel"), act("ok")});
    auto m2 = c.push_modal(Severity::error, "Blackout", "", false, true, 10,
                           {act("ack"), act("off", false)});
    CHECK(c.modal_depth() == 2 && c.top_modal()->id == m2.id);
    CHECK(c.interaction_blocked());
    CHECK(c.resolve_modal(m1.id, "ok") == Reject::not_top);  // only top
    CHECK(c.cancel_top_modal() == Reject::not_dismissible);
    CHECK(c.resolve_modal(m2.id, "nope") == Reject::action_not_found);
    CHECK(c.resolve_modal(m2.id, "off") == Reject::action_disabled);
    CHECK(c.resolve_modal(m2.id, "ack") == Reject::none);
    CHECK(c.modal_depth() == 1 && c.top_modal()->id == m1.id);
    CHECK(c.cancel_top_modal() == Reject::none);  // dismissible now on top
    CHECK(c.modal_depth() == 0 && !c.interaction_blocked());
    CHECK(c.stats().modals_pushed == 2 && c.stats().modals_resolved == 1 &&
          c.stats().modals_cancelled == 1);
    auto m3 = c.push_modal(Severity::info, "info", "", true, false, 20, {act("ok")});
    CHECK(m3.ok() && !c.interaction_blocked());  // non-blocking top
}

void test_codec() {
    NotifyCenter c(2, 8);
    c.push_toast(Severity::warning, "titolo | con % pipe", "riga1\nriga2", "k|1", 5,
                 0, {act("retry", true, true)});
    c.push_toast(Severity::info, "semplice", "", "", 6);
    c.push_modal(Severity::error, "modale", "corpo", false, true, 7, {act("ack")});
    const std::string text = encode_center(c);
    auto back = decode_center(text);
    CHECK(back.has_value() && *back == c);
    CHECK(back && back->next_id() == c.next_id());
    CHECK(!decode_center("garbage"));
    CHECK(!decode_center("LUMEN-NOTIFY|2\n"));
    std::string truncated = text.substr(0, text.size() - 4);  // drop END
    CHECK(!decode_center(truncated));
    std::string bad_sev = text;
    const std::size_t pos = bad_sev.find("T|");
    bad_sev[pos + 4] = '9';  // severity digit out of range
    CHECK(!decode_center(bad_sev));
    NotifyCenter empty;
    auto empty_back = decode_center(encode_center(empty));
    CHECK(empty_back.has_value() && *empty_back == empty);
}
}  // namespace

int main() {
    test_names_ttl_validation();
    test_dedup_coalescing();
    test_visible_order_expiry();
    test_overflow();
    test_actions_dismiss_clear();
    test_modal_stack();
    test_codec();
    if (failed_count == 0)
        std::cout << "PASS " << check_count << "/" << check_count << "\n";
    else
        std::cout << "FAIL " << failed_count << "/" << check_count << "\n";
    return failed_count == 0 ? 0 : 1;
}
