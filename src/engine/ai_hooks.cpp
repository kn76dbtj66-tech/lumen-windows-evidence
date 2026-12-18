#include "lumen/engine/ai_hooks.hpp"

#include <utility>

namespace lumen::engine {

void AiHookRegistry::registerHook(std::string subsystem, Hook hook) {
    hooks_[std::move(subsystem)] = std::move(hook);
}
bool AiHookRegistry::hasHook(const std::string& subsystem) const {
    return hooks_.count(subsystem) != 0;
}
std::vector<std::string> AiHookRegistry::subsystems() const {
    std::vector<std::string> out;
    for (const auto& [name, _] : hooks_) out.push_back(name);
    return out;
}
std::string AiHookRegistry::description(const std::string& subsystem) const {
    auto it = hooks_.find(subsystem);
    return it == hooks_.end() ? std::string{} : it->second.description;
}
std::string AiHookRegistry::snapshot(const std::string& subsystem) const {
    auto it = hooks_.find(subsystem);
    if (it == hooks_.end() || !it->second.snapshot) return {};
    return it->second.snapshot();
}
std::string AiHookRegistry::snapshotAllJson() const {
    std::string out = "{";
    bool first = true;
    for (const auto& [name, hook] : hooks_) {
        if (!first) out += ",";
        first = false;
        out += "\"" + name + "\":";
        out += hook.snapshot ? hook.snapshot() : "null";
    }
    out += "}";
    return out;
}

AiProposal AiHookRegistry::suggest(AiIntent intent) {
    Record rec;
    rec.proposal.id = nextId_++;
    rec.proposal.intent = intent;

    auto it = hooks_.find(intent.subsystem);
    if (it == hooks_.end()) {
        rec.proposal.valid = false;
        rec.proposal.errors.push_back("unknown subsystem '" + intent.subsystem + "'");
    } else {
        const Hook& hook = it->second;
        rec.proposal.errors = hook.validate ? hook.validate(intent)
                                            : std::vector<std::string>{"no validator registered"};
        rec.proposal.valid = rec.proposal.errors.empty();
        if (rec.proposal.valid && hook.preview) rec.proposal.preview = hook.preview(intent);
        if (!rec.proposal.valid)
            rec.proposal.preview.summary = "not previewed: intent failed validation";
    }

    // Explainability: requester rationale first, then what the registry did.
    std::string why = intent.explanation.empty()
        ? ("AI intent " + intent.subsystem + "." + intent.action + " (no rationale supplied)")
        : intent.explanation;
    why += " | validated against live " + intent.subsystem + " state: ";
    why += rec.proposal.valid ? "ok" : "REJECTED";
    if (rec.proposal.valid && rec.proposal.preview.changedChannels >= 0) {
        why += " | preview on cloned engine: " +
               std::to_string(rec.proposal.preview.changedChannels) +
               " DMX channel(s) change, max delta " +
               std::to_string(rec.proposal.preview.maxChannelDelta);
    }
    why += " | requester confidence " + std::to_string(intent.confidence);
    why += " | demo mode: virtual output only, no physical DMX";
    rec.proposal.explanation = std::move(why);

    records_.push_back(std::move(rec));
    return records_.back().proposal;
}

bool AiHookRegistry::apply(std::uint64_t proposalId, std::string* error) {
    for (auto& rec : records_) {
        if (rec.proposal.id != proposalId) continue;
        if (!rec.proposal.valid) {
            if (error) *error = "proposal is invalid and cannot be applied";
            return false;
        }
        if (rec.proposal.applied && !rec.proposal.rolledBack) {
            if (error) *error = "proposal already applied";
            return false;
        }
        auto it = hooks_.find(rec.proposal.intent.subsystem);
        if (it == hooks_.end() || !it->second.apply) {
            if (error) *error = "no apply hook for subsystem";
            return false;
        }
        // Re-validate at apply time: state may have changed since suggest().
        if (it->second.validate) {
            auto errors = it->second.validate(rec.proposal.intent);
            if (!errors.empty()) {
                if (error) *error = "re-validation failed: " + errors.front();
                return false;
            }
        }
        rec.rollbackFn = it->second.apply(rec.proposal.intent);
        rec.proposal.applied = true;
        rec.proposal.rolledBack = false;
        return true;
    }
    if (error) *error = "unknown proposal id";
    return false;
}

bool AiHookRegistry::rollback(std::uint64_t proposalId, std::string* error) {
    for (auto& rec : records_) {
        if (rec.proposal.id != proposalId) continue;
        if (!rec.proposal.applied || rec.proposal.rolledBack) {
            if (error) *error = "proposal is not in applied state";
            return false;
        }
        if (rec.rollbackFn) rec.rollbackFn();
        rec.rollbackFn = nullptr;
        rec.proposal.rolledBack = true;
        return true;
    }
    if (error) *error = "unknown proposal id";
    return false;
}

const AiProposal* AiHookRegistry::proposal(std::uint64_t proposalId) const {
    for (const auto& rec : records_)
        if (rec.proposal.id == proposalId) return &rec.proposal;
    return nullptr;
}
std::vector<AiProposal> AiHookRegistry::proposals() const {
    std::vector<AiProposal> out;
    out.reserve(records_.size());
    for (const auto& rec : records_) out.push_back(rec.proposal);
    return out;
}
void AiHookRegistry::clearProposals() { records_.clear(); }
bool AiHookRegistry::teach(std::uint64_t proposalId, bool accepted, std::string note) {
    if (!proposal(proposalId)) return false;
    feedback_.push_back({proposalId, accepted, std::move(note)});
    return true;
}

} // namespace lumen::engine
