// LUMEN security — plugin sandbox policy (default-deny capability model).
// A plugin declares capabilities in its manifest; the operator grants a
// subset; every runtime request is evaluated against the grant. DMX/network
// output is hard-denied while demo mode holds (SAFETY.md) regardless of grant.
// This is a policy engine, not an OS sandbox: process isolation (separate
// process + OS restrictions) remains required before third-party plugins run.
#pragma once
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace lumen::security {

enum class Capability {
    ReadShow, SuggestCues,        // AI-hook style read/suggest (no mutation)
    ApplyIntents,                 // validated undoable intents only
    FileRead, FileWrite,          // scoped to granted roots
    NetworkClient, NetworkListen,
    AudioInput, MidiInput,
    DmxOutput,                    // hard-denied in demo mode
    SystemInfo
};
const char* capabilityName(Capability c);
bool capabilityFromName(const std::string& s, Capability& out);
bool capabilityIsDangerous(Capability c);  // needs explicit operator confirm

struct ResourceLimits {
    std::uint64_t maxMemoryMb = 256;
    std::uint64_t maxFileBytes = 64ull * 1024 * 1024;
    std::uint32_t maxCpuMsPerCall = 250;
    std::uint32_t maxCallsPerMinute = 600;
};

struct PluginManifest {
    std::string id, name, version, author;
    std::set<Capability> requested;
    std::vector<std::string> fileRoots;  // relative to plugin data dir
    bool signed_ = false;                // signature verified by caller (signing.hpp)
    std::string signerKeyId;
    ResourceLimits limits;
};

struct SandboxPolicy {
    bool demoMode = true;            // SAFETY.md: no physical output
    bool allowUnsigned = false;      // dev mode only, operator opt-in
    bool allowNetwork = false;       // global kill-switch, default off
    std::string pluginDataRoot;      // absolute base for file roots
};

struct Grant {
    std::string pluginId;
    std::set<Capability> granted;    // subset of requested ∩ policy
    std::vector<std::string> roots;  // normalized absolute roots
    ResourceLimits limits;
};

struct Decision { bool allowed; std::string reason; };

// Grant = requested ∩ operator-approved, filtered by policy hard rules.
Grant makeGrant(const PluginManifest& m, const std::set<Capability>& approved,
                const SandboxPolicy& policy, std::vector<std::string>& warnings);
// Capabilities a new version asks for beyond the old grant (re-consent list).
std::set<Capability> escalation(const Grant& old, const PluginManifest& updated);

Decision evaluate(const Grant& g, const SandboxPolicy& policy, Capability cap);
// File access: cap must be granted AND normalized path inside a granted root
// (traversal "..", absolute escapes and symlink-style tricks rejected
// lexically; caller still opens with no-follow where the OS supports it).
Decision evaluateFile(const Grant& g, const SandboxPolicy& policy, bool write,
                      const std::string& path, std::uint64_t bytes = 0);
std::string normalizePath(const std::string& p);  // lexical, '/' separators
bool pathInside(const std::string& root, const std::string& path);

// Rate/CPU budget tracker for plugin calls.
class BudgetTracker {
public:
    explicit BudgetTracker(ResourceLimits limits) : limits_(limits) {}
    Decision charge(std::int64_t nowMs, std::uint32_t cpuMs);
private:
    ResourceLimits limits_;
    std::vector<std::int64_t> callTimes_;
};

} // namespace lumen::security
