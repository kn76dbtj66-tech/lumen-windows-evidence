#pragma once
// LUMEN hal5 -- two-step output-enable authorisation gate ("arm gate").
//
// hal::AdapterRegistry already enforces the hard rule (output default OFF,
// explicit per-adapter enable, never restored after disconnect). This
// module is the deliberate-ceremony layer above it that a professional
// console puts in front of that switch: the operator *arms* an adapter
// (intent + reason + scope snapshot), then *confirms* within a short
// window; only then is a time-boxed, scope-bound grant issued. The grant
// is continuously re-validated against live context -- disconnect, health
// collapse, watchdog trip, show revision change, descriptor swap or scope
// change all revoke it automatically, so a stale "yes" can never turn
// into output later under different conditions.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): this gate issues *authorisations and
// advisory step lists only*. It holds no adapter/registry pointer, opens
// nothing, sends nothing, and cannot enable output. Executing the steps
// remains an explicit operator action through hal::AdapterRegistry, and
// physical transmit remains BLOCKED in default builds regardless of any
// grant issued here. All timestamps are caller-supplied; no wall clock.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal/hal.hpp"
#include "lumen/hal2/common.hpp"

namespace lumen::hal5 {

struct ArmPolicy {
    bool requireBlackout = true;        // blackout must be active to arm/confirm
    bool requireWatchdogOk = true;
    double minHealthScore = 50.0;       // hal4-style score floor, 0..100
    std::int64_t armWindowMs = 15000;   // confirm must land within this
    std::int64_t grantTtlMs = 4 * 60 * 60 * 1000;  // grant lifetime cap
    bool requireReason = true;          // operator must state why
    bool requireDistinctConfirmer = false;  // two-person rule when true
    std::size_t maxUniversesPerGrant = 64;
    bool operator==(const ArmPolicy&) const = default;
};
[[nodiscard]] std::vector<hal2::Issue> validateArmPolicy(const ArmPolicy& p);

// Live context snapshot the gate judges. Built by the caller from the
// registry + hal4 diagnostics; fabricated in tests/previews.
struct ArmContext {
    std::string adapterId;
    hal::AdapterKind kind = hal::AdapterKind::VirtualDemo;
    bool connected = false;
    bool outputAlreadyEnabled = false;
    bool blackoutActive = false;
    bool watchdogOk = true;
    double healthScore = 0.0;           // 0..100
    std::vector<int> mappedUniverses;   // logical universes in scope
    std::string descriptorFingerprint;  // identity of the physical device
    std::string showRevision;           // show file identity/revision token
    bool operator==(const ArmContext&) const = default;
};

enum class ArmState { Locked, Armed, Authorized };
[[nodiscard]] const char* armStateName(ArmState s);

enum class ArmStepKind {
    VerifyBlackout,        // confirm the rig is dark before enabling
    EnableAdapter,         // advisory: operator enables via the registry
    FadeGrandMasterUp,     // advisory: bring levels up deliberately
    DisableAdapter,        // advisory: operator disables via the registry
    AlertOperator,
};
[[nodiscard]] const char* armStepKindName(ArmStepKind k);

struct ArmStep {
    ArmStepKind kind = ArmStepKind::AlertOperator;
    std::string adapterId;
    std::string detail;
    bool operator==(const ArmStep&) const = default;
};

// Outcome of arm/confirm/validate/revoke. `code` is stable and
// machine-readable; `steps` is the advisory sequence for the operator/UI.
struct ArmDecision {
    bool ok = false;
    std::string code;
    std::string message;
    ArmState state = ArmState::Locked;
    std::optional<std::int64_t> expiresAtMs;  // arm window or grant expiry
    std::vector<ArmStep> steps;
};

struct ArmGrant {
    std::string grantId;                // "grant-1", sequential per gate
    std::string adapterId;
    hal::AdapterKind kind = hal::AdapterKind::VirtualDemo;
    std::vector<int> universes;         // scope the grant covers (sorted)
    std::string descriptorFingerprint;
    std::string showRevision;
    std::string armedBy;
    std::string confirmedBy;
    std::string reason;
    std::int64_t issuedAtMs = 0;
    std::int64_t expiresAtMs = 0;
    bool revoked = false;
    std::string revokeCode;             // set when revoked
    [[nodiscard]] bool coversUniverse(int logicalUniverse) const;
};

struct ArmAuditEntry {
    std::uint64_t sequence = 0;
    std::int64_t atMs = 0;
    std::string adapterId;
    std::string action;   // arm|confirm|reject|revoke|expire|disarm|validate-fail
    std::string code;
    std::string operatorId;
    std::string detail;
};

// One gate for the whole rig; state is tracked per adapter. Bounded audit
// log (oldest evicted, evictions counted) so a long show cannot grow it
// without limit.
class ArmGate {
public:
    explicit ArmGate(ArmPolicy policy = {}, std::size_t auditCapacity = 512)
        : policy_(policy), auditCapacity_(auditCapacity == 0 ? 1 : auditCapacity) {}

    [[nodiscard]] const ArmPolicy& policy() const { return policy_; }
    // Replacing the policy never extends an existing arm/grant: pending
    // arms are dropped, live grants keep their original expiry/scope.
    void setPolicy(ArmPolicy policy, std::int64_t nowMs);

    // Step 1: record intent. Fails (state stays Locked) when any
    // precondition is unmet; the decision code names the first failure.
    ArmDecision requestArm(const ArmContext& ctx, const std::string& operatorId,
                           const std::string& reason, std::int64_t nowMs);
    // Step 2: confirm inside the arm window with unchanged context
    // (fingerprint, show revision and universe scope must match the arm).
    // On success a grant is issued and advisory enable steps returned.
    ArmDecision confirm(const ArmContext& ctx, const std::string& operatorId,
                        std::int64_t nowMs);
    // Cancel a pending arm (no-op when not armed). Never touches output.
    ArmDecision disarm(const std::string& adapterId, const std::string& operatorId,
                       std::int64_t nowMs);
    // Re-validate a live grant against current context. Any drift revokes
    // the grant (and returns advisory disable/alert steps); an expired
    // grant is reported as expired, not silently renewed.
    ArmDecision validateGrant(const std::string& grantId, const ArmContext& ctx,
                              std::int64_t nowMs);
    // Explicit revocation by the operator (e.g. end of show segment).
    ArmDecision revokeGrant(const std::string& grantId, const std::string& operatorId,
                            const std::string& reason, std::int64_t nowMs);
    // Bulk revocation, e.g. show unload: every live grant is revoked.
    std::size_t revokeAll(const std::string& operatorId, const std::string& reason,
                          std::int64_t nowMs);

    [[nodiscard]] ArmState stateFor(const std::string& adapterId,
                                    std::int64_t nowMs) const;
    [[nodiscard]] const ArmGrant* findGrant(const std::string& grantId) const;
    [[nodiscard]] std::vector<ArmGrant> liveGrants(std::int64_t nowMs) const;
    // True only for a live, unrevoked, unexpired grant covering the
    // universe. This is an authorisation query, not an output switch.
    [[nodiscard]] bool isAuthorized(const std::string& adapterId, int logicalUniverse,
                                    std::int64_t nowMs) const;
    [[nodiscard]] const std::vector<ArmAuditEntry>& auditLog() const { return audit_; }
    [[nodiscard]] std::uint64_t auditEvicted() const { return auditEvicted_; }
    [[nodiscard]] std::string exportAuditText() const;

private:
    struct PendingArm {
        ArmContext context;
        std::string operatorId;
        std::string reason;
        std::int64_t armedAtMs = 0;
        std::int64_t expiresAtMs = 0;
    };
    ArmDecision reject(const std::string& adapterId, const std::string& operatorId,
                       std::int64_t nowMs, const std::string& code,
                       const std::string& message, ArmState state);
    void audit(std::int64_t nowMs, std::string adapterId, std::string action,
               std::string code, std::string operatorId, std::string detail);
    std::optional<ArmDecision> checkPreconditions(const ArmContext& ctx,
                                                  const std::string& operatorId,
                                                  std::int64_t nowMs,
                                                  bool forConfirm);

    ArmPolicy policy_;
    std::size_t auditCapacity_;
    std::vector<PendingArm> pending_;
    std::vector<ArmGrant> grants_;
    std::vector<ArmAuditEntry> audit_;
    std::uint64_t auditEvicted_ = 0;
    std::uint64_t nextSequence_ = 1;
    std::uint64_t nextGrant_ = 1;
};

}  // namespace lumen::hal5
