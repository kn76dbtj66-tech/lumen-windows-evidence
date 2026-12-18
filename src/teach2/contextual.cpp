#include "lumen/teach2/contextual.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace lumen::teach2 {

bool ContextualConfig::valid(std::string* error) const {
    if (!(shrinkageK > 0) || maxSections == 0) {
        if (error) *error = "contextual config";
        return false;
    }
    return online.valid(error);
}

ContextualAdapters::ContextualAdapters(AdapterWeights prior,
                                       ContextualConfig config)
    : cfg_(config), global_(prior, config.online) {}

std::string ContextualAdapters::normalizeSection(const std::string& raw) {
    std::string out;
    for (char ch : raw) {
        const char c = static_cast<char>(
            std::tolower(static_cast<unsigned char>(ch)));
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
            c == '-')
            out += c;
        else if (c == ' ' && !out.empty() && out.back() != '_')
            out += '_';
        if (out.size() > 32) return {};
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out;
}

ContextualAdapters::Report ContextualAdapters::update(
    const PreferenceExample& ex) {
    Report rep;
    const auto globalRep = global_.update(ex);
    if (!globalRep.applied) {
        rep.error = globalRep.error;
        return rep;
    }
    rep.applied = true;
    rep.driftAlarm = globalRep.driftAlarm;
    rep.section = normalizeSection(ex.context.section);
    if (rep.section.empty()) return rep;
    auto it = sections_.find(rep.section);
    if (it == sections_.end()) {
        if (sections_.size() >= cfg_.maxSections) return rep;  // global only
        // Specialist starts from current global taste, not the cold prior.
        it = sections_
                 .emplace(rep.section,
                          OnlineLearner(global_.weights(), cfg_.online))
                 .first;
        if (global_.frozen()) it->second.setFrozen(true);
    }
    const auto sectionRep = it->second.update(ex);
    rep.sectionTrained = sectionRep.applied;
    rep.driftAlarm = rep.driftAlarm || sectionRep.driftAlarm;
    return rep;
}

double ContextualAdapters::alphaFor(const std::string& section) const {
    const auto it = sections_.find(normalizeSection(section));
    if (it == sections_.end()) return 0.0;
    const double n = static_cast<double>(it->second.stats().updates);
    return n / (n + cfg_.shrinkageK);
}

AdapterWeights ContextualAdapters::weightsFor(
    const std::string& section) const {
    const auto it = sections_.find(normalizeSection(section));
    if (it == sections_.end()) return global_.weights();
    const double alpha = alphaFor(section);
    if (alpha <= 0.0) return global_.weights();
    const auto g = flatten(global_.weights());
    const auto s = flatten(it->second.weights());
    std::array<double, kParamDim> blended{};
    for (std::size_t i = 0; i < blended.size(); ++i)
        blended[i] = (1.0 - alpha) * g[i] + alpha * s[i];
    blended.back() = g.back();  // calibration stays global
    return unflatten(blended).value_or(global_.weights());
}

std::uint64_t ContextualAdapters::sectionUpdates(
    const std::string& section) const {
    const auto it = sections_.find(normalizeSection(section));
    return it == sections_.end() ? 0 : it->second.stats().updates;
}

std::vector<std::string> ContextualAdapters::sections() const {
    std::vector<std::string> out;
    for (const auto& [name, _] : sections_) out.push_back(name);
    return out;
}

std::optional<OnlineStats> ContextualAdapters::sectionStats(
    const std::string& section) const {
    const auto it = sections_.find(normalizeSection(section));
    if (it == sections_.end()) return std::nullopt;
    return it->second.stats();
}

bool ContextualAdapters::resetSection(const std::string& section) {
    return sections_.erase(normalizeSection(section)) > 0;
}

std::size_t ContextualAdapters::pruneSections(std::uint64_t minUpdates) {
    std::size_t removed = 0;
    for (auto it = sections_.begin(); it != sections_.end();) {
        if (it->second.stats().updates < minUpdates) {
            it = sections_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    return removed;
}

void ContextualAdapters::setFrozen(bool frozen) {
    global_.setFrozen(frozen);
    for (auto& [_, learner] : sections_) learner.setFrozen(frozen);
}

std::string ContextualAdapters::serialize() const {
    std::ostringstream o;
    o << "teach2-contextual v1\n";
    o << "global " << global_.stats().updates << ' '
      << paramsToString(global_.weights()) << "\n";
    for (const auto& [name, learner] : sections_)
        o << "section " << name << ' ' << learner.stats().updates << ' '
          << paramsToString(learner.weights()) << "\n";
    return o.str();
}

bool ContextualAdapters::deserialize(const std::string& text,
                                     std::string* error) {
    auto fail = [&](const char* m) {
        if (error) *error = m;
        return false;
    };
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line != "teach2-contextual v1")
        return fail("bad contextual header");
    // Parse into temporaries first: a corrupt file changes nothing.
    std::optional<AdapterWeights> globalWeights;
    std::uint64_t globalUpdates = 0;
    std::map<std::string, std::pair<AdapterWeights, std::uint64_t>> parsed;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string kind;
        ls >> kind;
        if (kind == "global") {
            std::string rest;
            if (!(ls >> globalUpdates)) return fail("bad global line");
            std::getline(ls, rest);
            auto w = paramsFromString(rest);
            if (!w) return fail("bad global params");
            globalWeights = *w;
        } else if (kind == "section") {
            std::string name, rest;
            std::uint64_t updates = 0;
            if (!(ls >> name >> updates)) return fail("bad section line");
            if (normalizeSection(name) != name || name.empty())
                return fail("bad section name");
            std::getline(ls, rest);
            auto w = paramsFromString(rest);
            if (!w) return fail("bad section params");
            if (parsed.size() >= cfg_.maxSections)
                return fail("too many sections");
            parsed[name] = {*w, updates};
        } else {
            return fail("unknown contextual line");
        }
    }
    if (!globalWeights) return fail("global adapter missing");
    OnlineLearner::Snapshot snap;
    snap.weights = *globalWeights;
    snap.updates = globalUpdates;
    if (!global_.restore(snap, error)) return false;
    sections_.clear();
    for (const auto& [name, pair] : parsed) {
        OnlineLearner learner(pair.first, cfg_.online);
        OnlineLearner::Snapshot s;
        s.weights = pair.first;
        s.updates = pair.second;
        learner.restore(s);
        sections_.emplace(name, std::move(learner));
    }
    return true;
}

std::string ContextualAdapters::summaryJson() const {
    std::ostringstream o;
    o << "{\"global\":" << global_.stats().toJson() << ",\"sections\":[";
    bool first = true;
    for (const auto& [name, learner] : sections_) {
        if (!first) o << ',';
        first = false;
        o << "{\"name\":" << jsonEscape(name)
          << ",\"alpha\":" << num(alphaFor(name))
          << ",\"stats\":" << learner.stats().toJson() << "}";
    }
    o << "]}";
    return o.str();
}

}  // namespace lumen::teach2
