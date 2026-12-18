#include "lumen/converse4/converse4.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace lumen::converse4 {

bool isSafetyAttribute(const std::string& attribute) {
    std::string a = foldText(attribute);
    static const char* kSafety[] = {
        "strobe", "strobo", "strobe_rate", "flash_rate", "intensity_cap",
        "master_intensity", "max_intensity", "blackout", "laser",
        "haze_limit", "output_enable", "physical_output", "dmx_output",
        "safety", "curfew_override",
    };
    for (const char* s : kSafety)
        if (a == s || a.find(s) != std::string::npos) return true;
    return false;
}

bool PreferenceLearner::record(Feedback f) {
    if (f.attribute.empty() || f.value.empty()) return false;
    if (isSafetyAttribute(f.attribute)) return false;
    if (f.weight < 0) f.weight = 0;
    if (f.weight > 5) f.weight = 5;
    events_.push_back(std::move(f));
    if (events_.size() > kMaxEvents)
        events_.erase(events_.begin(),
                      events_.begin() + (events_.size() - kMaxEvents));
    return true;
}

namespace {
double decayFactor(std::int64_t ts, std::int64_t now) {
    if (now <= 0 || ts <= 0 || now <= ts) return 1.0;
    return std::pow(0.5, (double)(now - ts) /
                             PreferenceLearner::kHalfLifeSec);
}
}  // namespace

double PreferenceLearner::score(const std::string& attribute,
                                const std::string& value,
                                std::int64_t now) const {
    if (isSafetyAttribute(attribute)) return 0.0;
    double s = 0;
    for (const auto& e : events_) {
        if (e.attribute != attribute) continue;
        double w = e.weight * decayFactor(e.timestamp, now);
        switch (e.kind) {
            case FeedbackKind::Accept:
                if (e.value == value) s += w;
                break;
            case FeedbackKind::Reject:
                if (e.value == value) s -= w;
                break;
            case FeedbackKind::Edit:
                if (e.value == value) s += w;
                if (!e.replacedValue.empty() && e.replacedValue == value)
                    s -= 0.7 * w;
                break;
        }
    }
    return s;
}

std::vector<std::pair<std::string, double>> PreferenceLearner::rankedValues(
    const std::string& attribute, std::int64_t now) const {
    std::map<std::string, bool> seen;
    for (const auto& e : events_) {
        if (e.attribute != attribute) continue;
        seen[e.value] = true;
        if (!e.replacedValue.empty()) seen[e.replacedValue] = true;
    }
    std::vector<std::pair<std::string, double>> out;
    for (const auto& [v, _] : seen) out.emplace_back(v, score(attribute, v, now));
    std::sort(out.begin(), out.end(),
              [](const auto& a, const auto& b) { return a.second > b.second; });
    return out;
}

std::optional<std::pair<std::string, double>> PreferenceLearner::bestValue(
    const std::string& attribute, std::int64_t now) const {
    auto ranked = rankedValues(attribute, now);
    if (ranked.empty() || ranked[0].second <= 0) return std::nullopt;
    double top = ranked[0].second;
    double second = ranked.size() > 1 ? std::max(0.0, ranked[1].second) : 0.0;
    // Confidence grows with evidence and with the margin over runner-up.
    double evidence = 1.0 - std::exp(-top / 2.0);
    double margin = top > 0 ? (top - second) / top : 0.0;
    double conf = std::min(0.97, 0.5 * evidence + 0.5 * margin * evidence +
                                     0.25 * margin);
    return std::make_pair(ranked[0].first, conf);
}

std::string PreferenceLearner::explain(const std::string& attribute,
                                       std::int64_t now) const {
    if (isSafetyAttribute(attribute))
        return attribute + ": safety attribute, never learned";
    auto ranked = rankedValues(attribute, now);
    if (ranked.empty()) return attribute + ": no feedback yet";
    std::string out = attribute + ": ";
    char buf[128];
    for (std::size_t i = 0; i < ranked.size(); ++i) {
        if (i) out += ", ";
        std::snprintf(buf, sizeof buf, "%s (score %.2f)",
                      ranked[i].first.c_str(), ranked[i].second);
        out += buf;
    }
    return out;
}

void PreferenceLearner::reset(const std::string& attribute) {
    if (attribute.empty()) { events_.clear(); return; }
    events_.erase(std::remove_if(events_.begin(), events_.end(),
                                 [&](const Feedback& e) {
                                     return e.attribute == attribute;
                                 }),
                  events_.end());
}

std::string PreferenceLearner::serialize() const {
    std::string out = "LUMEN-CONVERSE4-PREFS v1\n";
    char buf[96];
    for (const auto& e : events_) {
        const char* k = e.kind == FeedbackKind::Accept   ? "accept"
                        : e.kind == FeedbackKind::Reject ? "reject"
                                                         : "edit";
        std::snprintf(buf, sizeof buf, "fb\t%s\t%lld\t%lld\t", k,
                      (long long)e.timestamp,
                      (long long)(e.weight * 1000 + 0.5));
        out += buf;
        out += escapeField(e.attribute);
        out += '\t';
        out += escapeField(e.value);
        out += '\t';
        out += escapeField(e.replacedValue);
        out += '\n';
    }
    std::snprintf(buf, sizeof buf, "checksum\t%016llx\n",
                  (unsigned long long)fnv1a64(out));
    out += buf;
    return out;
}

std::optional<PreferenceLearner> PreferenceLearner::deserialize(
    const std::string& data, std::string* error) {
    auto fail = [&](const char* e) -> std::optional<PreferenceLearner> {
        if (error) *error = e;
        return std::nullopt;
    };
    std::size_t ckPos = data.rfind("checksum\t");
    if (ckPos == std::string::npos) return fail("missing checksum");
    char expect[32];
    std::snprintf(expect, sizeof expect, "%016llx",
                  (unsigned long long)fnv1a64(data.substr(0, ckPos)));
    if (trim(data.substr(ckPos + 9)) != expect)
        return fail("checksum mismatch");
    PreferenceLearner p;
    std::size_t pos = 0;
    bool first = true;
    while (pos < ckPos) {
        std::size_t nl = data.find('\n', pos);
        if (nl == std::string::npos || nl >= ckPos) break;
        std::string line = data.substr(pos, nl - pos);
        pos = nl + 1;
        if (first) {
            first = false;
            if (line != "LUMEN-CONVERSE4-PREFS v1") return fail("bad header");
            continue;
        }
        // fb \t kind \t ts \t weightMilli \t attr \t value \t replaced
        std::vector<std::string> f;
        std::size_t q = 0;
        while (true) {
            std::size_t t = line.find('\t', q);
            if (t == std::string::npos) { f.push_back(line.substr(q)); break; }
            f.push_back(line.substr(q, t - q));
            q = t + 1;
        }
        if (f.size() != 7 || f[0] != "fb") return fail("malformed feedback");
        Feedback fb;
        if (f[1] == "accept") fb.kind = FeedbackKind::Accept;
        else if (f[1] == "reject") fb.kind = FeedbackKind::Reject;
        else if (f[1] == "edit") fb.kind = FeedbackKind::Edit;
        else return fail("bad kind");
        try {
            fb.timestamp = std::stoll(f[2]);
            fb.weight = std::stoll(f[3]) / 1000.0;
        } catch (...) { return fail("bad numbers"); }
        auto a = unescapeField(f[4]);
        auto v = unescapeField(f[5]);
        auto r = unescapeField(f[6]);
        if (!a || !v || !r) return fail("bad escape");
        fb.attribute = *a;
        fb.value = *v;
        fb.replacedValue = *r;
        if (!p.record(fb)) return fail("refused feedback in file");
    }
    if (first) return fail("empty");
    return p;
}

}  // namespace lumen::converse4
