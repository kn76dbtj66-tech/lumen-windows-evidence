#pragma once
// S02.07 notifications/toasts/modal model (Vega core, Photon v2).
// Deterministic, dependency-free: caller supplies monotonic time in ms.
// Model only: no OS notifications, no Qt, no TX/RDM/laser.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::notify {

enum class Severity : unsigned { info = 0, success = 1, warning = 2, error = 3, critical = 4 };
const char* severity_name(Severity s);
// Default time-to-live per severity; 0 means persistent (critical).
std::int64_t default_ttl_ms(Severity s);

enum class ActionKind : unsigned { normal = 0, primary = 1, danger = 2, dismiss = 3 };
const char* action_kind_name(ActionKind k);

struct Action {
    std::string id;            // unique within its toast/modal, non-empty
    std::string label;         // non-empty
    ActionKind kind = ActionKind::normal;
    bool enabled = true;
    bool keep_open = false;    // toast stays after invoking (e.g. "Retry" logging)
    bool operator==(const Action&) const = default;
};

struct Toast {
    std::uint64_t id = 0;
    Severity severity = Severity::info;
    std::string title;
    std::string body;
    std::string dedup_key;     // empty = never coalesces
    std::int64_t created_ms = 0;
    std::int64_t expires_ms = 0;  // 0 = persistent
    std::uint32_t count = 1;      // coalesced occurrences
    std::vector<Action> actions;
    bool operator==(const Toast&) const = default;
    bool expired_at(std::int64_t now_ms) const {
        return expires_ms > 0 && now_ms >= expires_ms;
    }
};

struct Modal {
    std::uint64_t id = 0;
    Severity severity = Severity::warning;
    std::string title;
    std::string body;
    bool dismissible = true;   // Esc/backdrop allowed
    bool blocking = true;      // blocks interaction below it
    std::int64_t created_ms = 0;
    std::vector<Action> buttons;  // at least one
    bool operator==(const Modal&) const = default;
};

enum class Reject : unsigned {
    none = 0, empty_title, bad_ttl, bad_action, duplicate_action,
    no_buttons, queue_full, not_found, action_not_found, action_disabled,
    not_top, not_dismissible, empty_stack
};
const char* reject_name(Reject r);

struct PushResult {
    Reject reject = Reject::none;
    std::uint64_t id = 0;
    bool coalesced = false;
    bool ok() const { return reject == Reject::none; }
};

struct Stats {
    std::uint64_t pushed = 0, coalesced = 0, expired = 0, dismissed = 0;
    std::uint64_t actions_invoked = 0, dropped_overflow = 0;
    std::uint64_t modals_pushed = 0, modals_resolved = 0, modals_cancelled = 0;
    bool operator==(const Stats&) const = default;
};

class NotifyCenter {
public:
    // max_visible: toasts shown at once (rest wait, severity-ordered).
    // max_queue: hard cap; overflow drops lowest-severity oldest toast
    // (critical toasts are never dropped; if all critical, push rejected).
    explicit NotifyCenter(std::size_t max_visible = 3, std::size_t max_queue = 64);

    // ttl_ms: -1 = severity default, 0 = persistent, >0 = explicit.
    PushResult push_toast(Severity severity, std::string title, std::string body,
                          std::string dedup_key, std::int64_t now_ms,
                          std::int64_t ttl_ms = -1,
                          std::vector<Action> actions = {});
    PushResult push_modal(Severity severity, std::string title, std::string body,
                          bool dismissible, bool blocking, std::int64_t now_ms,
                          std::vector<Action> buttons);

    // Removes expired toasts; returns how many expired in this call.
    std::size_t expire(std::int64_t now_ms);
    bool dismiss_toast(std::uint64_t id);
    void clear_toasts(std::optional<Severity> only = std::nullopt);
    // Invokes a toast action; dismisses the toast unless keep_open.
    Reject invoke_toast_action(std::uint64_t toast_id, const std::string& action_id);
    // Resolves top modal with a button; only the top modal is interactive.
    Reject resolve_modal(std::uint64_t modal_id, const std::string& action_id);
    Reject cancel_top_modal();  // Esc/backdrop: top must be dismissible

    // Visible window: severity desc, then oldest first. Waiting = rest.
    std::vector<Toast> visible(std::int64_t now_ms) const;
    std::size_t waiting_count(std::int64_t now_ms) const;
    std::size_t toast_count() const { return toasts_.size(); }
    const std::vector<Toast>& toasts() const { return toasts_; }
    const std::vector<Modal>& modals() const { return modals_; }
    std::size_t modal_depth() const { return modals_.size(); }
    const Modal* top_modal() const { return modals_.empty() ? nullptr : &modals_.back(); }
    bool interaction_blocked() const {
        return !modals_.empty() && modals_.back().blocking;
    }
    std::optional<Severity> max_toast_severity() const;
    const Stats& stats() const { return stats_; }
    std::size_t max_visible() const { return max_visible_; }
    std::size_t max_queue() const { return max_queue_; }
    std::uint64_t next_id() const { return next_id_; }
    bool operator==(const NotifyCenter&) const;

private:
    friend std::optional<NotifyCenter> decode_center(const std::string&);
    std::size_t max_visible_, max_queue_;
    std::uint64_t next_id_ = 1;
    std::vector<Toast> toasts_;   // insertion order
    std::vector<Modal> modals_;   // stack, back = top
    Stats stats_;
};

// Versioned text codec (queue + modal stack + limits + stats).
std::string encode_center(const NotifyCenter& center);
std::optional<NotifyCenter> decode_center(const std::string& text);

}  // namespace lumen::notify
