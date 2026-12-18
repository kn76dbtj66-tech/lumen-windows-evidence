// converse7: repair planning, topic agenda, commitment ledger.
#include "lumen/converse7/converse7.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>

namespace lumen::converse7 {

// ---------------------------------------------------------------- repair
const char* failureKindName(FailureKind k) {
    switch (k) {
        case FailureKind::NotUnderstood: return "not-understood";
        case FailureKind::Ambiguous: return "ambiguous";
        case FailureKind::MissingSlot: return "missing-slot";
        case FailureKind::Contradiction: return "contradiction";
        case FailureKind::LowConfidence: return "low-confidence";
        case FailureKind::OutOfScope: return "out-of-scope";
        case FailureKind::ToolFailed: return "tool-failed";
        case FailureKind::UserFrustrated: return "user-frustrated";
    }
    return "unknown";
}

const char* repairStrategyName(RepairStrategy s) {
    switch (s) {
        case RepairStrategy::Rephrase: return "rephrase";
        case RepairStrategy::OfferChoices: return "offer-choices";
        case RepairStrategy::GiveExample: return "give-example";
        case RepairStrategy::AskSpelling: return "ask-spelling";
        case RepairStrategy::ConfirmReadback: return "confirm-readback";
        case RepairStrategy::NarrowScope: return "narrow-scope";
        case RepairStrategy::EscalateHuman: return "escalate-human";
        case RepairStrategy::ApologizeAndReset: return "apologize-reset";
        case RepairStrategy::ShowState: return "show-state";
    }
    return "unknown";
}

void RepairPlanner::record(RepairStrategy s, bool success) {
    auto& p = stats_[s];
    if (success) ++p.first;
    ++p.second;
}
std::optional<double> RepairPlanner::successRate(RepairStrategy s) const {
    auto it = stats_.find(s);
    if (it == stats_.end() || it->second.second == 0) return std::nullopt;
    return static_cast<double>(it->second.first) / it->second.second;
}
int RepairPlanner::samples(RepairStrategy s) const {
    auto it = stats_.find(s);
    return it == stats_.end() ? 0 : it->second.second;
}

std::vector<RepairStrategy> RepairPlanner::plan(FailureKind kind,
                                                int attempt, double stakes,
                                                bool voiceChannel) const {
    using S = RepairStrategy;
    std::vector<S> base;
    switch (kind) {
        case FailureKind::NotUnderstood:
            base = {S::Rephrase, S::GiveExample, S::OfferChoices,
                    S::AskSpelling, S::NarrowScope, S::EscalateHuman};
            break;
        case FailureKind::Ambiguous:
            base = {S::OfferChoices, S::ConfirmReadback, S::ShowState,
                    S::NarrowScope, S::Rephrase, S::EscalateHuman};
            break;
        case FailureKind::MissingSlot:
            base = {S::OfferChoices, S::GiveExample, S::Rephrase,
                    S::ShowState, S::EscalateHuman};
            break;
        case FailureKind::Contradiction:
            base = {S::ShowState, S::ConfirmReadback, S::OfferChoices,
                    S::NarrowScope, S::EscalateHuman};
            break;
        case FailureKind::LowConfidence:
            base = {S::ConfirmReadback, S::OfferChoices, S::AskSpelling,
                    S::Rephrase, S::EscalateHuman};
            break;
        case FailureKind::OutOfScope:
            base = {S::NarrowScope, S::GiveExample, S::ShowState,
                    S::EscalateHuman};
            break;
        case FailureKind::ToolFailed:
            base = {S::ShowState, S::ApologizeAndReset, S::NarrowScope,
                    S::EscalateHuman};
            break;
        case FailureKind::UserFrustrated:
            base = {S::ApologizeAndReset, S::OfferChoices, S::ShowState,
                    S::EscalateHuman, S::Rephrase};
            break;
    }
    // Score: earlier base position is better; adjustments are bounded
    // so learning can reorder neighbours, not invert the whole plan.
    struct Scored { S s; double score; int idx; };
    std::vector<Scored> scored;
    for (int i = 0; i < static_cast<int>(base.size()); ++i) {
        double score = -static_cast<double>(i);
        S s = base[static_cast<std::size_t>(i)];
        if (clamp01(stakes) >= 0.7 && s == S::ConfirmReadback &&
            (kind == FailureKind::Ambiguous ||
             kind == FailureKind::LowConfidence ||
             kind == FailureKind::Contradiction))
            score += 3.0;
        if (voiceChannel && s == S::AskSpelling) score -= 1.5;
        if (attempt >= 2 && s == S::EscalateHuman) score += 2.0;
        if (attempt >= 2 && s == S::ApologizeAndReset &&
            kind == FailureKind::UserFrustrated)
            score += 1.5;
        if (attempt >= 3 && s == S::Rephrase) score -= 2.0;
        if (samples(s) >= 3) {
            double rate = *successRate(s);
            score += (rate - 0.5) * 3.0;  // -1.5 .. +1.5
        }
        scored.push_back({s, score, i});
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const Scored& a, const Scored& b) {
                         if (a.score != b.score) return a.score > b.score;
                         return a.idx < b.idx;
                     });
    std::vector<S> out;
    for (auto& sc : scored) out.push_back(sc.s);
    return out;
}

// ---------------------------------------------------------------- agenda
const char* agendaStateName(AgendaState s) {
    switch (s) {
        case AgendaState::Pending: return "pending";
        case AgendaState::Active: return "active";
        case AgendaState::Done: return "done";
        case AgendaState::Dropped: return "dropped";
    }
    return "unknown";
}

AgendaItem* Agenda::find(const std::string& id) {
    for (auto& it : items_)
        if (it.id == id) return &it;
    return nullptr;
}

bool Agenda::push(AgendaItem item) {
    if (item.id.empty() || item.title.empty() || find(item.id) ||
        items_.size() >= kMaxItems)
        return false;
    item.state = AgendaState::Pending;
    if (item.updatedAt == 0) item.updatedAt = item.createdAt;
    items_.push_back(std::move(item));
    return true;
}

bool Agenda::activate(const std::string& id, std::int64_t now) {
    AgendaItem* target = find(id);
    if (!target || target->state == AgendaState::Done ||
        target->state == AgendaState::Dropped)
        return false;
    for (auto& it : items_)
        if (it.state == AgendaState::Active && it.id != id) {
            it.state = AgendaState::Pending;
            it.updatedAt = now;
        }
    target->state = AgendaState::Active;
    target->updatedAt = now;
    return true;
}

bool Agenda::complete(const std::string& id, std::int64_t now) {
    AgendaItem* it = find(id);
    if (!it || it->state == AgendaState::Done ||
        it->state == AgendaState::Dropped)
        return false;
    it->state = AgendaState::Done;
    it->updatedAt = now;
    stack_.erase(std::remove(stack_.begin(), stack_.end(), id), stack_.end());
    return true;
}

bool Agenda::drop(const std::string& id, std::int64_t now) {
    AgendaItem* it = find(id);
    if (!it || it->state == AgendaState::Done ||
        it->state == AgendaState::Dropped)
        return false;
    it->state = AgendaState::Dropped;
    it->updatedAt = now;
    stack_.erase(std::remove(stack_.begin(), stack_.end(), id), stack_.end());
    return true;
}

bool Agenda::digress(AgendaItem item, std::int64_t now) {
    auto cur = current();
    std::string id = item.id;
    if (!push(std::move(item))) return false;
    if (cur) stack_.push_back(cur->id);
    return activate(id, now);
}

std::optional<AgendaItem> Agenda::returnToPrevious(std::int64_t now) {
    if (auto cur = current()) complete(cur->id, now);
    while (!stack_.empty()) {
        std::string id = stack_.back();
        stack_.pop_back();
        AgendaItem* it = find(id);
        if (it && it->state == AgendaState::Pending) {
            activate(id, now);
            return current();
        }
    }
    return std::nullopt;
}

std::optional<AgendaItem> Agenda::current() const {
    for (const auto& it : items_)
        if (it.state == AgendaState::Active) return it;
    return std::nullopt;
}

std::vector<AgendaItem> Agenda::pending() const {
    std::vector<AgendaItem> out;
    for (const auto& it : items_)
        if (it.state == AgendaState::Pending) out.push_back(it);
    std::stable_sort(out.begin(), out.end(),
                     [](const AgendaItem& a, const AgendaItem& b) {
                         return a.priority > b.priority;
                     });
    return out;
}

std::vector<AgendaItem> Agenda::stale(std::int64_t now,
                                      std::int64_t maxAge) const {
    std::vector<AgendaItem> out;
    for (const auto& it : items_)
        if ((it.state == AgendaState::Pending ||
             it.state == AgendaState::Active) &&
            now - it.updatedAt > maxAge)
            out.push_back(it);
    return out;
}

namespace {
std::string checksumLine(const std::string& body) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%016llx",
                  static_cast<unsigned long long>(fnv1a64(body)));
    return std::string("checksum\t") + buf + "\n";
}
bool verifyChecksum(const std::string& data, std::string& body,
                    std::string* error) {
    auto pos = data.rfind("checksum\t");
    if (pos == std::string::npos) {
        if (error) *error = "missing checksum";
        return false;
    }
    body = data.substr(0, pos);
    if (data.substr(pos) != checksumLine(body)) {
        if (error) *error = "checksum mismatch";
        return false;
    }
    return true;
}
std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        auto pos = line.find('\t', start);
        if (pos == std::string::npos) {
            out.push_back(line.substr(start));
            break;
        }
        out.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}
std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < s.size()) {
        auto pos = s.find('\n', start);
        if (pos == std::string::npos) {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}
bool parseI64(const std::string& s, std::int64_t& v) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        v = std::stoll(s, &used);
        return used == s.size();
    } catch (...) {
        return false;
    }
}
}  // namespace

std::string Agenda::serialize() const {
    std::string body = "lumen-converse7-agenda\t1\n";
    for (const auto& it : items_) {
        body += "item\t" + escapeField(it.id) + "\t" +
                escapeField(it.title) + "\t" + agendaStateName(it.state) +
                "\t" + std::to_string(it.priority) + "\t" +
                std::to_string(it.createdAt) + "\t" +
                std::to_string(it.updatedAt) + "\n";
    }
    for (const auto& id : stack_)
        body += "stack\t" + escapeField(id) + "\n";
    return body + checksumLine(body);
}

std::optional<Agenda> Agenda::deserialize(const std::string& data,
                                          std::string* error) {
    std::string body;
    if (!verifyChecksum(data, body, error)) return std::nullopt;
    auto lines = splitLines(body);
    if (lines.empty() || lines[0] != "lumen-converse7-agenda\t1") {
        if (error) *error = "bad header";
        return std::nullopt;
    }
    Agenda ag;
    std::set<std::string> seen;
    int active = 0;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        auto f = splitTabs(lines[i]);
        if (f.size() == 2 && f[0] == "stack") {
            auto id = unescapeField(f[1]);
            if (!id || !seen.count(*id)) {
                if (error) *error = "bad stack entry";
                return std::nullopt;
            }
            ag.stack_.push_back(*id);
            continue;
        }
        if (f.size() != 7 || f[0] != "item") {
            if (error) *error = "bad item line";
            return std::nullopt;
        }
        auto id = unescapeField(f[1]);
        auto title = unescapeField(f[2]);
        std::int64_t prio = 0, created = 0, updated = 0;
        if (!id || !title || id->empty() || seen.count(*id) ||
            !parseI64(f[4], prio) || !parseI64(f[5], created) ||
            !parseI64(f[6], updated) || ag.items_.size() >= kMaxItems) {
            if (error) *error = "bad item fields";
            return std::nullopt;
        }
        AgendaItem it;
        it.id = *id;
        it.title = *title;
        it.priority = static_cast<int>(prio);
        it.createdAt = created;
        it.updatedAt = updated;
        if (f[3] == "pending") it.state = AgendaState::Pending;
        else if (f[3] == "active") { it.state = AgendaState::Active; ++active; }
        else if (f[3] == "done") it.state = AgendaState::Done;
        else if (f[3] == "dropped") it.state = AgendaState::Dropped;
        else {
            if (error) *error = "bad state";
            return std::nullopt;
        }
        seen.insert(it.id);
        ag.items_.push_back(it);
    }
    if (active > 1) {
        if (error) *error = "multiple active";
        return std::nullopt;
    }
    return ag;
}

// ------------------------------------------------------------ commitments
const char* commitmentStateName(CommitmentState s) {
    switch (s) {
        case CommitmentState::Open: return "open";
        case CommitmentState::Fulfilled: return "fulfilled";
        case CommitmentState::Cancelled: return "cancelled";
    }
    return "unknown";
}

bool CommitmentLedger::add(Commitment c) {
    if (c.id.empty() || trim(c.what).empty() || items_.size() >= kMaxItems)
        return false;
    for (const auto& it : items_)
        if (it.id == c.id) return false;
    items_.push_back(std::move(c));
    return true;
}
bool CommitmentLedger::fulfill(const std::string& id) {
    for (auto& it : items_)
        if (it.id == id && it.state == CommitmentState::Open) {
            it.state = CommitmentState::Fulfilled;
            return true;
        }
    return false;
}
bool CommitmentLedger::cancel(const std::string& id) {
    for (auto& it : items_)
        if (it.id == id && it.state == CommitmentState::Open) {
            it.state = CommitmentState::Cancelled;
            return true;
        }
    return false;
}
std::vector<Commitment> CommitmentLedger::open() const {
    std::vector<Commitment> out;
    for (const auto& it : items_)
        if (it.state == CommitmentState::Open) out.push_back(it);
    std::stable_sort(out.begin(), out.end(),
                     [](const Commitment& a, const Commitment& b) {
                         std::int64_t da = a.dueAt ? a.dueAt : INT64_MAX;
                         std::int64_t db = b.dueAt ? b.dueAt : INT64_MAX;
                         return da < db;
                     });
    return out;
}
std::vector<Commitment> CommitmentLedger::overdue(std::int64_t now) const {
    std::vector<Commitment> out;
    for (const auto& it : open())
        if (it.dueAt && it.dueAt < now) out.push_back(it);
    return out;
}
std::vector<Commitment> CommitmentLedger::dueWithin(
    std::int64_t now, std::int64_t window) const {
    std::vector<Commitment> out;
    for (const auto& it : open())
        if (it.dueAt && it.dueAt >= now && it.dueAt <= now + window)
            out.push_back(it);
    return out;
}
std::vector<Commitment> CommitmentLedger::openBy(
    const std::string& who) const {
    std::vector<Commitment> out;
    for (const auto& it : open())
        if (it.who == who) out.push_back(it);
    return out;
}

std::string CommitmentLedger::serialize() const {
    std::string body = "lumen-converse7-commitments\t1\n";
    for (const auto& it : items_) {
        body += "item\t" + escapeField(it.id) + "\t" + escapeField(it.who) +
                "\t" + escapeField(it.what) + "\t" +
                std::to_string(it.createdAt) + "\t" +
                std::to_string(it.dueAt) + "\t" +
                commitmentStateName(it.state) + "\n";
    }
    return body + checksumLine(body);
}

std::optional<CommitmentLedger> CommitmentLedger::deserialize(
    const std::string& data, std::string* error) {
    std::string body;
    if (!verifyChecksum(data, body, error)) return std::nullopt;
    auto lines = splitLines(body);
    if (lines.empty() || lines[0] != "lumen-converse7-commitments\t1") {
        if (error) *error = "bad header";
        return std::nullopt;
    }
    CommitmentLedger led;
    std::set<std::string> seen;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        auto f = splitTabs(lines[i]);
        if (f.size() != 7 || f[0] != "item") {
            if (error) *error = "bad item line";
            return std::nullopt;
        }
        auto id = unescapeField(f[1]);
        auto who = unescapeField(f[2]);
        auto what = unescapeField(f[3]);
        std::int64_t created = 0, due = 0;
        if (!id || !who || !what || id->empty() || what->empty() ||
            seen.count(*id) || !parseI64(f[4], created) ||
            !parseI64(f[5], due) || led.items_.size() >= kMaxItems) {
            if (error) *error = "bad item fields";
            return std::nullopt;
        }
        Commitment c;
        c.id = *id;
        c.who = *who;
        c.what = *what;
        c.createdAt = created;
        c.dueAt = due;
        if (f[6] == "open") c.state = CommitmentState::Open;
        else if (f[6] == "fulfilled") c.state = CommitmentState::Fulfilled;
        else if (f[6] == "cancelled") c.state = CommitmentState::Cancelled;
        else {
            if (error) *error = "bad state";
            return std::nullopt;
        }
        seen.insert(c.id);
        led.items_.push_back(c);
    }
    return led;
}

std::optional<Commitment> extractCommitment(const std::string& text,
                                            const std::string& id,
                                            const std::string& who,
                                            std::int64_t now) {
    std::string f = foldText(trim(text));
    if (f.empty() || id.empty()) return std::nullopt;
    static const char* markers[] = {"prometto di", "prometto che",
                                    "i promise to", "ricordami di",
                                    "remind me to", "mi impegno a",
                                    "i commit to"};
    std::string what;
    for (const char* m : markers) {
        auto pos = f.find(m);
        if (pos == std::string::npos) continue;
        // Word-boundary check on the left.
        if (pos > 0 && std::isalnum(static_cast<unsigned char>(f[pos - 1])))
            continue;
        what = trim(f.substr(pos + std::string(m).size()));
        break;
    }
    if (what.empty()) return std::nullopt;

    std::int64_t due = 0;
    auto words = splitWords(what);
    // Trailing "tra/in <n> minuti|ore|minutes|hours" deadline.
    for (std::size_t i = 0; i + 2 < words.size(); ++i) {
        if (words[i] != "tra" && words[i] != "in" && words[i] != "fra")
            continue;
        auto n = parseSmallNumber(words[i + 1]);
        if (!n) continue;
        const std::string& unit = words[i + 2];
        std::int64_t mult = 0;
        if (unit == "minuti" || unit == "minuto" || unit == "minutes" ||
            unit == "minute" || unit == "min")
            mult = 60;
        else if (unit == "ore" || unit == "ora" || unit == "hours" ||
                 unit == "hour" || unit == "h")
            mult = 3600;
        else if (unit == "giorni" || unit == "giorno" || unit == "days" ||
                 unit == "day")
            mult = 86400;
        if (!mult) continue;
        due = now + static_cast<std::int64_t>(*n) * mult;
        // Cut the deadline phrase out of `what`.
        std::string rebuilt;
        for (std::size_t j = 0; j < i; ++j) {
            if (!rebuilt.empty()) rebuilt += ' ';
            rebuilt += words[j];
        }
        what = rebuilt;
        break;
    }
    if (!due && (containsPhrase(f, "entro domani") ||
                 containsPhrase(f, "by tomorrow"))) {
        due = now + 86400;
        for (const char* phrase : {"entro domani", "by tomorrow"}) {
            auto pos = what.find(phrase);
            if (pos != std::string::npos)
                what = trim(what.substr(0, pos) +
                            what.substr(pos + std::string(phrase).size()));
        }
    }
    // Strip trailing punctuation from the task text.
    while (!what.empty() &&
           (what.back() == '.' || what.back() == '!' || what.back() == ','))
        what.pop_back();
    what = trim(what);
    if (what.empty()) return std::nullopt;
    Commitment c;
    c.id = id;
    c.who = who;
    c.what = what;
    c.createdAt = now;
    c.dueAt = due;
    return c;
}

}  // namespace lumen::converse7
