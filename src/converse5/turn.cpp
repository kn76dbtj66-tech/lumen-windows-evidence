// converse5: turn-taking queue, barge-in, proactive budget.
#include "lumen/converse5/converse5.hpp"

#include <algorithm>

namespace lumen::converse5 {

const char* turnPriorityName(TurnPriority p) {
    switch (p) {
        case TurnPriority::Chat: return "chat";
        case TurnPriority::Command: return "command";
        case TurnPriority::Correction: return "correction";
        case TurnPriority::Safety: return "safety";
    }
    return "unknown";
}

TurnPriority classifyPriority(const std::string& text) {
    std::string f = foldText(text);
    static const char* kSafety[] = {
        "stop", "ferma tutto", "fermati", "emergenza", "emergency",
        "blackout", "buio totale", "spegni tutto", "kill", "halt",
        "pericolo", "danger",
    };
    for (const char* s : kSafety)
        if (containsPhrase(f, s)) return TurnPriority::Safety;
    static const char* kCorrection[] = {
        "no intendevo", "intendevo", "non quello", "hai capito male",
        "i meant", "not that", "you misunderstood", "aspetta", "wait",
        "annulla", "cancel that", "sbagliato", "wrong",
    };
    for (const char* s : kCorrection)
        if (containsPhrase(f, s)) return TurnPriority::Correction;
    static const char* kCommand[] = {
        "accendi", "spegni", "metti", "alza", "abbassa", "dimmer",
        "turn on", "turn off", "set", "raise", "lower", "fade",
        "vai con", "go to", "prossima cue", "next cue", "colora",
        "muovi", "move", "apri", "chiudi",
    };
    for (const char* s : kCommand)
        if (containsPhrase(f, s)) return TurnPriority::Command;
    return TurnPriority::Chat;
}

PushResult TurnQueue::push(QueuedTurn t) {
    if (trim(t.text).empty()) return PushResult::RejectedEmpty;
    std::string folded = foldText(trim(t.text));
    for (const auto& q : queue_)
        if (foldText(trim(q.text)) == folded)
            return PushResult::DroppedDuplicate;
    if (!t.intentKey.empty()) {
        for (auto& q : queue_) {
            if (q.intentKey == t.intentKey && q.priority == t.priority) {
                q.text = t.text;
                q.enqueuedAt = t.enqueuedAt;
                return PushResult::Coalesced;
            }
        }
    }
    if (queue_.size() >= capacity_) {
        if (t.priority != TurnPriority::Safety)
            return PushResult::RejectedFull;
        // Safety evicts the lowest-priority, oldest queued turn.
        auto victim = std::min_element(
            queue_.begin(), queue_.end(),
            [](const QueuedTurn& a, const QueuedTurn& b) {
                if (a.priority != b.priority) return a.priority < b.priority;
                return a.id < b.id;
            });
        if (victim == queue_.end() ||
            victim->priority == TurnPriority::Safety)
            return PushResult::RejectedFull;
        queue_.erase(victim);
    }
    t.id = nextId_++;
    queue_.push_back(std::move(t));
    return PushResult::Queued;
}

std::optional<QueuedTurn> TurnQueue::popNext(std::int64_t now,
                                             std::int64_t maxAgeSec) {
    while (!queue_.empty()) {
        auto best = std::max_element(
            queue_.begin(), queue_.end(),
            [](const QueuedTurn& a, const QueuedTurn& b) {
                if (a.priority != b.priority) return a.priority < b.priority;
                return a.id > b.id;  // FIFO within priority
            });
        QueuedTurn chosen = *best;
        queue_.erase(best);
        bool stale = maxAgeSec > 0 &&
                     chosen.priority != TurnPriority::Safety &&
                     now - chosen.enqueuedAt > maxAgeSec;
        if (stale) {
            ++droppedStale_;
            continue;
        }
        return chosen;
    }
    return std::nullopt;
}

std::size_t TurnQueue::count(TurnPriority p) const {
    std::size_t n = 0;
    for (const auto& q : queue_)
        if (q.priority == p) ++n;
    return n;
}

BargeInDecision bargeIn(const std::string& userText, bool assistantSpeaking,
                        std::int64_t speakingForMs,
                        std::int64_t longSpeechMs) {
    if (!assistantSpeaking) return BargeInDecision::QueueAfter;
    TurnPriority p = classifyPriority(userText);
    if (p == TurnPriority::Safety || p == TurnPriority::Correction)
        return BargeInDecision::InterruptNow;
    if (p == TurnPriority::Command && speakingForMs >= longSpeechMs)
        return BargeInDecision::InterruptNow;
    if (speakingForMs < 1200) return BargeInDecision::LetFinish;
    return BargeInDecision::QueueAfter;
}

// ------------------------------------------------- proactive budget
const char* proactiveDecisionName(ProactiveDecision d) {
    switch (d) {
        case ProactiveDecision::Show: return "show";
        case ProactiveDecision::SuppressNoConsent: return "no-consent";
        case ProactiveDecision::SuppressLiveShow: return "live-show";
        case ProactiveDecision::SuppressCooldown: return "cooldown";
        case ProactiveDecision::SuppressBudget: return "budget";
        case ProactiveDecision::SuppressLowScore: return "low-score";
        case ProactiveDecision::SuppressDismissed: return "dismissed";
    }
    return "unknown";
}

int ProactiveBudget::shownInWindow(std::int64_t now) const {
    int n = 0;
    for (const auto& [topic, at] : shown_)
        if (now - at < windowSec_) ++n;
    return n;
}

int ProactiveBudget::dismissals(const std::string& topic) const {
    auto it = dismissals_.find(foldText(topic));
    return it == dismissals_.end() ? 0 : it->second;
}

ProactiveDecision ProactiveBudget::consider(const Suggestion& s,
                                            std::int64_t now,
                                            bool consentGranted,
                                            bool liveShow) const {
    if (!consentGranted) return ProactiveDecision::SuppressNoConsent;
    if (liveShow) return ProactiveDecision::SuppressLiveShow;
    double score = std::clamp(s.score, 0.0, 1.0);
    // Each dismissal raises the bar for that topic by 0.1.
    double threshold = minScore_ + 0.1 * dismissals(s.topic);
    if (dismissals(s.topic) >= 2)
        return ProactiveDecision::SuppressDismissed;
    if (score < threshold) return ProactiveDecision::SuppressLowScore;
    auto last = lastShownByTopic_.find(foldText(s.topic));
    if (last != lastShownByTopic_.end() &&
        now - last->second < cooldownSec_)
        return ProactiveDecision::SuppressCooldown;
    if (shownInWindow(now) >= maxPerWindow_)
        return ProactiveDecision::SuppressBudget;
    return ProactiveDecision::Show;
}

void ProactiveBudget::recordShown(const std::string& topic,
                                  std::int64_t now) {
    shown_.push_back({foldText(topic), now});
    lastShownByTopic_[foldText(topic)] = now;
    // Prune entries far outside any plausible window to stay bounded.
    if (shown_.size() > 512)
        shown_.erase(shown_.begin(), shown_.begin() + 256);
}

void ProactiveBudget::recordDismissed(const std::string& topic,
                                      std::int64_t now) {
    (void)now;
    ++dismissals_[foldText(topic)];
}

void ProactiveBudget::resetTopic(const std::string& topic) {
    dismissals_.erase(foldText(topic));
    lastShownByTopic_.erase(foldText(topic));
}

}  // namespace lumen::converse5
