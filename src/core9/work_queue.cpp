#include "lumen/core9/work_queue.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace lumen::core9 {
namespace {
[[noreturn]] void fail(const std::string& msg) { throw std::invalid_argument(msg); }
namespace json = core::json;
void strictKeys(const json::Value& v, std::initializer_list<const char*> keys,
                const char* what) {
    if (!v.isObject()) fail(std::string(what) + ": not an object");
    for (const auto& [k, val] : v.asObject()) {
        (void)val;
        bool known = false;
        for (const char* kk : keys) known |= (k == kk);
        if (!known) fail(std::string(what) + ": unknown key '" + k + "'");
    }
}
double numField(const json::Value& v, const char* key, const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
        fail(std::string(what) + ": bad " + key);
    return f->asNumber();
}
std::uint64_t countField(const json::Value& v, const char* key, const char* what) {
    const double d = numField(v, key, what);
    if (d < 0 || std::floor(d) != d || d > 9007199254740992.0)
        fail(std::string(what) + ": bad " + key);
    return static_cast<std::uint64_t>(d);
}
std::int64_t intField(const json::Value& v, const char* key, const char* what) {
    const double d = numField(v, key, what);
    if (std::floor(d) != d || std::abs(d) > 9007199254740992.0)
        fail(std::string(what) + ": bad " + key);
    return static_cast<std::int64_t>(d);
}
}  // namespace

void WorkQueue::validateConfig(const WorkQueueConfig& c) {
    if (c.maxSize == 0) fail("WorkQueue: maxSize must be > 0");
    if (c.agingIntervalUs < 0) fail("WorkQueue: agingIntervalUs must be >= 0");
    if (c.agingIntervalUs > 0 && c.agingStep <= 0)
        fail("WorkQueue: agingStep must be > 0 when aging is on");
}
WorkQueue::WorkQueue(WorkQueueConfig config, std::int64_t startUs)
    : config_(config), lastUs_(startUs) {
    validateConfig(config_);
}
void WorkQueue::checkClockConst(std::int64_t nowUs) const {
    if (nowUs < lastUs_)
        fail("WorkQueue: time went backwards (" + std::to_string(nowUs) + " < " +
             std::to_string(lastUs_) + ")");
}
void WorkQueue::checkClock(std::int64_t nowUs) {
    checkClockConst(nowUs);
    lastUs_ = nowUs;
}
int WorkQueue::effectivePriority(const WorkJob& job, std::int64_t nowUs) const {
    checkClockConst(nowUs);
    long long eff = job.priority;
    if (config_.agingIntervalUs > 0 && nowUs > job.enqueuedUs) {
        const long long intervals = (nowUs - job.enqueuedUs) / config_.agingIntervalUs;
        eff += intervals * static_cast<long long>(config_.agingStep);
    }
    if (config_.maxEffectivePriority)
        eff = std::min<long long>(eff, *config_.maxEffectivePriority);
    eff = std::clamp<long long>(eff, std::numeric_limits<int>::min(),
                                std::numeric_limits<int>::max());
    return static_cast<int>(eff);
}
bool WorkQueue::before(const WorkJob& a, const WorkJob& b, std::int64_t nowUs) const {
    const bool oa = isOverdue(a, nowUs), ob = isOverdue(b, nowUs);
    if (oa != ob) return oa;
    const int ea = effectivePriority(a, nowUs), eb = effectivePriority(b, nowUs);
    if (ea != eb) return ea > eb;
    if (a.deadlineUs.has_value() != b.deadlineUs.has_value())
        return a.deadlineUs.has_value();
    if (a.deadlineUs && b.deadlineUs && *a.deadlineUs != *b.deadlineUs)
        return *a.deadlineUs < *b.deadlineUs;
    return a.sequence < b.sequence;
}
std::size_t WorkQueue::bestIndex(std::int64_t nowUs) const {
    std::size_t best = 0;
    for (std::size_t i = 1; i < jobs_.size(); ++i)
        if (before(jobs_[i], jobs_[best], nowUs)) best = i;
    return best;
}

PushOutcome WorkQueue::push(std::string key, int priority, core::json::Value payload,
                            std::int64_t nowUs,
                            std::optional<std::int64_t> deadlineUs, bool coalesce) {
    checkClock(nowUs);
    if (coalesce && !key.empty()) {
        for (auto& j : jobs_) {
            if (j.key == key) {
                j.payload = std::move(payload);
                j.priority = std::max(j.priority, priority);
                if (deadlineUs)
                    j.deadlineUs = j.deadlineUs
                                       ? std::min(*j.deadlineUs, *deadlineUs)
                                       : deadlineUs;
                ++j.coalesced;
                ++stats_.coalesced;
                return PushOutcome{true, j.id, true, std::nullopt};
            }
        }
    }
    WorkJob job;
    job.id = nextId_;
    job.key = std::move(key);
    job.priority = priority;
    job.enqueuedUs = nowUs;
    job.deadlineUs = deadlineUs;
    job.payload = std::move(payload);
    job.sequence = nextSequence_;
    PushOutcome out;
    if (jobs_.size() >= config_.maxSize) {
        if (config_.overflow == OverflowPolicy::RejectNew) {
            ++stats_.rejected;
            return out;
        }
        // DropLowest: evict the job that would dispatch last, but only if
        // the newcomer outranks it; otherwise the newcomer is rejected.
        std::size_t worst = 0;
        for (std::size_t i = 1; i < jobs_.size(); ++i)
            if (before(jobs_[worst], jobs_[i], nowUs)) worst = i;
        if (!before(job, jobs_[worst], nowUs)) {
            ++stats_.rejected;
            return out;
        }
        out.evictedId = jobs_[worst].id;
        jobs_.erase(jobs_.begin() + static_cast<std::ptrdiff_t>(worst));
        ++stats_.evicted;
    }
    out.accepted = true;
    out.id = job.id;
    ++nextId_;
    ++nextSequence_;
    jobs_.push_back(std::move(job));
    ++stats_.pushed;
    return out;
}
std::optional<WorkJob> WorkQueue::peek(std::int64_t nowUs) const {
    checkClockConst(nowUs);
    if (jobs_.empty()) return std::nullopt;
    return jobs_[bestIndex(nowUs)];
}
std::optional<WorkJob> WorkQueue::pop(std::int64_t nowUs) {
    checkClock(nowUs);
    if (jobs_.empty()) return std::nullopt;
    const std::size_t i = bestIndex(nowUs);
    WorkJob job = jobs_[i];
    jobs_.erase(jobs_.begin() + static_cast<std::ptrdiff_t>(i));
    ++stats_.popped;
    if (isOverdue(job, nowUs)) ++stats_.overduePopped;
    stats_.maxWaitUs = std::max(stats_.maxWaitUs, nowUs - job.enqueuedUs);
    return job;
}
std::vector<WorkJob> WorkQueue::peekOrder(std::int64_t nowUs, std::size_t limit) const {
    checkClockConst(nowUs);
    std::vector<WorkJob> out = jobs_;
    std::sort(out.begin(), out.end(),
              [&](const WorkJob& a, const WorkJob& b) { return before(a, b, nowUs); });
    if (limit > 0 && out.size() > limit) out.resize(limit);
    return out;
}
std::size_t WorkQueue::overdueCount(std::int64_t nowUs) const {
    checkClockConst(nowUs);
    return static_cast<std::size_t>(std::count_if(
        jobs_.begin(), jobs_.end(), [&](const WorkJob& j) { return isOverdue(j, nowUs); }));
}
std::vector<WorkJob> WorkQueue::expireOverdue(std::int64_t nowUs) {
    checkClock(nowUs);
    std::vector<WorkJob> dropped;
    for (const auto& j : peekOrder(nowUs))
        if (isOverdue(j, nowUs)) dropped.push_back(j);
    jobs_.erase(std::remove_if(jobs_.begin(), jobs_.end(),
                               [&](const WorkJob& j) { return isOverdue(j, nowUs); }),
                jobs_.end());
    stats_.expired += dropped.size();
    return dropped;
}
bool WorkQueue::cancel(std::uint64_t id) {
    for (std::size_t i = 0; i < jobs_.size(); ++i) {
        if (jobs_[i].id == id) {
            jobs_.erase(jobs_.begin() + static_cast<std::ptrdiff_t>(i));
            ++stats_.cancelled;
            return true;
        }
    }
    return false;
}
bool WorkQueue::cancelKey(const std::string& key) {
    if (key.empty()) fail("WorkQueue::cancelKey: empty key");
    for (std::size_t i = 0; i < jobs_.size(); ++i) {
        if (jobs_[i].key == key) {
            jobs_.erase(jobs_.begin() + static_cast<std::ptrdiff_t>(i));
            ++stats_.cancelled;
            return true;
        }
    }
    return false;
}
bool WorkQueue::containsKey(const std::string& key) const {
    return std::any_of(jobs_.begin(), jobs_.end(),
                       [&](const WorkJob& j) { return j.key == key; });
}
void WorkQueue::clear() {
    stats_.cancelled += jobs_.size();
    jobs_.clear();
}
std::string WorkQueue::explain(std::int64_t nowUs) const {
    checkClockConst(nowUs);
    std::string s = std::to_string(jobs_.size()) + "/" +
                    std::to_string(config_.maxSize) + " jobs, " +
                    std::to_string(overdueCount(nowUs)) + " overdue, popped " +
                    std::to_string(stats_.popped) + ", coalesced " +
                    std::to_string(stats_.coalesced) + ", rejected " +
                    std::to_string(stats_.rejected) + ", evicted " +
                    std::to_string(stats_.evicted);
    if (auto next = peek(nowUs)) {
        s += "; next: " + (next->key.empty() ? "#" + std::to_string(next->id) : next->key) +
             " eff-priority " + std::to_string(effectivePriority(*next, nowUs));
        if (next->deadlineUs)
            s += ", deadline " + std::to_string(*next->deadlineUs) + "us";
    }
    return s;
}
core::json::Value WorkQueue::toJson() const {
    json::Value v(json::Value::Object{});
    v.set("format", "lumen-core9-workqueue/1");
    v.set("maxSize", static_cast<double>(config_.maxSize));
    v.set("agingIntervalUs", static_cast<double>(config_.agingIntervalUs));
    v.set("agingStep", config_.agingStep);
    if (config_.maxEffectivePriority)
        v.set("maxEffectivePriority", *config_.maxEffectivePriority);
    else
        v.set("maxEffectivePriority", json::Value(nullptr));
    v.set("overflow", config_.overflow == OverflowPolicy::DropLowest ? "dropLowest"
                                                                       : "rejectNew");
    v.set("nextId", static_cast<double>(nextId_));
    v.set("nextSequence", static_cast<double>(nextSequence_));
    v.set("lastUs", static_cast<double>(lastUs_));
    json::Value st(json::Value::Object{});
    st.set("pushed", static_cast<double>(stats_.pushed));
    st.set("coalesced", static_cast<double>(stats_.coalesced));
    st.set("popped", static_cast<double>(stats_.popped));
    st.set("cancelled", static_cast<double>(stats_.cancelled));
    st.set("evicted", static_cast<double>(stats_.evicted));
    st.set("rejected", static_cast<double>(stats_.rejected));
    st.set("expired", static_cast<double>(stats_.expired));
    st.set("overduePopped", static_cast<double>(stats_.overduePopped));
    st.set("maxWaitUs", static_cast<double>(stats_.maxWaitUs));
    v.set("stats", st);
    json::Value arr(json::Value::Array{});
    for (const auto& j : jobs_) {
        json::Value o(json::Value::Object{});
        o.set("id", static_cast<double>(j.id));
        o.set("key", j.key);
        o.set("priority", j.priority);
        o.set("enqueuedUs", static_cast<double>(j.enqueuedUs));
        if (j.deadlineUs)
            o.set("deadlineUs", static_cast<double>(*j.deadlineUs));
        else
            o.set("deadlineUs", json::Value(nullptr));
        o.set("payload", j.payload);
        o.set("coalesced", static_cast<double>(j.coalesced));
        o.set("sequence", static_cast<double>(j.sequence));
        arr.push(o);
    }
    v.set("jobs", arr);
    return v;
}
WorkQueue WorkQueue::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "maxSize", "agingIntervalUs", "agingStep",
                   "maxEffectivePriority", "overflow", "nextId", "nextSequence",
                   "lastUs", "stats", "jobs"},
               "WorkQueue::fromJson");
    const auto* fmt = v.find("format");
    if (!fmt || !fmt->isString() || fmt->asString() != "lumen-core9-workqueue/1")
        fail("WorkQueue::fromJson: bad or missing format");
    WorkQueueConfig cfg;
    cfg.maxSize = static_cast<std::size_t>(countField(v, "maxSize", "WorkQueue::fromJson"));
    cfg.agingIntervalUs = intField(v, "agingIntervalUs", "WorkQueue::fromJson");
    const std::int64_t step = intField(v, "agingStep", "WorkQueue::fromJson");
    if (step < std::numeric_limits<int>::min() || step > std::numeric_limits<int>::max())
        fail("WorkQueue::fromJson: bad agingStep");
    cfg.agingStep = static_cast<int>(step);
    const auto* cap = v.find("maxEffectivePriority");
    if (!cap) fail("WorkQueue::fromJson: missing maxEffectivePriority");
    if (!cap->isNull()) {
        const std::int64_t c = intField(v, "maxEffectivePriority", "WorkQueue::fromJson");
        if (c < std::numeric_limits<int>::min() || c > std::numeric_limits<int>::max())
            fail("WorkQueue::fromJson: bad maxEffectivePriority");
        cfg.maxEffectivePriority = static_cast<int>(c);
    }
    const auto* ov = v.find("overflow");
    if (!ov || !ov->isString() ||
        (ov->asString() != "rejectNew" && ov->asString() != "dropLowest"))
        fail("WorkQueue::fromJson: bad overflow");
    cfg.overflow = ov->asString() == "dropLowest" ? OverflowPolicy::DropLowest
                                                   : OverflowPolicy::RejectNew;
    WorkQueue q(cfg, intField(v, "lastUs", "WorkQueue::fromJson"));  // validates cfg
    q.nextId_ = countField(v, "nextId", "WorkQueue::fromJson");
    q.nextSequence_ = countField(v, "nextSequence", "WorkQueue::fromJson");
    if (q.nextId_ == 0 || q.nextSequence_ == 0)
        fail("WorkQueue::fromJson: nextId/nextSequence must be > 0");
    const auto* st = v.find("stats");
    if (!st || !st->isObject()) fail("WorkQueue::fromJson: bad stats");
    strictKeys(*st, {"pushed", "coalesced", "popped", "cancelled", "evicted",
                     "rejected", "expired", "overduePopped", "maxWaitUs"},
               "WorkQueue::fromJson stats");
    q.stats_.pushed = countField(*st, "pushed", "WorkQueue::fromJson");
    q.stats_.coalesced = countField(*st, "coalesced", "WorkQueue::fromJson");
    q.stats_.popped = countField(*st, "popped", "WorkQueue::fromJson");
    q.stats_.cancelled = countField(*st, "cancelled", "WorkQueue::fromJson");
    q.stats_.evicted = countField(*st, "evicted", "WorkQueue::fromJson");
    q.stats_.rejected = countField(*st, "rejected", "WorkQueue::fromJson");
    q.stats_.expired = countField(*st, "expired", "WorkQueue::fromJson");
    q.stats_.overduePopped = countField(*st, "overduePopped", "WorkQueue::fromJson");
    q.stats_.maxWaitUs = intField(*st, "maxWaitUs", "WorkQueue::fromJson");
    if (q.stats_.maxWaitUs < 0) fail("WorkQueue::fromJson: negative maxWaitUs");
    const auto* arr = v.find("jobs");
    if (!arr || !arr->isArray()) fail("WorkQueue::fromJson: bad jobs");
    if (arr->asArray().size() > cfg.maxSize)
        fail("WorkQueue::fromJson: more jobs than maxSize");
    std::set<std::uint64_t> ids, seqs;
    for (const auto& o : arr->asArray()) {
        strictKeys(o, {"id", "key", "priority", "enqueuedUs", "deadlineUs", "payload",
                       "coalesced", "sequence"},
                   "WorkQueue::fromJson job");
        const auto* k = o.find("key");
        const auto* payload = o.find("payload");
        const auto* dl = o.find("deadlineUs");
        if (!k || !k->isString() || !payload || !dl)
            fail("WorkQueue::fromJson: bad job");
        WorkJob j;
        j.id = countField(o, "id", "WorkQueue::fromJson");
        j.key = k->asString();
        const std::int64_t prio = intField(o, "priority", "WorkQueue::fromJson");
        if (prio < std::numeric_limits<int>::min() ||
            prio > std::numeric_limits<int>::max())
            fail("WorkQueue::fromJson: bad priority");
        j.priority = static_cast<int>(prio);
        j.enqueuedUs = intField(o, "enqueuedUs", "WorkQueue::fromJson");
        if (!dl->isNull()) j.deadlineUs = intField(o, "deadlineUs", "WorkQueue::fromJson");
        j.payload = *payload;
        j.coalesced = countField(o, "coalesced", "WorkQueue::fromJson");
        j.sequence = countField(o, "sequence", "WorkQueue::fromJson");
        if (j.id == 0 || j.id >= q.nextId_ || !ids.insert(j.id).second)
            fail("WorkQueue::fromJson: duplicate/out-of-range job id");
        if (j.sequence == 0 || j.sequence >= q.nextSequence_ ||
            !seqs.insert(j.sequence).second)
            fail("WorkQueue::fromJson: duplicate/out-of-range sequence");
        q.jobs_.push_back(std::move(j));
    }
    return q;
}

}  // namespace lumen::core9
