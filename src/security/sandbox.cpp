#include "lumen/security/sandbox.hpp"
#include <algorithm>

namespace lumen::security {

const char* capabilityName(Capability c) {
    switch (c) {
    case Capability::ReadShow: return "read-show";
    case Capability::SuggestCues: return "suggest-cues";
    case Capability::ApplyIntents: return "apply-intents";
    case Capability::FileRead: return "file-read";
    case Capability::FileWrite: return "file-write";
    case Capability::NetworkClient: return "network-client";
    case Capability::NetworkListen: return "network-listen";
    case Capability::AudioInput: return "audio-input";
    case Capability::MidiInput: return "midi-input";
    case Capability::DmxOutput: return "dmx-output";
    case Capability::SystemInfo: return "system-info";
    }
    return "unknown";
}
bool capabilityFromName(const std::string& s, Capability& out) {
    for (int i = 0; i <= static_cast<int>(Capability::SystemInfo); ++i) {
        const auto c = static_cast<Capability>(i);
        if (s == capabilityName(c)) { out = c; return true; }
    }
    return false;
}
bool capabilityIsDangerous(Capability c) {
    return c == Capability::ApplyIntents || c == Capability::FileWrite ||
           c == Capability::NetworkClient || c == Capability::NetworkListen ||
           c == Capability::DmxOutput;
}

std::string normalizePath(const std::string& p) {
    std::string s = p;
    std::replace(s.begin(), s.end(), '\\', '/');
    const bool absolute = !s.empty() && s[0] == '/';
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= s.size()) {
        const auto slash = s.find('/', start);
        const std::string seg = s.substr(start, slash == std::string::npos ? slash : slash - start);
        if (seg == "..") { if (!parts.empty() && parts.back() != "..") parts.pop_back();
                           else if (!absolute) parts.push_back(seg); }
        else if (!seg.empty() && seg != ".") parts.push_back(seg);
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    std::string o = absolute ? "/" : "";
    for (std::size_t i = 0; i < parts.size(); ++i) o += (i ? "/" : "") + parts[i];
    return o.empty() ? (absolute ? "/" : ".") : o;
}
bool pathInside(const std::string& root, const std::string& path) {
    const std::string r = normalizePath(root), p = normalizePath(path);
    if (p == r) return true;
    return p.size() > r.size() && p.compare(0, r.size(), r) == 0 &&
           (r == "/" || p[r.size()] == '/');
}

Grant makeGrant(const PluginManifest& m, const std::set<Capability>& approved,
                const SandboxPolicy& policy, std::vector<std::string>& warnings) {
    Grant g;
    g.pluginId = m.id;
    g.limits = m.limits;
    if (!m.signed_ && !policy.allowUnsigned) {
        warnings.push_back("unsigned plugin refused (enable dev mode to allow)");
        return g; // empty grant = cannot run anything
    }
    if (!m.signed_) warnings.push_back("unsigned plugin allowed by dev-mode policy");
    for (Capability c : m.requested) {
        if (!approved.count(c)) continue;               // operator didn't approve
        if (c == Capability::DmxOutput && policy.demoMode) {
            warnings.push_back("dmx-output hard-denied in demo mode");
            continue;
        }
        if ((c == Capability::NetworkClient || c == Capability::NetworkListen) &&
            !policy.allowNetwork) {
            warnings.push_back(std::string(capabilityName(c)) + " denied: network globally off");
            continue;
        }
        g.granted.insert(c);
    }
    for (const std::string& root : m.fileRoots) {
        const std::string joined = normalizePath(policy.pluginDataRoot + "/" + m.id + "/" + root);
        const std::string base = normalizePath(policy.pluginDataRoot + "/" + m.id);
        if (!pathInside(base, joined)) {
            warnings.push_back("file root escapes plugin data dir, dropped: " + root);
            continue;
        }
        g.roots.push_back(joined);
    }
    if (g.roots.empty() && (g.granted.count(Capability::FileRead) ||
                            g.granted.count(Capability::FileWrite)))
        warnings.push_back("file capability granted with no roots: all file access will deny");
    return g;
}

std::set<Capability> escalation(const Grant& old, const PluginManifest& updated) {
    std::set<Capability> out;
    for (Capability c : updated.requested)
        if (!old.granted.count(c)) out.insert(c);
    return out;
}

Decision evaluate(const Grant& g, const SandboxPolicy& policy, Capability cap) {
    if (cap == Capability::DmxOutput && policy.demoMode)
        return {false, "dmx-output hard-denied in demo mode (SAFETY.md)"};
    if ((cap == Capability::NetworkClient || cap == Capability::NetworkListen) &&
        !policy.allowNetwork)
        return {false, "network globally disabled by policy"};
    if (!g.granted.count(cap))
        return {false, std::string("capability not granted: ") + capabilityName(cap)};
    return {true, "granted"};
}

Decision evaluateFile(const Grant& g, const SandboxPolicy& policy, bool write,
                      const std::string& path, std::uint64_t bytes) {
    Decision d = evaluate(g, policy, write ? Capability::FileWrite : Capability::FileRead);
    if (!d.allowed) return d;
    if (bytes > g.limits.maxFileBytes) return {false, "file exceeds size limit"};
    const std::string p = normalizePath(path);
    if (p.empty() || p[0] != '/') return {false, "path must be absolute"};
    for (const std::string& root : g.roots)
        if (pathInside(root, p)) return {true, "inside granted root"};
    return {false, "path outside granted roots (traversal or escape)"};
}

Decision BudgetTracker::charge(std::int64_t nowMs, std::uint32_t cpuMs) {
    if (cpuMs > limits_.maxCpuMsPerCall) return {false, "call exceeds CPU budget"};
    callTimes_.erase(std::remove_if(callTimes_.begin(), callTimes_.end(),
        [&](std::int64_t t) { return nowMs - t >= 60000; }), callTimes_.end());
    if (callTimes_.size() >= limits_.maxCallsPerMinute)
        return {false, "call rate limit exceeded"};
    callTimes_.push_back(nowMs);
    return {true, "within budget"};
}

} // namespace lumen::security
