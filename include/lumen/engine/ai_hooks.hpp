#pragma once
// AI-native hook registry for LUMEN (engine slice).
//
// Every subsystem exposes three things to an AI agent (or any automation):
//   1. a state snapshot (JSON string, read-only),
//   2. validated intent application: suggest -> preview -> apply -> rollback,
//   3. an explainability string on every proposal (why / what changes /
//      which safety limits were checked).
//
// A suggestion NEVER mutates state. Validation runs first; preview is
// computed by the subsystem hook (the ShowEngine hook previews on a cloned
// engine and diffs DMX channels, so the preview is real, not a guess).
// Apply captures a rollback closure; rollback restores the exact prior
// subsystem state. Invalid intents produce a proposal with valid=false and
// human-readable errors, and apply() refuses them.
//
// Demo mode only: intents drive virtual output; there is no physical
// DMX/network output anywhere behind these hooks.
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace lumen::engine {

// Subsystem names (stable strings; also used by the C API / diagnostics).
inline constexpr const char* kSubsystemProgrammer = "programmer";
inline constexpr const char* kSubsystemCues = "cues";
inline constexpr const char* kSubsystemEffects = "effects";
inline constexpr const char* kSubsystemPatch = "patch";
inline constexpr const char* kSubsystemStage = "stage";
inline constexpr const char* kSubsystemLedWall = "ledwall";
inline constexpr const char* kSubsystemAudio = "audio";
inline constexpr const char* kSubsystemDirector = "director";

// One validated request against one subsystem, e.g.
//   {subsystem:"programmer", action:"set",
//    params:{fixture:11, value:0.8}, text:{attribute:"RED"},
//    explanation:"warm the washes for the chorus"}
// Numeric parameters live in `params`, string parameters in `text`.
// `explanation` is the requester's rationale; the registry appends its own
// validation/preview explanation to the proposal.
struct AiIntent {
    std::string subsystem;
    std::string action;
    std::map<std::string, double> params;
    std::map<std::string, std::string> text;
    std::string explanation;
    double confidence = 1.0;  // requester confidence 0..1 (logged, shown in explain)

    [[nodiscard]] double param(const std::string& key, double fallback = 0.0) const {
        auto it = params.find(key);
        return it == params.end() ? fallback : it->second;
    }
    [[nodiscard]] bool hasParam(const std::string& key) const { return params.count(key) != 0; }
    [[nodiscard]] std::string textParam(const std::string& key,
                                        const std::string& fallback = {}) const {
        auto it = text.find(key);
        return it == text.end() ? fallback : it->second;
    }
};

struct AiPreview {
    std::string summary;          // human-readable predicted effect
    int changedChannels = -1;     // DMX channels that would change (-1: n/a)
    int maxChannelDelta = 0;      // largest |new-old| DMX step (0..255)
};

struct AiProposal {
    std::uint64_t id = 0;
    AiIntent intent;
    bool valid = false;
    std::vector<std::string> errors;   // empty when valid
    std::string explanation;           // requester rationale + registry notes
    AiPreview preview;
    bool applied = false;
    bool rolledBack = false;
};

// Teach feedback: operator/agent verdict on a proposal, kept as an
// explainability log entry (feeds future preference learning; never
// mutates show state by itself).
struct AiFeedback {
    std::uint64_t proposalId = 0;
    bool accepted = false;
    std::string note;
};

class AiHookRegistry {
public:
    struct Hook {
        std::string description;
        // JSON snapshot of subsystem state (read-only).
        std::function<std::string()> snapshot;
        // Empty return = intent is valid. Must not mutate state.
        std::function<std::vector<std::string>(const AiIntent&)> validate;
        // Predicted effect. Must not mutate the live state.
        std::function<AiPreview(const AiIntent&)> preview;
        // Apply a validated intent; return a closure restoring prior state.
        std::function<std::function<void()>(const AiIntent&)> apply;
    };

    void registerHook(std::string subsystem, Hook hook);
    [[nodiscard]] bool hasHook(const std::string& subsystem) const;
    [[nodiscard]] std::vector<std::string> subsystems() const;
    [[nodiscard]] std::string description(const std::string& subsystem) const;
    // Snapshot JSON for one subsystem; "" if unknown.
    [[nodiscard]] std::string snapshot(const std::string& subsystem) const;
    // Snapshots of every subsystem as one JSON object.
    [[nodiscard]] std::string snapshotAllJson() const;

    // Validate + preview without mutating. The proposal is stored and can
    // later be applied/rolled back by id.
    AiProposal suggest(AiIntent intent);
    // Apply a stored, valid, not-yet-applied proposal.
    bool apply(std::uint64_t proposalId, std::string* error = nullptr);
    // Roll back an applied proposal to the exact prior subsystem state.
    bool rollback(std::uint64_t proposalId, std::string* error = nullptr);
    [[nodiscard]] const AiProposal* proposal(std::uint64_t proposalId) const;
    [[nodiscard]] std::vector<AiProposal> proposals() const;
    void clearProposals();
    // Record Teach feedback for a known proposal; false if unknown id.
    bool teach(std::uint64_t proposalId, bool accepted, std::string note);
    [[nodiscard]] const std::vector<AiFeedback>& feedbackLog() const { return feedback_; }

private:
    struct Record {
        AiProposal proposal;
        std::function<void()> rollbackFn;
    };
    std::map<std::string, Hook> hooks_;
    std::vector<Record> records_;
    std::vector<AiFeedback> feedback_;
    std::uint64_t nextId_ = 1;
};

} // namespace lumen::engine
