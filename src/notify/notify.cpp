#include "lumen/notify/notify.hpp"

#include <algorithm>
#include <sstream>

namespace lumen::notify {
namespace {

Reject validate_actions(const std::vector<Action>& actions) {
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (actions[i].id.empty() || actions[i].label.empty()) return Reject::bad_action;
        for (std::size_t j = i + 1; j < actions.size(); ++j)
            if (actions[i].id == actions[j].id) return Reject::duplicate_action;
    }
    return Reject::none;
}

std::string escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '%') out += "%25";
        else if (c == '|') out += "%7C";
        else if (c == '\n') out += "%0A";
        else if (c == '\r') out += "%0D";
        else out += c;
    }
    return out;
}
std::optional<std::string> unescape(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { out += s[i]; continue; }
        if (i + 2 >= s.size()) return std::nullopt;
        const std::string hex = s.substr(i + 1, 2);
        if (hex == "25") out += '%';
        else if (hex == "7C") out += '|';
        else if (hex == "0A") out += '\n';
        else if (hex == "0D") out += '\r';
        else return std::nullopt;
        i += 2;
    }
    return out;
}
std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t pos = line.find('|', start);
        if (pos == std::string::npos) { parts.push_back(line.substr(start)); break; }
        parts.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}
template <typename T>
bool parse_num(const std::string& s, T& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        const long long v = std::stoll(s, &used);
        if (used != s.size()) return false;
        out = static_cast<T>(v);
        return static_cast<long long>(out) == v;
    } catch (...) { return false; }
}
bool parse_bool(const std::string& s, bool& out) {
    if (s == "0") { out = false; return true; }
    if (s == "1") { out = true; return true; }
    return false;
}
std::string action_line(const Action& a) {
    return "A|" + escape(a.id) + "|" + escape(a.label) + "|" +
           std::to_string(static_cast<unsigned>(a.kind)) + "|" +
           (a.enabled ? "1" : "0") + "|" + (a.keep_open ? "1" : "0") + "\n";
}
std::optional<Action> parse_action(const std::vector<std::string>& p) {
    if (p.size() != 6 || p[0] != "A") return std::nullopt;
    Action a;
    unsigned kind = 0;
    auto id = unescape(p[1]);
    auto label = unescape(p[2]);
    if (!id || !label || !parse_num(p[3], kind) || kind > 3 ||
        !parse_bool(p[4], a.enabled) || !parse_bool(p[5], a.keep_open))
        return std::nullopt;
    a.id = *id; a.label = *label; a.kind = static_cast<ActionKind>(kind);
    return a;
}

}  // namespace

const char* severity_name(Severity s) {
    switch (s) {
        case Severity::info: return "info";
        case Severity::success: return "success";
        case Severity::warning: return "warning";
        case Severity::error: return "error";
        case Severity::critical: return "critical";
    }
    return "info";
}
std::int64_t default_ttl_ms(Severity s) {
    switch (s) {
        case Severity::info: return 4000;
        case Severity::success: return 4000;
        case Severity::warning: return 8000;
        case Severity::error: return 12000;
        case Severity::critical: return 0;  // persistent
    }
    return 4000;
}
const char* action_kind_name(ActionKind k) {
    switch (k) {
        case ActionKind::normal: return "normal";
        case ActionKind::primary: return "primary";
        case ActionKind::danger: return "danger";
        case ActionKind::dismiss: return "dismiss";
    }
    return "normal";
}
const char* reject_name(Reject r) {
    switch (r) {
        case Reject::none: return "none";
        case Reject::empty_title: return "empty_title";
        case Reject::bad_ttl: return "bad_ttl";
        case Reject::bad_action: return "bad_action";
        case Reject::duplicate_action: return "duplicate_action";
        case Reject::no_buttons: return "no_buttons";
        case Reject::queue_full: return "queue_full";
        case Reject::not_found: return "not_found";
        case Reject::action_not_found: return "action_not_found";
        case Reject::action_disabled: return "action_disabled";
        case Reject::not_top: return "not_top";
        case Reject::not_dismissible: return "not_dismissible";
        case Reject::empty_stack: return "empty_stack";
    }
    return "none";
}

NotifyCenter::NotifyCenter(std::size_t max_visible, std::size_t max_queue)
    : max_visible_(std::max<std::size_t>(max_visible, 1)),
      max_queue_(std::max<std::size_t>(max_queue, 1)) {}

bool NotifyCenter::operator==(const NotifyCenter& o) const {
    return max_visible_ == o.max_visible_ && max_queue_ == o.max_queue_ &&
           next_id_ == o.next_id_ && toasts_ == o.toasts_ &&
           modals_ == o.modals_ && stats_ == o.stats_;
}

PushResult NotifyCenter::push_toast(Severity severity, std::string title,
                                    std::string body, std::string dedup_key,
                                    std::int64_t now_ms, std::int64_t ttl_ms,
                                    std::vector<Action> actions) {
    if (title.empty()) return {Reject::empty_title, 0, false};
    if (ttl_ms < -1) return {Reject::bad_ttl, 0, false};
    if (const Reject r = validate_actions(actions); r != Reject::none)
        return {r, 0, false};
    expire(now_ms);
    if (!dedup_key.empty()) {
        for (Toast& t : toasts_) {
            if (t.dedup_key != dedup_key) continue;
            t.count += 1;
            if (severity > t.severity) t.severity = severity;
            t.title = std::move(title);
            t.body = std::move(body);
            if (!actions.empty()) t.actions = std::move(actions);
            const std::int64_t ttl = ttl_ms == -1 ? default_ttl_ms(t.severity) : ttl_ms;
            t.expires_ms = ttl == 0 ? 0 : now_ms + ttl;
            stats_.coalesced += 1;
            return {Reject::none, t.id, true};
        }
    }
    if (toasts_.size() >= max_queue_) {
        auto victim = std::min_element(toasts_.begin(), toasts_.end(),
            [](const Toast& a, const Toast& b) {
                if (a.severity != b.severity) return a.severity < b.severity;
                return a.id < b.id;
            });
        if (victim->severity == Severity::critical)
            return {Reject::queue_full, 0, false};
        toasts_.erase(victim);
        stats_.dropped_overflow += 1;
    }
    Toast t;
    t.id = next_id_++;
    t.severity = severity;
    t.title = std::move(title);
    t.body = std::move(body);
    t.dedup_key = std::move(dedup_key);
    t.created_ms = now_ms;
    const std::int64_t ttl = ttl_ms == -1 ? default_ttl_ms(severity) : ttl_ms;
    t.expires_ms = ttl == 0 ? 0 : now_ms + ttl;
    t.actions = std::move(actions);
    const std::uint64_t id = t.id;
    toasts_.push_back(std::move(t));
    stats_.pushed += 1;
    return {Reject::none, id, false};
}

PushResult NotifyCenter::push_modal(Severity severity, std::string title,
                                    std::string body, bool dismissible,
                                    bool blocking, std::int64_t now_ms,
                                    std::vector<Action> buttons) {
    if (title.empty()) return {Reject::empty_title, 0, false};
    if (buttons.empty()) return {Reject::no_buttons, 0, false};
    if (const Reject r = validate_actions(buttons); r != Reject::none)
        return {r, 0, false};
    Modal m;
    m.id = next_id_++;
    m.severity = severity;
    m.title = std::move(title);
    m.body = std::move(body);
    m.dismissible = dismissible;
    m.blocking = blocking;
    m.created_ms = now_ms;
    m.buttons = std::move(buttons);
    const std::uint64_t id = m.id;
    modals_.push_back(std::move(m));
    stats_.modals_pushed += 1;
    return {Reject::none, id, false};
}

std::size_t NotifyCenter::expire(std::int64_t now_ms) {
    const std::size_t before = toasts_.size();
    std::erase_if(toasts_, [now_ms](const Toast& t) { return t.expired_at(now_ms); });
    const std::size_t n = before - toasts_.size();
    stats_.expired += n;
    return n;
}

bool NotifyCenter::dismiss_toast(std::uint64_t id) {
    const auto it = std::find_if(toasts_.begin(), toasts_.end(),
                                 [id](const Toast& t) { return t.id == id; });
    if (it == toasts_.end()) return false;
    toasts_.erase(it);
    stats_.dismissed += 1;
    return true;
}

void NotifyCenter::clear_toasts(std::optional<Severity> only) {
    const std::size_t before = toasts_.size();
    std::erase_if(toasts_, [only](const Toast& t) {
        return !only || t.severity == *only;
    });
    stats_.dismissed += before - toasts_.size();
}

Reject NotifyCenter::invoke_toast_action(std::uint64_t toast_id,
                                         const std::string& action_id) {
    const auto it = std::find_if(toasts_.begin(), toasts_.end(),
                                 [toast_id](const Toast& t) { return t.id == toast_id; });
    if (it == toasts_.end()) return Reject::not_found;
    const auto a = std::find_if(it->actions.begin(), it->actions.end(),
                                [&](const Action& x) { return x.id == action_id; });
    if (a == it->actions.end()) return Reject::action_not_found;
    if (!a->enabled) return Reject::action_disabled;
    const bool keep = a->keep_open;
    stats_.actions_invoked += 1;
    if (!keep) { toasts_.erase(it); stats_.dismissed += 1; }
    return Reject::none;
}

Reject NotifyCenter::resolve_modal(std::uint64_t modal_id,
                                   const std::string& action_id) {
    if (modals_.empty()) return Reject::empty_stack;
    if (modals_.back().id != modal_id) return Reject::not_top;
    const Modal& top = modals_.back();
    const auto a = std::find_if(top.buttons.begin(), top.buttons.end(),
                                [&](const Action& x) { return x.id == action_id; });
    if (a == top.buttons.end()) return Reject::action_not_found;
    if (!a->enabled) return Reject::action_disabled;
    modals_.pop_back();
    stats_.modals_resolved += 1;
    return Reject::none;
}

Reject NotifyCenter::cancel_top_modal() {
    if (modals_.empty()) return Reject::empty_stack;
    if (!modals_.back().dismissible) return Reject::not_dismissible;
    modals_.pop_back();
    stats_.modals_cancelled += 1;
    return Reject::none;
}

std::vector<Toast> NotifyCenter::visible(std::int64_t now_ms) const {
    std::vector<Toast> live;
    for (const Toast& t : toasts_)
        if (!t.expired_at(now_ms)) live.push_back(t);
    std::sort(live.begin(), live.end(), [](const Toast& a, const Toast& b) {
        if (a.severity != b.severity) return a.severity > b.severity;
        if (a.created_ms != b.created_ms) return a.created_ms < b.created_ms;
        return a.id < b.id;
    });
    if (live.size() > max_visible_) live.resize(max_visible_);
    return live;
}

std::size_t NotifyCenter::waiting_count(std::int64_t now_ms) const {
    std::size_t live = 0;
    for (const Toast& t : toasts_)
        if (!t.expired_at(now_ms)) ++live;
    return live - visible(now_ms).size();
}

std::optional<Severity> NotifyCenter::max_toast_severity() const {
    if (toasts_.empty()) return std::nullopt;
    Severity best = Severity::info;
    for (const Toast& t : toasts_)
        if (t.severity > best) best = t.severity;
    return best;
}

std::string encode_center(const NotifyCenter& c) {
    std::ostringstream os;
    os << "LUMEN-NOTIFY|1\n";
    os << "L|" << c.max_visible() << '|' << c.max_queue() << '|' << c.next_id() << "\n";
    const Stats& s = c.stats();
    os << "S|" << s.pushed << '|' << s.coalesced << '|' << s.expired << '|'
       << s.dismissed << '|' << s.actions_invoked << '|' << s.dropped_overflow
       << '|' << s.modals_pushed << '|' << s.modals_resolved << '|'
       << s.modals_cancelled << "\n";
    for (const Toast& t : c.toasts()) {
        os << "T|" << t.id << '|' << static_cast<unsigned>(t.severity) << '|'
           << t.created_ms << '|' << t.expires_ms << '|' << t.count << '|'
           << escape(t.title) << '|' << escape(t.body) << '|'
           << escape(t.dedup_key) << '|' << t.actions.size() << "\n";
        for (const Action& a : t.actions) os << action_line(a);
    }
    for (const Modal& m : c.modals()) {
        os << "M|" << m.id << '|' << static_cast<unsigned>(m.severity) << '|'
           << m.created_ms << '|' << (m.dismissible ? 1 : 0) << '|'
           << (m.blocking ? 1 : 0) << '|' << escape(m.title) << '|'
           << escape(m.body) << '|' << m.buttons.size() << "\n";
        for (const Action& a : m.buttons) os << action_line(a);
    }
    os << "END\n";
    return os.str();
}

std::optional<NotifyCenter> decode_center(const std::string& text) {
    std::istringstream is(text);
    std::string line;
    if (!std::getline(is, line) || line != "LUMEN-NOTIFY|1") return std::nullopt;
    if (!std::getline(is, line)) return std::nullopt;
    auto p = split(line);
    std::size_t max_visible = 0, max_queue = 0;
    std::uint64_t next_id = 0;
    if (p.size() != 4 || p[0] != "L" || !parse_num(p[1], max_visible) ||
        !parse_num(p[2], max_queue) || !parse_num(p[3], next_id) ||
        max_visible == 0 || max_queue == 0 || next_id == 0)
        return std::nullopt;
    NotifyCenter center(max_visible, max_queue);
    center.next_id_ = next_id;
    if (!std::getline(is, line)) return std::nullopt;
    p = split(line);
    Stats& s = center.stats_;
    if (p.size() != 10 || p[0] != "S" || !parse_num(p[1], s.pushed) ||
        !parse_num(p[2], s.coalesced) || !parse_num(p[3], s.expired) ||
        !parse_num(p[4], s.dismissed) || !parse_num(p[5], s.actions_invoked) ||
        !parse_num(p[6], s.dropped_overflow) || !parse_num(p[7], s.modals_pushed) ||
        !parse_num(p[8], s.modals_resolved) || !parse_num(p[9], s.modals_cancelled))
        return std::nullopt;
    std::uint64_t max_id = 0;
    auto read_actions = [&](std::size_t n, std::vector<Action>& out) {
        for (std::size_t i = 0; i < n; ++i) {
            std::string aline;
            if (!std::getline(is, aline)) return false;
            auto a = parse_action(split(aline));
            if (!a) return false;
            out.push_back(*a);
        }
        return validate_actions(out) == Reject::none;
    };
    while (std::getline(is, line)) {
        if (line == "END") {
            std::string extra;
            if (std::getline(is, extra) && !extra.empty()) return std::nullopt;
            if (center.toasts_.size() > max_queue || next_id <= max_id)
                return std::nullopt;
            return center;
        }
        p = split(line);
        if (!p.empty() && p[0] == "T") {
            if (p.size() != 10) return std::nullopt;
            Toast t;
            unsigned sev = 0;
            std::size_t nactions = 0;
            auto title = unescape(p[6]);
            auto body = unescape(p[7]);
            auto key = unescape(p[8]);
            if (!parse_num(p[1], t.id) || t.id == 0 || !parse_num(p[2], sev) ||
                sev > 4 || !parse_num(p[3], t.created_ms) ||
                !parse_num(p[4], t.expires_ms) || t.expires_ms < 0 ||
                !parse_num(p[5], t.count) || t.count == 0 || !title || !body ||
                !key || title->empty() || !parse_num(p[9], nactions))
                return std::nullopt;
            t.severity = static_cast<Severity>(sev);
            t.title = *title; t.body = *body; t.dedup_key = *key;
            if (!read_actions(nactions, t.actions)) return std::nullopt;
            max_id = std::max(max_id, t.id);
            center.toasts_.push_back(std::move(t));
        } else if (!p.empty() && p[0] == "M") {
            if (p.size() != 9) return std::nullopt;
            Modal m;
            unsigned sev = 0;
            std::size_t nbuttons = 0;
            auto title = unescape(p[6]);
            auto body = unescape(p[7]);
            if (!parse_num(p[1], m.id) || m.id == 0 || !parse_num(p[2], sev) ||
                sev > 4 || !parse_num(p[3], m.created_ms) ||
                !parse_bool(p[4], m.dismissible) || !parse_bool(p[5], m.blocking) ||
                !title || !body || title->empty() || !parse_num(p[8], nbuttons) ||
                nbuttons == 0)
                return std::nullopt;
            m.severity = static_cast<Severity>(sev);
            m.title = *title; m.body = *body;
            if (!read_actions(nbuttons, m.buttons)) return std::nullopt;
            max_id = std::max(max_id, m.id);
            center.modals_.push_back(std::move(m));
        } else {
            return std::nullopt;
        }
    }
    return std::nullopt;  // missing END
}

}  // namespace lumen::notify
